/// @file
/// @brief One workspace of the window (Effect, Scene, Lighting, Performance): the panels it puts into the
/// window's regions, its viewport tools and the document kind its Save button saves.
/// @details The shell lays the window out once for all workspaces (app/shell.cpp): top bar, toolbar,
/// left column, the viewport in the centre, the Inspector column on the right, the bottom strip (the
/// transport bar, always, then the workspace's own content) and the status bar. A workspace fills only its
/// slots; the viewport, the transport, the top bar and the status bar are shared, as are the session, the
/// scene, the seed, the camera and the instances (all in the `Workbench`). Switching documents restores
/// their individual clocks and temporary values on the same preview worker.
///
/// Each slot is called inside an ImGui child window that the shell sized; draw with plain ImGui and send
/// studio commands through the workbench. A workspace's own state is how its panels look (open nodes, a
/// tab, a scroll); what it has selected lives in `Workbench::selection(name())`, so it survives a switch and
/// goes into the session.
///
/// The four workspaces are made in panels/workspaces.cpp (`makeWorkspaces`), in switch order.
///
/// @code
///   class LightingWorkspace final : public Workspace {
///   public:
///       LightingWorkspace() { tools.push_back(std::make_unique<ProbeTool>()); }
///       const char* name() const override { return "Lighting"; }
///       DocumentKind saves() const override { return DocumentKind::Scene; }
///       void left(Workbench& bench) override { drawSceneTree(bench); }
///       void right(Workbench& bench) override { drawLightingInspector(bench); }
///       void bottom(Workbench& bench) override { drawProfileTable(bench); }
///   };
/// @endcode
#pragma once
#include "app/viewportTool.hpp"
#include "studio/files.hpp"

#include <memory>
#include <vector>

namespace michelsonMorley {
class Workbench;

class Workspace {
public:
    virtual ~Workspace() = default;
    /// @return "Effect", "Scene", "Lighting" or "Performance": the switch's label and the session's value.
    virtual const char* name() const = 0;
    /// @return The kind of document the Save button saves here (the workspace's active one of that kind).
    virtual DocumentKind saves() const = 0;
    /// @return The Inspector's visible label now ("Effect", "Instance", "Scene", "Obstacle", "Light", ...).
    virtual const char* inspectorLabel(const Workbench& bench) const {
        (void)bench;
        return name();
    }

    /// @brief The left column: library, trees.
    virtual void left(Workbench& bench) = 0;
    /// @brief The right column: the Inspector.
    virtual void right(Workbench& bench) = 0;
    /// @brief The bottom strip under the transport bar: the timeline or the measurement graphs.
    virtual void bottom(Workbench& bench) {
        (void)bench;
    }
    /// @brief The workspace's commands in the toolbar, after its tools.
    virtual void toolbar(Workbench& bench) {
        (void)bench;
    }
    /// @brief Controls above the viewport, after the shared ones (channel, scene, camera, grid size).
    virtual void viewportBar(Workbench& bench) {
        (void)bench;
    }
    /// @brief The workspace's own popups, called every frame whichever region is shown.
    virtual void dialogs(Workbench& bench) {
        (void)bench;
    }
    /// @brief Keyboard shortcuts of the workspace (only when no text field has the keyboard).
    virtual void shortcuts(Workbench& bench) {
        (void)bench;
    }
    /// @brief Once per frame for every workspace, shown or not, before the window is drawn: work that goes
    /// on whichever workspace is shown (a measurement that ends, a document it follows). Draws nothing.
    virtual void background(Workbench& bench) {
        (void)bench;
    }

    /// The viewport tools, in toolbar order; the first is active at the start.
    std::vector<std::unique_ptr<ViewportTool>> tools;
    std::size_t activeTool = 0;
    /// @return The active tool, or null when the workspace has none.
    ViewportTool* tool() const {
        return activeTool < tools.size() ? tools[activeTool].get() : nullptr;
    }
};

/// @return The four workspaces in switch order: Effect, Scene, Lighting, Performance (panels/workspaces.cpp).
std::vector<std::unique_ptr<Workspace>> makeWorkspaces();
} // namespace michelsonMorley
