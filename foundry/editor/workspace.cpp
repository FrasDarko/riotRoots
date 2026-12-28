#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <tuple>

namespace foundry {
namespace {
constexpr ImVec4 brass{.94f, .73f, .40f, 1}, muted{.62f, .70f, .69f, 1};
struct ToolInfo {
    const char* name;
    const char* key;
    const char* hint;
    int tool;         ///< LevelEditor::Tool
    SDL_Keycode code; ///< The shortcut, as action() takes it
};
/// The toolbar, in the order a level is usually made: ground first, then buildings.
constexpr ToolInfo tools[] = {
    {"Select", "V",
     "Select a room, a tunnel, a platform, a lamp or an opening. Drag a room to move it, its edges and "
     "corners to "
     "resize it. Ctrl+click groups elements for a single drag. Drag empty space to pan. V",
     0, SDLK_V},
    {"Terrain", "T",
     "Draw and shape the rock. Drag a point to move it; Shift+drag (or Draw mode, D) draws a new level from "
     "left to right; click a line to select it; double-click empty space adds a point to it; double-click "
     "or right-click a point deletes it; Delete removes the selected line. T",
     1, SDLK_T},
    {"Building", "B",
     "Drag opposite corners to draw a room; rooms that share part of an edge are cast as one building. "
     "Drag a room to move it, its edges and corners to resize it. Snaps to the grid and to the edges "
     "and floors nearby; hold Alt to place freely. B",
     2, SDLK_B}};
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
    if (lampOn && hovered && !(pointerLamp.position == point)) {
        pointerLamp.position = point;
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
    if (buildingGesture()) {
        // Over the panels the pointer drives nothing that is not being dragged.
        if (hovered || dragging) {
            followBuildingGesture(point, reach, tolerance, io.KeyAlt);
        } else if (openingPreview) {
            openingPreview.reset(); // the pointer left the canvas
            draftCast = {};
            dirtyCanvas = true;
        } else if (hangPlace) {
            hangPlace.reset();
            dirtyCanvas = true;
        }
    } else if (dragging && roomSnap && !io.KeyAlt) {
        // A group goes by whole steps together: what is in it keeps its distances.
        const auto by = canvasGrid().by({point.x - origin.x, point.y - origin.y});
        point = {origin.x + by.x, origin.y + by.y};
    }
    if (dragging) {
        dirtyCanvas |= pointer.x != point.x || pointer.y != point.y;
    }
    if (hovered || dragging) {
        pointer = point;
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        editStart = SDL_GetTicksNS();
        switch (tool) {
        case Tool::Select:
            cancelGesture();
            {
                const auto previous = kind == Kind::BuildingLamp ? prkos::Id{} : selected;
                selectAt(point, tolerance);
                if (io.KeyCtrl && !selected.empty()) {
                    if (group.empty() && !previous.empty() && previous != selected) {
                        group.insert(previous);
                    }
                    if (!group.erase(selected)) {
                        group.insert(selected);
                    } else {
                        selected = group.empty() ? prkos::Id{} : *group.begin();
                    }
                    dragging = false;
                } else if (!group.contains(selected)) {
                    group.clear();
                }
                if (group.size() > 1) {
                    resizeEdges = 0;
                }
                if (selected.empty() && group.empty() && !dragging && !io.KeyCtrl && !io.KeyShift) {
                    panFromClick(point); // nothing under the pointer: dragging pans, as in the terrain editor
                }
            }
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
            if (buildingMode == BuildingMode::Lamp) {
                pressLamp(raw, tolerance);
                break;
            }
            if (buildingMode == BuildingMode::Opening) {
                // Press an opening to move or resize it; click any other structure to open it.
                cancelGesture();
                selected.clear();
                kind = Kind::None;
                // ... a window the same way; drag across a rear wall to draw one.
                if (!pickBuildingOpening(raw, tolerance) && !addBuildingOpening(raw, tolerance) &&
                    !pickBuildingWindow(raw, tolerance, true) && !startBuildingWindow(raw)) {
                    message = "Click a wall, a partition, a deck or a roof of a building to open it, or drag "
                              "across a rear wall to draw a window.";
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
    if (dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        // A gesture released over a panel never commits an edit behind the interface.
        const bool building = buildingGesture();
        dragging = false;
        dirtyCanvas = true;
        if (hovered) {
            editStart = SDL_GetTicksNS();
            if (building) {
                finishBuildingGesture(point);
            } else if (tool == Tool::Select &&
                       std::hypot(pointer.x - origin.x, pointer.y - origin.y) > 1e-8) {
                if (group.size() > 1) {
                    session.translateMany(group, {pointer.x - origin.x, pointer.y - origin.y});
                } else {
                    session.translate(selected, {pointer.x - origin.x, pointer.y - origin.y});
                }
                editName = "move";
                message = "Element moved.";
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
    if (!io.KeyCtrl && !io.KeyAlt && !io.KeySuper && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        showVegetation(!plantsShown);
        return;
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        action(SDLK_F2, camera, io.KeyShift);
        return;
    }
    if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        action(SDLK_Y, camera);
        return;
    }
    const std::pair<ImGuiKey, SDL_Keycode> keys[] = {
        {ImGuiKey_V, SDLK_V},       {ImGuiKey_B, SDLK_B},           {ImGuiKey_F1, SDLK_F1},
        {ImGuiKey_N, SDLK_N},       {ImGuiKey_O, SDLK_O},           {ImGuiKey_F2, SDLK_F2},
        {ImGuiKey_Z, SDLK_Z},       {ImGuiKey_Y, SDLK_Y},           {ImGuiKey_M, SDLK_M},
        {ImGuiKey_G, SDLK_G},       {ImGuiKey_H, SDLK_H},           {ImGuiKey_K, SDLK_K},
        {ImGuiKey_Home, SDLK_HOME}, {ImGuiKey_Delete, SDLK_DELETE}, {ImGuiKey_Escape, SDLK_ESCAPE},
        {ImGuiKey_T, SDLK_T},       {ImGuiKey_F, SDLK_F},           {ImGuiKey_D, SDLK_D}};
    for (const auto& [key, command] : keys) {
        if (ImGui::IsKeyPressed(key, false)) {
            ImGui::SetNavCursorVisible(false);
            action(command, camera, io.KeyShift);
            return;
        }
    }
    if (hovered && !io.NavVisible && (tunnelDraft || platformDraft) &&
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
            } else if (request == "Playground") {
                generatePlayground(camera);
            } else {
                action(request == "New" ? SDLK_N : SDLK_O, camera);
            }
        }
        ImGui::EndPopup();
    }
    const char* dialogTitle = prompt == Prompt::Image  ? "Export canvas PNG###Document input"
                              : prompt == Prompt::Open ? "Open level###Document input"
                                                       : "Save level as###Document input";
    if (showPrompt) {
        ImGui::OpenPopup(dialogTitle);
        showPrompt = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(470.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal(dialogTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("File path");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        const bool enter = ImGui::InputText(
            "##path", &input, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        tip("Enter the full or relative path for this operation. Enter confirms.");
        if (button(prompt == Prompt::Open ? "Open" : "Save", "Confirm the current file path.", !input.empty(),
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
    playgroundDialog(camera);
    lampDialog();
    if (help && !ImGui::IsPopupOpen("Foundry help")) {
        ImGui::OpenPopup("Foundry help");
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints(
        {0, 0}, {ImGui::GetIO().DisplaySize.x - 20.f, ImGui::GetIO().DisplaySize.y - 20.f});
    if (ImGui::BeginPopupModal("Foundry help", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25);
        for (const auto& t : tools) {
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
            "view. P toggles the vegetation preview. Tab moves focus between controls and shows help; Space "
            "activates them.");
        ImGui::TextWrapped("Undo requires an earlier edit. Redo requires an undone edit. Material and light "
                           "options require a GPU. A file path is required to confirm its dialog.");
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
    repainted = dirtyCanvas || paintedRevision != revision || lastScale != scale ||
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
    if (!gridScale.shown) {
        return;
    }
    const float u = ui.scale(), sx = width / float(canvasView.pixelWidth),
                sy = height / float(canvasView.pixelHeight);
    const float textHeight = ImGui::GetTextLineHeight(), pad = 4 * u;
    using Lines = std::vector<std::pair<double, double>>;
    const auto relative = [](const GridAxis& axis, double units) {
        return plain(units) + " " + std::string(symbolOf(axis.unit));
    };
    const auto metric = [](const GridAxis& axis) { return axis.unit.kind == GridUnit::Kind::Metre; };
    const auto metres = [](const GridScale::Axis& scale, double units) {
        return plain(units * scale.lines.unitM, 2) + " m";
    };
    // Every line gets a value unless the values would touch: then every 2nd, 5th, 10th ... strong line.
    const auto chosen = [](const GridScale::Axis& scale, float pixels, float room) {
        const double fine = scale.lines.minor * scale.lines.unitM;
        const double strong = scale.lines.major * scale.lines.unitM;
        const auto apart = [&](const Lines& lines, double stepM) {
            return lines.size() > 1 ? std::abs(lines[1].second - lines[0].second) * pixels
                   : stepM > 0      ? 1e9
                                    : 0;
        };
        if (fine > 0 && apart(scale.minor, fine) >= room) {
            return std::tuple{&scale.minor, scale.lines.minor, 1LL};
        }
        for (const long long every : {1, 2, 5, 10, 20, 50, 100}) {
            if (apart(scale.major, strong) * double(every) >= room) {
                return std::tuple{&scale.major, scale.lines.major, every};
            }
        }
        return std::tuple{&scale.major, scale.lines.major, 200LL};
    };
    auto* drawList = ImGui::GetWindowDrawList();
    const auto write = [&](ImVec2 at, const std::string& label, ImU32 colour) {
        drawList->AddText({at.x + u, at.y + u}, IM_COL32(10, 14, 16, 200),
                          label.c_str()); // a shadow over bright rock
        drawList->AddText(at, colour, label.c_str());
    };
    constexpr ImU32 bright = IM_COL32(176, 198, 206, 235), dim = IM_COL32(140, 160, 168, 220);
    const auto widest = [&](const GridAxis& axis, const GridScale::Axis& scale) {
        float out = 0;
        for (const Lines* lines : {&scale.major, &scale.minor}) {
            if (!lines->empty()) {
                for (const double at : {lines->front().first, lines->back().first}) {
                    out = std::max(out, ImGui::CalcTextSize(relative(axis, at).c_str()).x);
                    if (!metric(axis)) {
                        out = std::max(out, ImGui::CalcTextSize(metres(scale, at).c_str()).x);
                    }
                }
            }
        }
        return out;
    };
    // Along the x axis, below it, metres under another unit; an axis outside the canvas keeps its values at
    // the nearest edge.
    bool zeroWritten = false;
    if (grid.x.labels) {
        const bool both = !metric(grid.x);
        const float rows = both ? 2 * textHeight : textHeight;
        const float axisY =
            std::clamp(pos.y + float(gridScale.y.zero) * sy + pad, pos.y + pad, pos.y + height - rows - pad);
        const auto [lines, step, every] = chosen(gridScale.x, sx, widest(grid.x, gridScale.x) + 3 * pad);
        for (const auto& [units, pixel] : *lines) {
            if (std::llround(units / step) % every == 0) {
                const float at = pos.x + float(pixel) * sx + pad;
                write({at, axisY}, relative(grid.x, units), bright);
                if (both) {
                    write({at, axisY + textHeight}, metres(gridScale.x, units), dim);
                }
                zeroWritten |= units == 0;
            }
        }
    }
    // Along the y axis, to its right; its 0 is not repeated where the x axis has written it.
    if (grid.y.labels) {
        const bool both = !metric(grid.y);
        const float wide = widest(grid.y, gridScale.y);
        const float axisX = std::clamp(pos.x + float(gridScale.x.zero) * sx + pad, pos.x + pad,
                                       pos.x + width - wide * (both ? 2.f : 1.f) - 3 * pad);
        const auto [lines, step, every] = chosen(gridScale.y, sy, textHeight + 2 * pad);
        for (const auto& [units, pixel] : *lines) {
            if (std::llround(units / step) % every == 0 && (units != 0 || !zeroWritten)) {
                const float at = pos.y + float(pixel) * sy + u;
                const std::string label = relative(grid.y, units);
                write({axisX, at}, label, bright);
                if (both) {
                    write({axisX + ImGui::CalcTextSize(label.c_str()).x + 2 * pad, at},
                          metres(gridScale.y, units), dim);
                }
            }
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
        if (ImGui::BeginMenu("Examples")) {
            struct Example {
                const char* file;
                const char* label;
                const char* hint;
            };
            for (const Example item :
                 {Example{"set-in-rock", "Buildings in the rock",
                          "Explore rooms, tunnels and a platform cast in one piece and set into a terrain."},
                  {"set-in-rock-2", "Settlement in the rock",
                   "Explore twelve rooms, three tunnels and three platforms spread over a long terrain."},
                  {"windows", "Windows",
                   "Explore mosaics, panoramas, clerestories and vents fitted to walls, a column and rock."},
                  {"greenhouse", "Greenhouses",
                   "Explore glass roofs on rooms of several heights, and one under a hill that stays "
                   "closed."},
                  {"lamps", "Lamps in rooms",
                   "Explore glass lamps cast into three rooms, held by walls and ceilings, one of them off."},
                  {"rock-gallery", "Rock gallery",
                   "Shape a generated rock terrain: drag the points of its walk lines (Terrain tool)."}}) {
                if (option(item.label, item.hint)) {
                    try {
                        session.useExample(prkos::LevelDocument::load(
                            std::filesystem::path(SDL_GetBasePath()) / "assets/levels/examples" /
                            (std::string(item.file) + ".json")));
                        selected.clear();
                        group.clear();
                        kind = Kind::None;
                        tool = Tool::Select;
                        cancelGesture();
                        if (session.document().terrain && session.document().buildingRooms.empty()) {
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
    ImGui::SameLine();
    if (ImGui::Button("Tools")) {
        ImGui::OpenPopup("Tools menu");
    }
    traceItem("Tools");
    tip("Make a whole level at once.");
    if (ImGui::BeginPopup("Tools menu")) {
        if (option("Generate Playground...",
                   "A new level of test gaps, slopes, tunnels and buildings, to a character's measures.")) {
            showPlayground = true;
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
    vegetationControls();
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
        if (!first) {
            ImGui::SameLine();
        }
        first = false;
        if (toggled(int(tool) == t.tool, t.name, t.hint)) {
            action(t.code, camera);
        }
    }
    if (ImGui::GetContentRegionAvail().x > 0 && io.DisplaySize.x >= 485 * u) {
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
    if (tool == Tool::Building) {
        const std::tuple<BuildingMode, const char*, const char*> modes[] = {
            {BuildingMode::Room, "Room",
             "Draw rooms: drag a rectangle; drag a room to move it, its edges to resize it. A double click "
             "on "
             "a wall opens it. B cycles the modes."},
            {BuildingMode::Opening, "Opening",
             "Open the structure: click a wall, a partition, a deck or a roof; drag an opening to move it, "
             "an end to resize it. Drag across a rear wall to draw a window of the chosen kind. B cycles the "
             "modes."},
            {BuildingMode::Tunnel, "Tunnel",
             "Draw tunnels: corridors, slopes and shafts, one point per click; a click on a tunnel starts a "
             "branch. B cycles the modes."},
            {BuildingMode::Platform, "Platform",
             "Draw platforms along their top, one point per click: a bridge, a cantilever or a ramp; the "
             "supports are placed for them. B cycles the modes."},
            {BuildingMode::Lamp, "Lamp",
             "Hang lamps: click near a wall, the ceiling or the floor of a room; with a lamp selected a "
             "click "
             "there adds a mount to it. Drag its mounts, contacts and balloons. B cycles the modes."}};
        for (const auto& [mode, label, hint] : modes) {
            if (toggled(buildingMode == mode, label, hint)) {
                chooseBuildingMode(mode);
            }
            ImGui::SameLine(0, mode == BuildingMode::Lamp ? -1.f : 2 * u);
        }
        if (buildingMode == BuildingMode::Opening) {
            chooseWindowKind();
            ImGui::SameLine();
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
    if (tool == Tool::Building || (tool == Tool::Select && kind != Kind::None)) {
        ImGui::Checkbox("Snap", &roomSnap);
        traceItem("Snap");
        tip("Snap to the edges and floors of the buildings nearby, then to the grid set in Display. A group "
            "moves by whole steps. Hold Alt to bypass.");
        ImGui::SameLine();
    }
    if (tool == Tool::Terrain) {
        ImGui::Checkbox("Snap###Snap terrain", &terrainSnap);
        traceItem("Snap terrain");
        tip("Snap the points of terrain lines to the grid set in Display while they are dragged or added. "
            "Hold "
            "Alt to bypass. The rock's edge is generated round the line and does not follow the grid.");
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
    if (button("Inspector", "Show or hide authored properties and display options.")) {
        inspector = !inspector;
    }
    ImGui::TextDisabled(
        "%s", markingClearing
                  ? "Vegetation   |   Drag a rectangle to clear plants. Right-click or Esc to cancel."
                  : toolHint());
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
        SDL_Log("canvas %.3f %.3f %.8f %.8f %.8f", pos.x + width * .5f, pos.y + height * .5f, camera.center.x,
                camera.center.y, camera.pixelsPerMeter(canvasView) * width / next.pixelWidth);
    }
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    auto cursor = canvasView.toPixels(io.MousePos.x - pos.x, io.MousePos.y - pos.y);
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(canvas.get()), pos,
                                         {pos.x + width, pos.y + height});
    const bool overMinimap = minimap(graphics, camera, pos.x, pos.y, width, height);
    try {
        if (markingClearing) {
            clearingInput(camera, cursor, hovered && !overMinimap);
        } else {
            canvasInput(camera, cursor, scale, hovered && !overMinimap);
        }
        shortcuts(camera, hovered);
    } catch (const std::exception& ex) {
        cancelGesture();
        message = ex.what();
    }
    clampCamera(camera, canvasView);
    const auto& doc = session.document();
    if (!doc.terrain && doc.buildingRooms.empty() && doc.buildingTunnels.empty() &&
        doc.buildingPlatforms.empty() && tool == Tool::Select) {
        const char* hint = "Press T and Shift+drag to draw rock or B to draw a building";
        const auto size = ImGui::CalcTextSize(hint);
        ImGui::GetWindowDrawList()->AddText({pos.x + (width - size.x) * .5f, pos.y + height * .44f},
                                            IM_COL32(174, 195, 190, 255), hint);
    }
    if (inspector) {
        ImGui::SameLine();
        ImGui::BeginChild("Context inspector", {sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        inspect(camera);
        ImGui::EndChild();
    }
    // The footer stays visible while the inspector scrolls. A live grid scale is useful for
    // placement even when material and guide overlays are disabled.
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(brass, "%s", session.dirty() ? "Modified" : file.empty() ? "Untitled" : "Saved");
    ImGui::SameLine();
    ImGui::TextDisabled("|  %.1f px/m", camera.pixelsPerMeter(canvasView));
    ImGui::SameLine();
    if (hovered && !overMinimap) {
        // Where the pointer is; in a gesture, where it snapped to.
        const auto at = dragging || buildingGesture() ? pointer : camera.unproject(cursor, canvasView);
        const std::string x = readout(grid.x, profile.get(), grid.origin.x, at.x),
                          y = readout(grid.y, profile.get(), grid.origin.y, at.y);
        ImGui::TextDisabled("|  x %s   y %s%s", x.c_str(), y.c_str(),
                            grid.local() ? "   from the local origin" : "");
        ImGui::SameLine();
    }
    ImGui::TextUnformatted(message.c_str());
    dialogs(camera, graphics);
    updateVegetation(graphics);
    paintCanvas(graphics, camera, scale);
    // ImGui composites text at the current font density. Cache only visible label positions
    // with the canvas so a tooltip refresh never revisits the buildings.
    auto* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(pos, {pos.x + width, pos.y + height}, true);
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
