#include "levelEditor.hpp"
#include "workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
namespace {
constexpr ImVec4 brass{.94f, .73f, .40f, 1}, muted{.62f, .70f, .69f, 1};
struct ToolInfo {
    const char* name;
    const char* key;
    const char* hint;
};
constexpr ToolInfo tools[] = {
    {"Select", "V",
     "Select a deck, mount, reservation edge or functional space. Drag a deck vertex or room edge to "
     "reshape it. Ctrl+click groups authored owners for a single drag. Shift+click cycles spaces under the "
     "pointer, including rear rooms. V"},
    {"Surface", "P",
     "Click two or more vertices in either horizontal direction for a flat or sloped gameplay surface. Enter "
     "commits. "
     "Escape cancels. P"},
    {"Mount", "A",
     "Click a physical bearing below a deck. Only reachable mounts can support construction. A"},
    {"Reserve", "R", "Drag two opposite corners to protect a rectangular metric area from construction. R"},
    {"Region", "B",
     "Drag opposite corners to define a functional room in metres. Select its interior to move it or drag "
     "its edges and corners to resize. B"}};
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
void LevelEditor::canvasInput(riot::Camera& camera, riot::PixelPoint cursor, float scale, bool hovered) {
    const auto& io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0) {
        camera.zoomAt(cursor, io.MouseWheel, canvasView);
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        panning = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        panning = false;
    }
    if (panning) {
        camera.pan(canvasView.toPixels(io.MouseDelta.x, io.MouseDelta.y), canvasView);
    }
    const auto point = camera.unproject(cursor, canvasView);
    if (dragging || (hovered && !draft.empty() && tool == Tool::Surface)) {
        dirtyCanvas |= pointer.x != point.x || pointer.y != point.y;
    }
    pointer = point;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        editStart = SDL_GetTicksNS();
        switch (tool) {
        case Tool::Select:
            cancelGesture();
            {
                const auto previous = fieldSelection.empty() ? selected : riot::organic::Id{};
                selectAt(point, 9 * scale / camera.pixelsPerMeter(canvasView), io.KeyShift,
                         why && !io.KeyCtrl && group.empty());
                selectedVertex = vertex;
                if (io.KeyCtrl && !selected.empty() && fieldSelection.empty()) {
                    if (group.empty() && !previous.empty() && previous != selected) {
                        group.insert(previous);
                    }
                    if (!group.erase(selected)) {
                        group.insert(selected);
                    } else {
                        selected = group.empty() ? riot::organic::Id{} : *group.begin();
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
            }
            break;
        case Tool::Surface:
            if (draft.empty() ||
                ((draft.size() == 1 || ((point.x > draft.back().x) == (draft[1].x > draft[0].x))) &&
                 std::abs(point.x - draft.back().x) >= riot::minimumPointSpacingM)) {
                draft.push_back(point);
                dirtyCanvas = true;
                message = "Enter finishes the surface.";
            } else {
                message = "The tread needs 0.025 m of horizontal advance in the chosen direction. Its height "
                          "is unrestricted by this tool.";
            }
            break;
        case Tool::Anchor:
            session.addAnchor(point);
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
        }
    }
    if (dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        // A gesture released over a panel never commits an edit behind the interface.
        dragging = false;
        dirtyCanvas = true;
        if (hovered) {
            editStart = SDL_GetTicksNS();
            if (tool == Tool::Select && std::hypot(pointer.x - origin.x, pointer.y - origin.y) > 1e-8) {
                if (group.size() > 1) {
                    session.translateMany(group, {pointer.x - origin.x, pointer.y - origin.y});
                } else if (kind == Kind::Surface) {
                    session.reshape(selected, preview());
                } else if (kind == Kind::Region) {
                    for (auto region : session.document().regions) {
                        if (region.id == selected) {
                            region.bounds = regionPreview(region.bounds);
                            session.updateRegion(std::move(region));
                            break;
                        }
                    }
                } else {
                    session.translate(selected, {pointer.x - origin.x, pointer.y - origin.y});
                }
                editName = "reshape";
                message = "Element updated.";
            } else if (tool == Tool::Region) {
                selected = session.addRegion({std::min(origin.x, point.x), std::max(origin.x, point.x),
                                              std::min(origin.y, point.y), std::max(origin.y, point.y)});
                kind = Kind::Region;
                fieldSelection.clear();
                focusSelection = true;
                inspector = true;
                editName = "region";
                message = "Functional region created.";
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
void LevelEditor::shortcuts(riot::Camera& camera, bool hovered) {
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
    const std::pair<ImGuiKey, SDL_Keycode> keys[] = {
        {ImGuiKey_V, SDLK_V},           {ImGuiKey_P, SDLK_P},          {ImGuiKey_A, SDLK_A},
        {ImGuiKey_B, SDLK_B},           {ImGuiKey_R, SDLK_R},          {ImGuiKey_W, SDLK_W},
        {ImGuiKey_F1, SDLK_F1},         {ImGuiKey_N, SDLK_N},          {ImGuiKey_O, SDLK_O},
        {ImGuiKey_F2, SDLK_F2},         {ImGuiKey_S, SDLK_S},          {ImGuiKey_Z, SDLK_Z},
        {ImGuiKey_Y, SDLK_Y},           {ImGuiKey_M, SDLK_M},          {ImGuiKey_L, SDLK_L},
        {ImGuiKey_G, SDLK_G},           {ImGuiKey_H, SDLK_H},          {ImGuiKey_Home, SDLK_HOME},
        {ImGuiKey_Delete, SDLK_DELETE}, {ImGuiKey_Escape, SDLK_ESCAPE}};
    for (const auto& [key, command] : keys) {
        if (ImGui::IsKeyPressed(key, false)) {
            ImGui::SetNavCursorVisible(false);
            action(command, camera, io.KeyShift);
            return;
        }
    }
    if (hovered && !io.NavVisible && tool == Tool::Surface && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        action(SDLK_RETURN, camera);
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
void LevelEditor::dialogs(riot::Camera& camera) {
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
    const char* dialogTitle = prompt == Prompt::Open   ? "Open level###Document input"
                              : prompt == Prompt::Seed ? "Procedural seed###Document input"
                                                       : "Save level as###Document input";
    if (showPrompt) {
        ImGui::OpenPopup(dialogTitle);
        showPrompt = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(470.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal(dialogTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool seed = prompt == Prompt::Seed;
        ImGui::TextUnformatted(seed ? "Unsigned 32-bit seed" : "Foundry document path");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        const bool enter =
            ImGui::InputText(seed ? "##seed" : "##path", &input,
                             ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        tip(seed ? "Enter a whole number from 0 to 4294967295. Enter applies it."
                 : "Enter the full or relative path of a Foundry JSON document. Enter confirms.");
        if (button(seed                     ? "Apply"
                   : prompt == Prompt::Open ? "Open"
                                            : "Save",
                   seed ? "Apply this generation seed." : "Confirm the current file path.", !input.empty(),
                   "Enter a value first.") ||
            (enter && !input.empty())) {
            try {
                editStart = SDL_GetTicksNS();
                accept(camera);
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
            ImGui::TextColored(brass, "%s   %s", t.key, t.name);
            ImGui::TextWrapped("%s", t.hint);
        }
        ImGui::TextWrapped(
            "Middle-drag or arrow keys over the canvas pan. Wheel zooms around the pointer. "
            "Home fits the document. Tab moves focus between controls and shows help; Space activates them.");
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
void LevelEditor::paintCanvas(Graphics& graphics, const riot::Camera& camera, float scale) {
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
void LevelEditor::workspace(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view,
                            float scale) {
    auto& io = ImGui::GetIO();
    float u = ui.scale();
    materialAvailable = graphics.materialRenderer() && session.document().versions.assets == "slikarski-c-1";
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
    for (int i = 0; i < int(std::size(tools)); ++i) {
        if (i) {
            ImGui::SameLine();
        }
        const bool active = int(tool) == i;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{.24f, .34f, .32f, 1});
            ImGui::PushStyleColor(ImGuiCol_Text, brass);
        }
        if (button(tools[i].name, tools[i].hint)) {
            constexpr SDL_Keycode keys[] = {SDLK_V, SDLK_P, SDLK_A, SDLK_R, SDLK_B};
            action(keys[i], camera);
        }
        if (active) {
            ImGui::PopStyleColor(2);
        }
    }
    if (ImGui::GetContentRegionAvail().x > 0 && io.DisplaySize.x >= 485 * u) {
        ImGui::SameLine();
    }
    if (tool == Tool::Surface) {
        if (button("Finish", "Commit the drafted surface. Enter", draft.size() >= 2,
                   "Place at least two vertices advancing in either horizontal direction.")) {
            action(SDLK_RETURN, camera);
        }
        ImGui::SameLine();
    }
    if (button("Fit", "Fit all authored surfaces, mounts and reservations into the canvas. Home")) {
        action(SDLK_HOME, camera);
    }
    ImGui::SameLine();
    if (button("Inspector", "Show or hide authored properties, Why? decisions and display options.")) {
        inspector = !inspector;
    }
    const auto avail = ImGui::GetContentRegionAvail();
    const float sidebar = inspector ? std::min(255 * u, avail.x * .40f) : 0;
    const float width = std::max(1.f, avail.x - sidebar - (inspector ? ImGui::GetStyle().ItemSpacing.x : 0));
    const float height = std::max(1.f, avail.y - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.y);
    auto pos = ImGui::GetCursorScreenPos();
    const riot::Viewport next{std::max(1, int(std::lround(width))), std::max(1, int(std::lround(height))),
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
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    if (ImGui::IsKeyDown(ImGuiKey_F12)) {
        SDL_Log("canvas %.3f %.3f %.8f %.8f %.8f", pos.x + width * .5f, pos.y + height * .5f, camera.center.x,
                camera.center.y, camera.pixelsPerMeter(canvasView) * width / next.pixelWidth);
    }
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    auto cursor = canvasView.toPixels(io.MousePos.x - pos.x, io.MousePos.y - pos.y);
    try {
        canvasInput(camera, cursor, scale, hovered);
        shortcuts(camera, hovered);
    } catch (const std::exception& ex) {
        cancelGesture();
        message = ex.what();
    }
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(canvas.get()), pos,
                                         {pos.x + width, pos.y + height});
    if (session.document().authored.paths.empty() && session.document().regions.empty() && draft.empty() &&
        tool == Tool::Select) {
        const char* hint = "Choose Surface to draw a level";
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
    ImGui::TextUnformatted(message.c_str());
    dialogs(camera);
    paintCanvas(graphics, camera, scale);
    // ImGui composites text at the current font density. Cache only visible label positions
    // with the canvas so a tooltip refresh never revisits the procedural structures.
    auto* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(pos, {pos.x + width, pos.y + height}, true);
    for (const auto& [pixel, reason] : rejectionLabels) {
        const ImVec2 labelPosition{pos.x + float(pixel.x) * width / canvasView.pixelWidth,
                                   pos.y + float(pixel.y) * height / canvasView.pixelHeight + 5 * u};
        drawList->AddText(labelPosition, IM_COL32(255, 164, 138, 255), reason);
    }
    drawList->PopClipRect();
    ImGui::End();
}
void LevelEditor::draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& windowView,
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
