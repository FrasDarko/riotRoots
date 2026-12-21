#include "app/layout.hpp"

#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "toolkit/uiContext.hpp"

#include <imgui.h>

#include <algorithm>

namespace michelsonMorley {
namespace {
constexpr ImGuiWindowFlags regionFlags = ImGuiWindowFlags_NoSavedSettings;

/// A collapsed region: a narrow strip with the button that opens it again.
void collapsedStrip(const char* id, ImGuiDir arrow, bool& collapsed, const char* tooltip) {
    ImGui::PushID(id);
    if (ImGui::ArrowButton("open", arrow)) {
        collapsed = false;
    }
    style::tip(tooltip);
    ImGui::PopID();
}

/// The small button in a region's corner that collapses it.
void collapseButton(const char* id, ImVec2 at, ImGuiDir arrow, bool& collapsed, const char* tooltip) {
    const ImVec2 keep = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(at);
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {2, 1});
    if (ImGui::ArrowButton("collapse", arrow)) {
        collapsed = true;
    }
    ImGui::PopStyleVar();
    style::tip(tooltip);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(keep);
}
} // namespace

void drawWindow(Workbench& bench, toolkit::UiContext& ui) {
    (void)ui;
    for (const std::unique_ptr<Workspace>& w : bench.workspaces()) {
        w->background(bench);
    }
    const ImGuiIO& io = ImGui::GetIO();
    Layout& layout = bench.layout();

    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    constexpr ImGuiWindowFlags whole = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_MenuBar |
                                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    const bool open = ImGui::Begin("MichelsonMorley", nullptr, whole);
    ImGui::PopStyleVar(2);
    if (!open) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginMenuBar()) {
        drawTopBar(bench);
        ImGui::EndMenuBar();
    }

    Workspace& space = bench.workspace();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float frame = ImGui::GetFrameHeight();
    const float toolbarHeight = frame + 10;
    const float statusHeight = frame + 4;
    const float gap = 5; // splitters
    const float collapsedWidth = frame + 6;
    const float bodyTop = origin.y + toolbarHeight;
    const float bodyHeight = std::max(100.f, avail.y - toolbarHeight - statusHeight);
    const float width = avail.x;

    // Toolbar.
    ImGui::SetCursorScreenPos(origin);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 5});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 4});
    if (ImGui::BeginChild("toolbar", {width, toolbarHeight}, ImGuiChildFlags_AlwaysUseWindowPadding,
                          regionFlags | ImGuiWindowFlags_NoScrollbar)) {
        drawToolbar(bench);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImDrawList* lines = ImGui::GetWindowDrawList();
    lines->AddLine({origin.x, bodyTop - 1}, {origin.x + width, bodyTop - 1}, style::separator);

    const bool full = layout.fullViewport;
    const float leftWidth = full                   ? 0
                            : layout.leftCollapsed ? collapsedWidth
                                                   : std::round(layout.left * width);
    const float rightWidth = full                    ? 0
                             : layout.rightCollapsed ? collapsedWidth
                                                     : std::round(layout.right * width);
    const float centreLeft = origin.x + leftWidth + (full ? 0 : gap);
    const float centreWidth = std::max(200.f, width - leftWidth - rightWidth - (full ? 0 : 2 * gap));
    const float transportHeight = frame * 2 + 14;
    // The timeline itself is `layout.bottom` of the body (about a fifth); the transport comes on top of it.
    const float bottomHeight =
        full || layout.bottomCollapsed
            ? transportHeight
            : transportHeight + std::max(frame * 2, std::round(layout.bottom * bodyHeight));
    const float viewportHeight = std::max(120.f, bodyHeight - bottomHeight - gap);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 6});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7, 5});

    // Left column.
    if (!full) {
        ImGui::SetCursorScreenPos({origin.x, bodyTop});
        if (ImGui::BeginChild("left", {leftWidth, bodyHeight}, ImGuiChildFlags_AlwaysUseWindowPadding,
                              regionFlags)) {
            if (layout.leftCollapsed) {
                collapsedStrip("left", ImGuiDir_Right, layout.leftCollapsed, "Show the left column");
            } else {
                space.left(bench);
            }
        }
        ImGui::EndChild();
        if (!layout.leftCollapsed) {
            collapseButton("left", {origin.x + leftWidth - frame - 2, bodyTop + 2}, ImGuiDir_Left,
                           layout.leftCollapsed, "Hide the left column");
            style::splitter("##split-left", true, {origin.x + leftWidth, bodyTop}, gap, bodyHeight,
                            layout.left, width, .1f, .4f);
        }
    }

    // Centre: the viewport, then the bottom strip.
    ImGui::SetCursorScreenPos({centreLeft, bodyTop});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    if (ImGui::BeginChild("viewport", {centreWidth, viewportHeight}, ImGuiChildFlags_None,
                          regionFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        drawViewport(bench);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    const float bottomTop = bodyTop + viewportHeight + gap;
    if (!full && !layout.bottomCollapsed) {
        style::splitter("##split-bottom", false, {centreLeft, bodyTop + viewportHeight}, gap, centreWidth,
                        layout.bottom, bodyHeight, .12f, .55f, true);
    }
    ImGui::SetCursorScreenPos({centreLeft, bottomTop});
    if (ImGui::BeginChild("bottom", {centreWidth, bodyHeight - viewportHeight - gap},
                          ImGuiChildFlags_AlwaysUseWindowPadding,
                          regionFlags | ImGuiWindowFlags_NoScrollbar)) {
        drawTransport(bench);
        if (!full && !layout.bottomCollapsed) {
            ImGui::Separator();
            if (ImGui::BeginChild("workspace-bottom", {0, 0}, ImGuiChildFlags_None, regionFlags)) {
                space.bottom(bench);
            }
            ImGui::EndChild();
        }
    }
    ImGui::EndChild();
    if (!full) {
        const ImVec2 corner{centreLeft + centreWidth - frame - 4, bottomTop + 2};
        if (layout.bottomCollapsed) {
            const ImVec2 keep = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(corner);
            collapsedStrip("bottom", ImGuiDir_Up, layout.bottomCollapsed, "Show the timeline");
            ImGui::SetCursorScreenPos(keep);
        } else {
            collapseButton("bottom", corner, ImGuiDir_Down, layout.bottomCollapsed,
                           "Hide the timeline (the transport stays)");
        }
    }

    // Right column: the Inspector.
    if (!full) {
        const float rightLeft = centreLeft + centreWidth + gap;
        style::splitter("##split-right", true, {centreLeft + centreWidth, bodyTop}, gap, bodyHeight,
                        layout.right, width, .12f, .45f, true);
        ImGui::SetCursorScreenPos({rightLeft, bodyTop});
        if (ImGui::BeginChild("right", {rightWidth, bodyHeight}, ImGuiChildFlags_AlwaysUseWindowPadding,
                              regionFlags)) {
            if (layout.rightCollapsed) {
                collapsedStrip("right", ImGuiDir_Left, layout.rightCollapsed, "Show the Inspector");
            } else {
                style::heading((std::string("Inspector  |  ") + space.inspectorLabel(bench)).c_str());
                space.right(bench);
            }
        }
        ImGui::EndChild();
        if (!layout.rightCollapsed) {
            collapseButton("right", {rightLeft + rightWidth - frame - 4, bodyTop + 2}, ImGuiDir_Right,
                           layout.rightCollapsed, "Hide the Inspector");
        }
    }
    ImGui::PopStyleVar(2);

    // Status bar.
    const float statusTop = bodyTop + bodyHeight;
    lines->AddLine({origin.x, statusTop}, {origin.x + width, statusTop}, style::separator);
    ImGui::SetCursorScreenPos({origin.x, statusTop + 1});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 2});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7, 2});
    if (ImGui::BeginChild("status", {width, statusHeight - 1}, ImGuiChildFlags_AlwaysUseWindowPadding,
                          regionFlags | ImGuiWindowFlags_NoScrollbar)) {
        drawStatusBar(bench);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::End();

    drawDialogs(bench);
    space.dialogs(bench);
    if (!io.WantTextInput || (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))) {
        handleShortcuts(bench);
    }
    if (!io.WantTextInput) {
        bench.workspace().shortcuts(bench);
    }
}
} // namespace michelsonMorley
