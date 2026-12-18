#include "editing/roomPlacement.hpp"
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
namespace {
constexpr ImVec4 brass{.94f, .73f, .40f, 1}, muted{.62f, .70f, .69f, 1};
struct ToolInfo {
    const char* name;
    const char* key;
    const char* hint;
    int tool;         ///< LevelEditor::Tool
    SDL_Keycode code; ///< The shortcut, as action() takes it
    bool shift{};     ///< ... with Shift held
    bool legacy{};    ///< A tool of the earlier rooms (LevelEditor::showLegacyRooms)
};
/// The toolbar, in the order a level is usually made: ground first, then structures.
constexpr ToolInfo tools[] = {
    {"Select", "V",
     "Select a deck, mount, reservation edge or room. Drag a deck vertex or room edge to reshape it. "
     "Alt+click a segment to insert a vertex. Ctrl+click groups authored owners for a single drag. With "
     "the earlier rooms shown, Shift+click cycles spaces under the pointer, including rear rooms. Drag "
     "empty space to pan. V",
     0, SDLK_V},
    {"Terrain", "T",
     "Draw and shape the rock. Drag a point to move it; Shift+drag (or Draw mode, D) draws a new level from "
     "left to right; click a line to select it; double-click empty space adds a point to it; double-click "
     "or right-click a point deletes it; Delete removes the selected line. T",
     5, SDLK_T},
    {"Surface", "P",
     "Drag once for a straight surface, or click successive vertices in either horizontal direction. Enter "
     "commits. "
     "Escape cancels. P",
     1, SDLK_P},
    {"Mount", "A", "Click a physical bearing below a deck. Only reachable mounts can support construction. A",
     2, SDLK_A},
    {"Reserve", "R", "Drag two opposite corners to protect a rectangular metric area from construction. R", 3,
     SDLK_R},
    {"Building", "B",
     "Drag opposite corners to draw a room; rooms that share part of an edge are cast as one building. "
     "Drag a room to move it, its edges and corners to resize it. Snaps to the room grid and to the edges "
     "and floors nearby; hold Alt to place freely. B",
     6, SDLK_B},
    {"Region", "Shift+B",
     "Drag opposite corners to define a functional room in metres. Select its interior to move it or drag "
     "its edges and corners to resize. Shift+B",
     4, SDLK_B, true, true}};
} // namespace
// Verification can request visible item rectangles using F12 while pointer input remains ordinary SDL
// input. This reads no authored data and performs no editor command.
void traceItem(const char* label) {
    if (ImGui::IsKeyDown(ImGuiKey_F12) && ImGui::IsItemVisible()) {
        const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        SDL_Log("control %.0f %.0f %s", (a.x + b.x) * .5f, (a.y + b.y) * .5f, label);
    }
}
void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_NoNavOverride) ||
        (ImGui::GetIO().NavVisible && ImGui::IsItemFocused())) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}
bool button(const char* label, const char* hint, bool enabled, const char* disabled) {
    ImGui::BeginDisabled(!enabled);
    bool clicked = ImGui::Button(label);
    traceItem(label);
    ImGui::EndDisabled();
    tip(!enabled && disabled ? disabled : hint);
    return clicked;
}
void section(const char* title) {
    ImGui::Spacing();
    ImGui::TextColored(brass, "%s", title);
    ImGui::Separator();
}
void value(const char* label, const std::string& content) {
    ImGui::TextColored(muted, "%s", label);
    ImGui::SameLine();
    ImGui::TextWrapped("%s", content.c_str());
}
bool option(const char* label, const char* hint, bool selected) {
    bool picked = ImGui::Selectable(label, selected);
    traceItem(label);
    tip(hint);
    return picked;
}
void LevelEditor::canvasInput(prkos::Camera& camera, prkos::PixelPoint cursor, float scale, bool hovered) {
    const auto& io = ImGui::GetIO();
    navigate(camera, cursor, hovered);
    if (pan) {
        return;
    }
    auto point = camera.unproject(cursor, canvasView);
    if (lampOn && hovered && !(lamp.position == point)) {
        lamp.position = point;
        placeLamp();
    }
    if (tool == Tool::Terrain) {
        terrainInput(camera, point, scale, hovered);
        return;
    }
    const auto raw = point; // what was pressed, before snapping
    const double reach = std::min(.75, 12 * scale / camera.pixelsPerMeter(canvasView));
    const double tolerance = 9 * scale / camera.pixelsPerMeter(canvasView); // how near a click picks
    // Pick against the visible geometry. Snap only placement and displacement after the hit.
    const bool roomGesture =
        (tool == Tool::Region && drawRoomEnvelope) ||
        (tool == Tool::Select && dragging && !shapeHandle && kind == Kind::Region && group.size() <= 1 &&
         std::ranges::any_of(session.document().regions,
                             [&](const auto& r) { return r.id == selected && r.envelope; }));
    if (buildingGesture()) {
        // Over the panels the pointer drives nothing that is not being dragged.
        if (hovered || dragging) {
            followBuildingGesture(point, reach, tolerance, io.KeyAlt);
        } else if (openingPreview) {
            openingPreview.reset(); // the pointer left the canvas
            draftCast.clear();
            dirtyCanvas = true;
        }
    } else if (roomGesture) {
        adjustRoomPointer(point, reach, io.KeyAlt);
    } else if (snapGrid && (tool != Tool::Select || dragging) && !shapeHandle) {
        constexpr double stepM = .25;
        const auto base = tool == Tool::Select ? origin : prkos::WorldPoint{};
        point = {base.x + stepM * std::round((point.x - base.x) / stepM),
                 base.y + stepM * std::round((point.y - base.y) / stepM)};
    }
    if (dragging || (hovered && !draft.empty() && tool == Tool::Surface)) {
        dirtyCanvas |= pointer.x != point.x || pointer.y != point.y;
    }
    if (hovered || dragging) {
        pointer = point;
        if (shapeHandle && dragging && shapePreview) {
            // The point follows the pointer, relative to the space; the feet stay on the floor.
            const auto room =
                std::ranges::find(session.document().regions, shapeOwner, &prkos::architecture::Region::id);
            auto& points = shapePreview->points;
            if (room != session.document().regions.end() && *shapeHandle < points.size()) {
                const auto b = room->bounds;
                auto& moved = points[*shapeHandle];
                moved.u = std::clamp((point.x - b.left) / (b.right - b.left), -4., 4.);
                const bool foot = *shapeHandle == 0 || *shapeHandle + 1 == points.size();
                moved.v = foot ? 1. : std::clamp((point.y - b.top) / (b.bottom - b.top), -4., 1.);
                dirtyCanvas = true;
            }
        }
        if (roomGesture && dragging &&
            (tool != Tool::Select || ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f))) {
            if (tool == Tool::Region) {
                previewRoom({std::min(origin.x, point.x), std::max(origin.x, point.x),
                             std::min(origin.y, point.y), std::max(origin.y, point.y)});
            } else {
                for (const auto& room : session.document().regions) {
                    if (room.id == selected) {
                        previewRoom(regionPreview(room.bounds));
                        break;
                    }
                }
            }
        }
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        placementBounds.reset();
        placementOpenings.clear();
        editStart = SDL_GetTicksNS();
        if (tool == Tool::Select && inspector && surveyVisible && surveyLayer == 0) {
            refreshSurvey();
            for (const auto& region : survey.spaces) {
                for (const auto& cell : region.cells) {
                    if (prkos::insidePolygon(point, cell)) {
                        measuredKey = region.key;
                        dirtyCanvas = true;
                        return;
                    }
                }
            }
        }
        switch (tool) {
        case Tool::Select:
            if (!io.KeyCtrl && !io.KeyShift && !io.KeyAlt &&
                grabShapeHandle(point, 7 * scale / camera.pixelsPerMeter(canvasView))) {
                break;
            }
            cancelGesture();
            {
                const auto previous = fieldSelection.empty() ? selected : prkos::organic::Id{};
                selectAt(point, 9 * scale / camera.pixelsPerMeter(canvasView), io.KeyShift,
                         why && !io.KeyCtrl && group.empty());
                selectedVertex = vertex;
                if (io.KeyAlt && kind == Kind::Surface && !vertex) {
                    // Insert on the control polygon at the picked X. Splitting a rounded chord
                    // would otherwise turn its generated sample into a permanent authored kink.
                    auto right = std::upper_bound(draft.begin(), draft.end(), point.x,
                                                  [](double x, auto p) { return x < p.x; });
                    if (right != draft.begin() && right != draft.end()) {
                        const auto index = size_t(right - draft.begin());
                        if (auto y = prkos::sampleSurface(draft, point.x)) {
                            session.editVertex(selected, index, prkos::WorldPoint{point.x, *y});
                            selectedVertex = index;
                            dragging = false;
                            focusSelection = true;
                            message = "Inserted authored vertex.";
                            return;
                        }
                    }
                }
                if (io.KeyCtrl && !selected.empty() && fieldSelection.empty()) {
                    if (group.empty() && !previous.empty() && previous != selected) {
                        group.insert(previous);
                    }
                    if (!group.erase(selected)) {
                        group.insert(selected);
                    } else {
                        selected = group.empty() ? prkos::organic::Id{} : *group.begin();
                    }
                    dragging = false;
                } else if (!group.contains(selected) || !fieldSelection.empty()) {
                    group.clear();
                }
                if (group.size() > 1) {
                    resizeEdges = 0;
                    vertex.reset();
                    selectedVertex.reset();
                }
                if (selected.empty() && group.empty() && !dragging && !io.KeyCtrl && !io.KeyShift) {
                    panFromClick(point); // nothing under the pointer: dragging pans, as in the terrain editor
                }
            }
            break;
        case Tool::Surface:
            if (draft.empty() ||
                ((draft.size() == 1 || ((point.x > draft.back().x) == (draft[1].x > draft[0].x))) &&
                 std::abs(point.x - draft.back().x) >= prkos::minimumPointSpacingM)) {
                firstStroke = draft.empty();
                draft.push_back(point);
                dirtyCanvas = true;
                message = "Enter finishes the surface.";
            } else {
                message = "The tread needs 0.025 m of horizontal advance in the chosen direction. Its height "
                          "is unrestricted by this tool.";
            }
            break;
        case Tool::Anchor:
            session.addAnchor(point, pinMount && kind == Kind::Surface ? selected : prkos::organic::Id{});
            pinMount = false;
            selected = session.document().authored.anchors.back().id;
            kind = Kind::Anchor;
            editName = "anchor";
            message = "Structural mount placed.";
            break;
        case Tool::Region:
        case Tool::Reserve:
            origin = point;
            dragging = true;
            dirtyCanvas = true;
            break;
        case Tool::Building: {
            if (buildingMode == BuildingMode::Tunnel) {
                pressTunnel(raw, point, tolerance);
                break;
            }
            if (buildingMode == BuildingMode::Platform) {
                pressPlatform(raw, point, tolerance);
                break;
            }
            if (buildingMode == BuildingMode::Opening) {
                // Press an opening to move or resize it; click any other structure to open it.
                cancelGesture();
                selected.clear();
                kind = Kind::None;
                if (!pickBuildingOpening(raw, tolerance) && !addBuildingOpening(raw, tolerance)) {
                    message = "Click a wall, a partition, a deck or a roof of a building to open it.";
                }
                dirtyCanvas = true;
                break;
            }
            // Press a room to move or resize it, empty space to draw one from a snapped corner.
            cancelGesture();
            const auto previous = selected;
            selected.clear();
            kind = Kind::None;
            resizeEdges = 0;
            group.clear();
            fieldSelection.clear();
            selectedVertex.reset();
            // A double click opens the structure under it.
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && addBuildingOpening(raw, tolerance)) {
                dirtyCanvas = true;
                break;
            }
            if (!pickBuildingRoom(raw, tolerance, previous)) {
                auto corner = raw;
                followBuildingGesture(corner, reach, tolerance, io.KeyAlt);
                origin = pointer = corner;
                dragging = true;
            }
            dirtyCanvas = true;
            break;
        }
        case Tool::Terrain:
            break;
        }
    }
    if (firstStroke && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        firstStroke = false;
        if (hovered && tool == Tool::Surface && draft.size() == 1 &&
            ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x != 0 &&
            std::abs(point.x - draft.front().x) >= prkos::minimumPointSpacingM) {
            draft.push_back(point);
            action(SDLK_RETURN, camera);
        }
    }
    if (dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        // A gesture released over a panel never commits an edit behind the interface.
        const bool building = buildingGesture();
        dragging = false;
        dirtyCanvas = true;
        if (hovered) {
            editStart = SDL_GetTicksNS();
            if (shapeHandle && shapePreview) {
                auto room = std::ranges::find(session.document().regions, shapeOwner,
                                              &prkos::architecture::Region::id);
                if (room != session.document().regions.end() && room->envelope->shape != *shapePreview &&
                    std::hypot(pointer.x - origin.x, pointer.y - origin.y) > 1e-8) {
                    auto region = *room;
                    region.envelope->shape = *shapePreview;
                    session.updateRegion(std::move(region));
                    editName = "room-shape";
                    message = "Room shape updated.";
                }
            } else if (building) {
                finishBuildingGesture(point);
            } else if (tool == Tool::Select &&
                       std::hypot(pointer.x - origin.x, pointer.y - origin.y) > 1e-8) {
                if (group.size() > 1) {
                    session.translateMany(group, {pointer.x - origin.x, pointer.y - origin.y});
                } else if (kind == Kind::Surface) {
                    session.reshape(selected, preview());
                } else if (kind == Kind::Region) {
                    for (auto region : session.document().regions) {
                        if (region.id == selected) {
                            const auto proposed = regionPreview(region.bounds);
                            if (proposed == region.bounds) {
                                return;
                            }
                            region.bounds = proposed;
                            session.updateRegion(std::move(region));
                            break;
                        }
                    }
                } else {
                    session.translate(selected, {pointer.x - origin.x, pointer.y - origin.y});
                }
                editName = "reshape";
                message = "Element updated.";
                if (kind == Kind::Region) {
                    const auto issue = roomClearanceIssue(session.document(), session.islands(), selected);
                    if (!issue.empty()) {
                        message = issue;
                    }
                }
            } else if (tool == Tool::Region) {
                // A room drawn over part of another is fitted beside it, so that the two share a wall.
                const prkos::organic::Bounds drawn{std::min(origin.x, point.x), std::max(origin.x, point.x),
                                                   std::min(origin.y, point.y), std::max(origin.y, point.y)};
                const auto fitted = drawRoomEnvelope ? fitBeside(drawn, session.document()) : drawn;
                selected = session.addRegion(fitted, newPurpose, drawRoomEnvelope);
                kind = Kind::Region;
                fieldSelection.clear();
                focusSelection = true;
                inspector = true;
                editName = "region";
                message = fitted == drawn ? "Functional region created."
                                          : "Room fitted beside its neighbour: the two share a wall.";
                if (const auto* issue = session.roomPlacementIssue(selected)) {
                    message = prkos::architecture::explanation(issue->reason);
                }
            } else if (tool == Tool::Reserve) {
                session.reserve({std::min(origin.x, point.x), std::max(origin.x, point.x),
                                 std::min(origin.y, point.y), std::max(origin.y, point.y)});
                selected = session.document().authored.reservations.back().id;
                kind = Kind::Reservation;
                editName = "reserve";
                message = "Reservation added.";
            }
        }
        cancelGesture();
    }
}
void LevelEditor::shortcuts(prkos::Camera& camera, bool hovered) {
    // Text and modal navigation belong entirely to ImGui. Tab remains available for keyboard focus.
    if (ImGui::GetIO().WantTextInput || prompt != Prompt::None || help || !confirmation.empty() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        return;
    }
    const auto& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        action(SDLK_F2, camera, io.KeyShift);
        return;
    }
    if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        action(SDLK_Y, camera);
        return;
    }
    const std::pair<ImGuiKey, SDL_Keycode> keys[] = {{ImGuiKey_V, SDLK_V},
                                                     {ImGuiKey_P, SDLK_P},
                                                     {ImGuiKey_A, SDLK_A},
                                                     {ImGuiKey_B, SDLK_B},
                                                     {ImGuiKey_R, SDLK_R},
                                                     {ImGuiKey_W, SDLK_W},
                                                     {ImGuiKey_F1, SDLK_F1},
                                                     {ImGuiKey_N, SDLK_N},
                                                     {ImGuiKey_O, SDLK_O},
                                                     {ImGuiKey_F2, SDLK_F2},
                                                     {ImGuiKey_S, SDLK_S},
                                                     {ImGuiKey_Z, SDLK_Z},
                                                     {ImGuiKey_Y, SDLK_Y},
                                                     {ImGuiKey_M, SDLK_M},
                                                     {ImGuiKey_G, SDLK_G},
                                                     {ImGuiKey_H, SDLK_H},
                                                     {ImGuiKey_K, SDLK_K},
                                                     {ImGuiKey_Home, SDLK_HOME},
                                                     {ImGuiKey_Delete, SDLK_DELETE},
                                                     {ImGuiKey_Escape, SDLK_ESCAPE},
                                                     {ImGuiKey_T, SDLK_T},
                                                     {ImGuiKey_F, SDLK_F},
                                                     {ImGuiKey_D, SDLK_D}};
    for (const auto& [key, command] : keys) {
        if (ImGui::IsKeyPressed(key, false)) {
            ImGui::SetNavCursorVisible(false);
            action(command, camera, io.KeyShift);
            return;
        }
    }
    if (hovered && !io.NavVisible && (tool == Tool::Surface || tunnelDraft || platformDraft) &&
        ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        action(SDLK_RETURN, camera);
    }
    if ((tunnelDraft || platformDraft) && ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) {
        action(SDLK_BACKSPACE, camera);
    }
    // + and - zoom around the centre of the canvas, held keys repeat.
    const int zoom = int(ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) -
                     int(ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract));
    if (zoom) {
        zoomCentre(camera, zoom);
    }
    if (hovered && !io.NavVisible) {
        auto dx =
            int(ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_RightArrow));
        auto dy = int(ImGui::IsKeyPressed(ImGuiKey_UpArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_DownArrow));
        if (dx || dy) {
            camera.pan(canvasView.toPixels(40 * dx, 40 * dy), canvasView);
        }
    }
}
void LevelEditor::dialogs(prkos::Camera& camera, Graphics& graphics) {
    if (showConfirmation) {
        ImGui::OpenPopup("Unsaved changes");
        showConfirmation = false;
    }
    const auto center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(420.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Save your document before continuing, or discard its unsaved changes.");
        if (button("Keep editing", "Return to the current document and keep all edits.") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            confirmation.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (button("Discard changes",
                   "Continue with the requested action and discard this document's unsaved edits.")) {
            auto request = confirmation;
            ImGui::CloseCurrentPopup();
            if (request == "Close") {
                closeApproved = true;
                confirmation.clear();
            } else {
                action(request == "New" ? SDLK_N : SDLK_O, camera);
            }
        }
        ImGui::EndPopup();
    }
    const char* dialogTitle = prompt == Prompt::Report  ? "Export survey JSON###Document input"
                              : prompt == Prompt::Image ? "Export canvas PNG###Document input"
                              : prompt == Prompt::Open  ? "Open level###Document input"
                              : prompt == Prompt::Seed  ? "Procedural seed###Document input"
                                                        : "Save level as###Document input";
    if (showPrompt) {
        ImGui::OpenPopup(dialogTitle);
        showPrompt = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(470.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal(dialogTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool seed = prompt == Prompt::Seed;
        ImGui::TextUnformatted(seed ? "Unsigned 32-bit seed" : "File path");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        const bool enter =
            ImGui::InputText(seed ? "##seed" : "##path", &input,
                             ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        tip(seed ? "Enter a whole number from 0 to 4294967295. Enter applies it."
                 : "Enter the full or relative path for this operation. Enter confirms.");
        if (button(seed                     ? "Apply"
                   : prompt == Prompt::Open ? "Open"
                                            : "Save",
                   seed ? "Apply this generation seed." : "Confirm the current file path.", !input.empty(),
                   "Enter a value first.") ||
            (enter && !input.empty())) {
            try {
                editStart = SDL_GetTicksNS();
                accept(camera, graphics);
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& ex) {
                message = ex.what();
            }
        }
        ImGui::SameLine();
        if (button("Cancel", "Close this dialog and keep the document. Escape") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            prompt = Prompt::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::EndPopup();
    }
    if (help && !ImGui::IsPopupOpen("Foundry help")) {
        ImGui::OpenPopup("Foundry help");
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints(
        {0, 0}, {ImGui::GetIO().DisplaySize.x - 20.f, ImGui::GetIO().DisplaySize.y - 20.f});
    if (ImGui::BeginPopupModal("Foundry help", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25);
        for (const auto& t : tools) {
            if (t.legacy && !legacyRooms) {
                continue;
            }
            ImGui::TextColored(brass, "%s   %s", t.key, t.name);
            ImGui::TextWrapped("%s", t.hint);
        }
        ImGui::TextColored(brass, "Camera");
        ImGui::TextWrapped(
            "Drag empty space, right or middle drag, Space+drag or the arrow keys pan. The wheel zooms "
            "around "
            "the pointer; horizontal scroll pans sideways; + and - zoom around the centre. F or Home fits "
            "the "
            "level, 1:1 shows the rock at its painted resolution. Click or drag in the minimap to move the "
            "view. Tab moves focus between controls and shows help; Space activates them.");
        ImGui::TextWrapped("Undo requires an earlier edit. Redo requires an undone edit. Finish requires two "
                           "surface vertices. Material and light options require supported GPU paint. A file "
                           "path or unsigned seed is required to confirm its dialog.");
        ImGui::PopTextWrapPos();
        if (button("Close help", "Return to the workspace. F1 or Escape") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            (!ImGui::IsWindowAppearing() && ImGui::IsKeyPressed(ImGuiKey_F1, false))) {
            help = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
void LevelEditor::paintCanvas(Graphics& graphics, const prkos::Camera& camera, float scale) {
    const auto revision = session.currentRevision();
    const bool mapsReady = renderStats.pending && graphics.materialRenderer()->hasReadyMaps();
    repainted = dirtyCanvas || mapsReady || paintedRevision != revision || lastScale != scale ||
                lastCamera.zoom != camera.zoom || lastCamera.center.x != camera.center.x ||
                lastCamera.center.y != camera.center.y;
    sceneMs = 0;
    if (!repainted) {
        return;
    }
    const auto start = SDL_GetTicksNS();
    auto* renderer = graphics.drawTarget();
    checkSdl(SDL_SetRenderTarget(renderer, canvas.get()), "Select cached editing canvas");
    drawCanvas(graphics, camera, canvasView, scale);
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore editor backbuffer");
    lastCamera = camera;
    lastScale = scale;
    paintedRevision = revision;
    dirtyCanvas = false;
    sceneMs = double(SDL_GetTicksNS() - start) / 1e6;
}
void LevelEditor::gridLabels(ImVec2 pos, float width, float height) const {
    const GridScale& g = gridScale;
    if (g.step <= 0 || g.columns.empty() || g.rows.empty()) {
        return;
    }
    const float u = ui.scale(), sx = width / float(canvasView.pixelWidth),
                sy = height / float(canvasView.pixelHeight);
    const int decimals = std::max(0, -int(std::lround(std::log10(g.step))));
    char text[32];
    const auto format = [&](double metres) {
        // -0.0 would print as "-0"
        std::snprintf(text, sizeof text, "%.*f m", decimals, metres == 0 ? 0. : metres);
        return text;
    };
    // Every line gets a value unless the values would touch: then every 2nd, 5th, 10th ... line.
    const auto stride = [&](const std::vector<std::pair<double, double>>& lines, float apartScale,
                            float room) {
        const double apart = lines.size() > 1 ? (lines[1].second - lines[0].second) * apartScale : 1e9;
        for (const long long s : {1, 2, 5, 10, 20, 50, 100}) {
            if (apart * double(s) >= room) {
                return s;
            }
        }
        return 200LL;
    };
    const auto widest = [&](const std::vector<std::pair<double, double>>& lines) {
        return std::max(ImGui::CalcTextSize(format(lines.front().first)).x,
                        ImGui::CalcTextSize(format(lines.back().first)).x);
    };
    const float textHeight = ImGui::GetTextLineHeight(), pad = 4 * u;
    auto* drawList = ImGui::GetWindowDrawList();
    const auto write = [&](ImVec2 at, const char* label) {
        drawList->AddText({at.x + u, at.y + u}, IM_COL32(10, 14, 16, 200),
                          label); // a shadow over bright rock
        drawList->AddText(at, IM_COL32(176, 198, 206, 235), label);
    };
    // Along the x axis, below it; an axis outside the canvas keeps its values at the nearest edge.
    const float axisY =
        std::clamp(pos.y + float(g.origin.y) * sy + pad, pos.y + pad, pos.y + height - textHeight - pad);
    const long long xStride = stride(g.columns, sx, widest(g.columns) + 3 * pad);
    for (const auto& [metres, pixel] : g.columns) {
        if (std::llround(metres / g.step) % xStride == 0) {
            write({pos.x + float(pixel) * sx + pad, axisY}, format(metres));
        }
    }
    // Along the y axis, to its right; its 0 is not repeated where the x axis has written it.
    const bool zeroWritten = std::ranges::any_of(g.columns, [&](const auto& c) { return c.first == 0; });
    const float axisX =
        std::clamp(pos.x + float(g.origin.x) * sx + pad, pos.x + pad, pos.x + width - widest(g.rows) - pad);
    const long long yStride = stride(g.rows, sy, textHeight + 2 * pad);
    for (const auto& [metres, pixel] : g.rows) {
        const long long k = std::llround(metres / g.step);
        if (k % yStride == 0 && (k != 0 || !zeroWritten)) {
            write({axisX, pos.y + float(pixel) * sy + u}, format(metres));
        }
    }
}

void LevelEditor::workspace(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& view,
                            float scale) {
    auto& io = ImGui::GetIO();
    float u = ui.scale();
    materialAvailable = materialShown(graphics);
    // Before any control is drawn: a terrain edit that finished in the background is committed now, so
    // this frame's toolbar, inspector and canvas all show it.
    updateTerrain(graphics);
    const bool compact = io.DisplaySize.x <= 690 * u;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("Foundry workspace", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(ui.title());
    ImGui::TextColored(brass, "Foundry");
    ImGui::PopFont();
    ImGui::SameLine(0, 17 * u);
    if (ImGui::Button("File")) {
        ImGui::OpenPopup("File actions");
    }
    traceItem("File");
    tip("Create, open or save a version 3 level document.");
    if (ImGui::BeginPopup("File actions")) {
        if (option("New level    N", "Start an empty metric level. Unsaved work requires confirmation. N")) {
            action(SDLK_N, camera);
        }
        if (option("Open...    Ctrl+O", "Open a version 3 Foundry document. Ctrl+O")) {
            action(SDLK_O, camera);
        }
        if (option("Save    Ctrl+S",
                   "Write authored data and preserved fields to the current file. Ctrl+S")) {
            action(SDLK_F2, camera);
        }
        if (option("Save as...    Shift+F2", "Choose a new path for this document. Shift+F2")) {
            action(SDLK_F2, camera, true);
        }
        if (option("Export canvas PNG...",
                   "Save the current metric canvas and visible overlays at drawable resolution.")) {
            prompt = Prompt::Image;
            input = "foundry-canvas.png";
            showPrompt = true;
        }
        if (option(
                "Export spatial survey...",
                "Write measured regions, mounting faces, growth space and unresolved overrides as JSON.")) {
            prompt = Prompt::Report;
            input = "foundry-survey.json";
            showPrompt = true;
        }
        if (ImGui::BeginMenu("Examples")) {
            struct Example {
                const char* file;
                const char* label;
                const char* hint;
            };
            for (const Example item :
                 {Example{"showcase", "Foundry showcase",
                          "Walk a long terrain of four levels past seventeen rooms: joined, stacked, dug in, "
                          "raised on props, bridged, framed, in every shape and palette."},
                  {"rock-gallery", "Rock gallery",
                   "Shape a generated rock terrain: drag the points of its walk lines (Terrain tool)."},
                  {"rounded", "Rounded viaduct",
                   "Inspect and adjust a 3 m trim on a multi-corner gameplay surface."},
                  {"n623-switchhouse", "Cast quarry switchhouse",
                   "Inspect cast returns, shared slabs and the quarry-side opening."},
                  {"n622-asymmetric", "Asymmetric forge wing",
                   "Inspect independent cast wall contours and their window."},
                  {"n622-vault", "Cast vault",
                   "Inspect a selective cast return beneath a continuous roof slab."},
                  {"n622-connected", "Connected cast rooms",
                   "Follow the shared passage from a high bay into a low store."},
                  {"n622-landings", "Cast wall landings",
                   "Inspect the wall-carried platforms on two connected storeys."},
                  {"n621-wall-platform", "Wall-mounted platform",
                   "Move the inspection walk to see its bearing change."},
                  {"n621-nickel-platform", "Smoked nickel platform",
                   "Inspect the same room and platform with a different document finish."},
                  {"n621-clerestory", "Service clerestory",
                   "Inspect the high glazing, rolled jamb and sheltered sill."},
                  {"n621-floor", "Rolling floor",
                   "Inspect the walking plane, folded nose and clear bearing slab."},
                  {"n62-workshop", "Enclosed workshop",
                   "Edit a single supported room and its recessed window."},
                  {"n62-adjacent", "Shared passage",
                   "Inspect an actual opening cut through a common partition."},
                  {"n62-multilevel", "Stacked workshop", "Adjust a shared floor with a vertical shaft."},
                  {"n62-hall", "Turbine hall", "Inspect a continuous enclosure around internal landings."},
                  {"n62-asymmetric", "Foundry wing", "Reshape inclined and curved metal boundaries."},
                  {"n62-switchhouse", "Quarry switchhouse",
                   "Inspect a new mixed building and industrial access."},
                  {"yard", "Empty bearing yard", "Begin drawing on a confirmed 48 m foundation at Y = 5 m."},
                  {"bridge", "Lower bridge", "Inspect the long flat riveted bridge on a bearing bed."},
                  {"hall", "Organic hall", "Explore a supported industrial hall and its enclosure."},
                  {"tower", "Gallery tower", "Inspect a Tower region organized around upper landings."},
                  {"works", "Industrial workshop",
                   "Explore the workshop source layout with the native generator."},
                  {"gallery", "Vertical galleries",
                   "Explore the gallery source layout with the native generator."}}) {
                if (option(item.label, item.hint)) {
                    try {
                        session.useExample(prkos::LevelDocument::load(
                            std::filesystem::path(SDL_GetBasePath()) / "assets/levels/examples" /
                            (std::string(item.file) + ".json")));
                        selected.clear();
                        group.clear();
                        fieldSelection.clear();
                        selectedVertex.reset();
                        kind = Kind::None;
                        tool = Tool::Select;
                        cancelGesture();
                        if (!session.document().authored.paths.empty()) {
                            selected = session.document().authored.paths.front().id;
                            kind = Kind::Surface;
                        } else if (session.document().terrain) {
                            tool = Tool::Terrain;
                            focusTerrain = true;
                        }
                        inspector = focusSelection = needsFit = dirtyCanvas = true;
                        message = "Sample loaded. Undo restores the previous scene.";
                    } catch (const std::exception& error) {
                        message = error.what();
                    }
                }
            }
            ImGui::EndMenu();
        } else {
            traceItem("Examples");
            tip("Explore an editable sample. Undo restores the previous scene.");
        }
        if (compact) {
            ImGui::Separator();
            if (button("Undo", "Restore the previous authored revision. Ctrl+Z", session.canUndo(),
                       "There is no earlier edit to undo.")) {
                action(SDLK_Z, camera);
            }
            if (button("Redo", "Restore the next undone revision. Ctrl+Shift+Z", session.canRedo(),
                       "There is no undone edit to restore.")) {
                action(SDLK_Y, camera);
            }
        }
        ImGui::EndPopup();
    }
    if (!compact) {
        ImGui::SameLine();
        if (button("Undo", "Restore the previous authored revision. Ctrl+Z", session.canUndo(),
                   "There is no earlier edit to undo.")) {
            action(SDLK_Z, camera);
        }
        ImGui::SameLine();
        if (button("Redo", "Restore the next undone revision. Ctrl+Shift+Z", session.canRedo(),
                   "There is no undone edit to restore.")) {
            action(SDLK_Y, camera);
        }
    }
    ImGui::SameLine(0, 14 * u);
    const auto filename = file.empty() ? std::string("Untitled level") : file.filename().string();
    const float end = io.DisplaySize.x - 120 * u;
    ImGui::PushClipRect(
        ImGui::GetCursorScreenPos(),
        {std::max(end, ImGui::GetCursorScreenPos().x), ImGui::GetCursorScreenPos().y + 28 * u}, true);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s%s", filename.c_str(), session.dirty() ? "  *" : "");
    ImGui::PopClipRect();
    ImGui::SameLine(end);
    if (button("Save", "Save this document. Choose a path on the first save. Ctrl+S")) {
        action(SDLK_F2, camera);
    }
    ImGui::SameLine();
    if (button("Help", "Open the tool and navigation guide. F1")) {
        help = true;
    }
    ImGui::Separator();
    auto toggled = [&](bool on, const char* label, const char* hint) {
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{.24f, .34f, .32f, 1});
            ImGui::PushStyleColor(ImGuiCol_Text, brass);
        }
        const bool clicked = button(label, hint);
        if (on) {
            ImGui::PopStyleColor(2);
        }
        return clicked;
    };
    bool first = true;
    for (const auto& t : tools) {
        if (t.legacy && !legacyRooms) {
            continue;
        }
        if (!first) {
            ImGui::SameLine();
        }
        first = false;
        if (toggled(int(tool) == t.tool, t.name, t.hint)) {
            action(t.code, camera, t.shift);
        }
    }
    if (ImGui::GetContentRegionAvail().x > 0 && io.DisplaySize.x >= 485 * u) {
        ImGui::SameLine();
    }
    if (tool == Tool::Region) {
        ImGui::SetNextItemWidth(100 * u);
        choosePurpose(newPurpose, drawRoomEnvelope);
        ImGui::SameLine();
        if (button(drawRoomEnvelope ? "Room envelope" : "Framed infill",
                   "Switch the next region between a space-first gameplay room and the historical framed "
                   "facade generator. A frame-only purpose becomes Hall when switching to rooms.")) {
            drawRoomEnvelope = !drawRoomEnvelope;
            if (drawRoomEnvelope &&
                (newPurpose == "tower" || newPurpose == "atrium" || newPurpose == "inherit")) {
                newPurpose = "hall";
            }
        }
        ImGui::SameLine();
    }
    if (tool == Tool::Terrain) {
        if (toggled(drawMode, "Draw",
                    "Draw mode: dragging on empty space draws a new level of rock from left to right. Off: "
                    "Shift+drag draws and a plain drag pans. D")) {
            action(SDLK_D, camera);
        }
        ImGui::SameLine();
    }
    if (tool == Tool::Surface) {
        if (button("Finish", "Commit the drafted surface. Enter", draft.size() >= 2,
                   "Place at least two vertices advancing in either horizontal direction.")) {
            action(SDLK_RETURN, camera);
        }
        ImGui::SameLine();
    }
    if (tool == Tool::Building) {
        const std::tuple<BuildingMode, const char*, const char*> modes[] = {
            {BuildingMode::Room, "Room",
             "Draw rooms: drag a rectangle; drag a room to move it, its edges to resize it. A double click "
             "on "
             "a wall opens it. B cycles the modes."},
            {BuildingMode::Opening, "Opening",
             "Open the structure: click a wall, a partition, a deck or a roof; drag an opening to move it, "
             "an "
             "end to resize it. B cycles the modes."},
            {BuildingMode::Tunnel, "Tunnel",
             "Draw tunnels: corridors, slopes and shafts, one point per click; a click on a tunnel starts a "
             "branch. B cycles the modes."},
            {BuildingMode::Platform, "Platform",
             "Draw platforms along their top, one point per click: a bridge, a cantilever or a ramp; the "
             "supports are placed for them. B cycles the modes."}};
        for (const auto& [mode, label, hint] : modes) {
            if (toggled(buildingMode == mode, label, hint)) {
                chooseBuildingMode(mode);
            }
            ImGui::SameLine(0, mode == BuildingMode::Platform ? -1.f : 2 * u);
        }
        if (buildingMode == BuildingMode::Tunnel) {
            if (toggled(
                    tunnelLine == prkos::buildings::TunnelLine::Floor, "Floor line",
                    "The next tunnel's line is its floor, where characters walk; its space lies above.")) {
                tunnelLine = prkos::buildings::TunnelLine::Floor;
            }
            ImGui::SameLine(0, 2 * u);
            if (toggled(
                    tunnelLine == prkos::buildings::TunnelLine::Centre, "Centerline",
                    "The next tunnel's line runs through the middle of its space. A shaft's line is always "
                    "its axis.")) {
                tunnelLine = prkos::buildings::TunnelLine::Centre;
            }
            ImGui::SameLine();
        }
    }
    if (tool == Tool::Region || tool == Tool::Building ||
        (tool == Tool::Select && (kind == Kind::Region || kind == Kind::BuildingRoom ||
                                  kind == Kind::BuildingTunnel || kind == Kind::BuildingPlatform))) {
        ImGui::Checkbox("Snap", &roomSnap);
        traceItem("Snap");
        tip("Snap rooms to structural seams and floor levels, then to the grid interval set in Display. Hold "
            "Alt to bypass.");
        ImGui::SameLine();
    }
    if (button("-", "Zoom out. -")) {
        zoomCentre(camera, -1);
    }
    ImGui::SameLine(0, 2 * u);
    if (button("+", "Zoom in. +")) {
        zoomCentre(camera, 1);
    }
    ImGui::SameLine(0, 2 * u);
    if (button("1:1", "Show the rock at the resolution it is painted at: one pixel per generator unit.")) {
        actualSize(camera);
    }
    ImGui::SameLine(0, 2 * u);
    if (button("Fit", "Fit the whole level into the canvas. F or Home")) {
        action(SDLK_HOME, camera);
    }
    ImGui::SameLine();
    if (button("Inspector", "Show or hide authored properties, Why? decisions and display options.")) {
        inspector = !inspector;
    }
    ImGui::TextDisabled("%s", toolHint());
    const auto avail = ImGui::GetContentRegionAvail();
    const float sidebar = inspector ? std::min(300 * u, avail.x * .40f) : 0;
    const float width = std::max(1.f, avail.x - sidebar - (inspector ? ImGui::GetStyle().ItemSpacing.x : 0));
    const float height = std::max(1.f, avail.y - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.y);
    auto pos = ImGui::GetCursorScreenPos();
    const prkos::Viewport next{std::max(1, int(std::lround(width))), std::max(1, int(std::lround(height))),
                               std::max(1, int(std::lround(width * view.pixelWidth / view.windowWidth))),
                               std::max(1, int(std::lround(height * view.pixelHeight / view.windowHeight)))};
    if (!canvas || canvasView.pixelWidth != next.pixelWidth || canvasView.pixelHeight != next.pixelHeight) {
        SdlOwner<SDL_Texture, SDL_DestroyTexture> replacement(
            SDL_CreateTexture(graphics.drawTarget(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                              next.pixelWidth, next.pixelHeight));
        checkSdl(bool(replacement), "Allocate editing canvas");
        canvas = std::move(replacement);
        dirtyCanvas = true;
    }
    canvasView = next;
    if (needsFit) {
        fit(camera, canvasView);
        needsFit = false;
    }
    // The ImGui item owns hit testing, including popup occlusion. Translate logical mouse
    // coordinates to this canvas's drawable pixels before applying any metric transform.
    ImGui::InvisibleButton("Metric authoring canvas", {width, height},
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle |
                               ImGuiButtonFlags_MouseButtonRight);
    if (ImGui::IsKeyDown(ImGuiKey_F12)) {
        if (dragging && placementBounds) {
            SDL_Log("room-preview %s", message.c_str());
        }
        SDL_Log("canvas %.3f %.3f %.8f %.8f %.8f", pos.x + width * .5f, pos.y + height * .5f, camera.center.x,
                camera.center.y, camera.pixelsPerMeter(canvasView) * width / next.pixelWidth);
    }
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    auto cursor = canvasView.toPixels(io.MousePos.x - pos.x, io.MousePos.y - pos.y);
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(canvas.get()), pos,
                                         {pos.x + width, pos.y + height});
    const bool overMinimap = minimap(graphics, camera, pos.x, pos.y, width, height);
    try {
        canvasInput(camera, cursor, scale, hovered && !overMinimap);
        shortcuts(camera, hovered);
    } catch (const std::exception& ex) {
        cancelGesture();
        message = ex.what();
    }
    clampCamera(camera, canvasView);
    const auto& doc = session.document();
    if (!doc.terrain && doc.authored.paths.empty() && doc.regions.empty() && doc.buildingRooms.empty() &&
        doc.buildingTunnels.empty() && doc.buildingPlatforms.empty() && draft.empty() &&
        tool == Tool::Select) {
        const char* hint = "Press T and Shift+drag to draw rock, P to draw a deck or B to draw a building";
        const auto size = ImGui::CalcTextSize(hint);
        ImGui::GetWindowDrawList()->AddText({pos.x + (width - size.x) * .5f, pos.y + height * .44f},
                                            IM_COL32(174, 195, 190, 255), hint);
    }
    if (inspector) {
        ImGui::SameLine();
        ImGui::BeginChild("Context inspector", {sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        inspect(camera, graphics.materialRenderer());
        ImGui::EndChild();
    }
    // The footer stays visible while the inspector scrolls. A live grid scale is useful for
    // placement even when material and guide overlays are disabled.
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(brass, "%s", session.dirty() ? "Modified" : file.empty() ? "Untitled" : "Saved");
    ImGui::SameLine();
    ImGui::TextDisabled("|  %.1f px/m", camera.pixelsPerMeter(canvasView));
    ImGui::SameLine();
    ImGui::TextUnformatted(message.c_str());
    dialogs(camera, graphics);
    paintCanvas(graphics, camera, scale);
    // ImGui composites text at the current font density. Cache only visible label positions
    // with the canvas so a tooltip refresh never revisits the procedural structures.
    auto* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(pos, {pos.x + width, pos.y + height}, true);
    for (const auto& [pixel, reason] : rejectionLabels) {
        const ImVec2 labelPosition{pos.x + float(pixel.x) * width / canvasView.pixelWidth,
                                   pos.y + float(pixel.y) * height / canvasView.pixelHeight + 5 * u};
        drawList->AddText(labelPosition, IM_COL32(255, 164, 138, 255), reason.c_str());
    }
    for (const auto& note : canvasNotes) {
        const ImVec2 at{pos.x + float(note.at.x) * width / canvasView.pixelWidth,
                        pos.y + float(note.at.y) * height / canvasView.pixelHeight};
        drawList->AddText(at, IM_COL32(note.colour.r, note.colour.g, note.colour.b, 255), note.text.c_str());
    }
    gridLabels(pos, width, height);
    drawList->PopClipRect();
    ImGui::End();
}
void LevelEditor::draw(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& windowView,
                       float displayScale) {
    auto start = SDL_GetTicksNS();
    ui.begin(float(windowView.pixelHeight) / windowView.windowHeight, displayScale);
    workspace(graphics, camera, windowView, displayScale);
    color(graphics.drawTarget(), {22, 27, 29, 255});
    checkSdl(SDL_RenderClear(graphics.drawTarget()), "Clear workspace");
    ui.finish();
    uiMs = double(SDL_GetTicksNS() - start) / 1e6 - sceneMs;
}
} // namespace foundry
