/// @file
/// @brief What a workspace adds to the viewport: an interaction tool that gets the pointer in plane
/// coordinates, draws its overlay after the picture and cancels on Esc.
/// @details The viewport (panels/viewport.cpp) draws the preview's picture fitted into its panel, with its
/// own pan and zoom of the picture (separate from the scene camera: the wheel zooms, the middle button
/// pans, whatever the tool). Then it hands the active tool of the active workspace (`Workspace::tools`,
/// chosen in the toolbar) the pointer and an overlay layer:
///
/// - `pointer` is called every frame while the pointer is over the viewport or a drag that began there is
///   held, with the plane point under it (`ViewportPointer::world`, metres, y down; empty off the picture,
///   so a click there places nothing). Return true when the tool used the left button this frame, so the
///   viewport does not also pan with it.
/// - `overlay` draws outlines, handles and labels with `ViewportFrame::draw` after the picture, using
///   `toPanel` for plane points. Overlays never enter clean captures (those are written from the picture
///   alone).
/// - `cancel` is called on Esc while the viewport has focus (and no text field has it): end a drag, drop a
///   rubber band, put a moved object back. Return whether there was something to cancel.
///
/// Tools change documents only through studio commands (one history entry per gesture, a live edit while
/// dragging); they keep only how they look and what the gesture holds.
///
/// @code
///   class ProbeTool final : public ViewportTool {
///   public:
///       const char* name() const override { return "Probe"; }
///       bool pointer(Workbench& bench, const ViewportFrame&, const ViewportPointer& p) override {
///           if (p.pressed && p.button == 0 && p.world) { bench.preview().setProbe(*p.world); return true; }
///           return false;
///       }
///       void overlay(Workbench& bench, const ViewportFrame& frame) override {
///           if (auto at = bench.preview().view.probe) { frame.draw->AddCircle(frame.toPanel(*at), 6,
///           colour); }
///       }
///   };
///   workspace.tools.push_back(std::make_unique<ProbeTool>());
/// @endcode
#pragma once
#include "studio/display.hpp"

#include <imgui.h>

#include <optional>

namespace michelsonMorley {
class Workbench;

/// @brief What a tool sees of the viewport this frame.
struct ViewportFrame {
    ImageFit fit{};                ///< Where the picture lies (logical window units).
    prkos::aether::GridMap map{};  ///< The plane rectangle and grid of the picture shown.
    bool picture = false;          ///< A picture is shown; without one nothing maps to the plane.
    ImVec2 panelMin{}, panelMax{}; ///< The viewport's rectangle.
    ImDrawList* draw = nullptr;    ///< The overlay layer: after the picture, clipped to the panel.

    /// @return The plane point under a window position, or nothing off the picture.
    std::optional<WorldPoint> toWorld(ImVec2 at) const {
        if (!picture) {
            return std::nullopt;
        }
        return panelToWorld(fit, at.x, at.y, map);
    }
    /// @return The window position of a plane point.
    ImVec2 toPanel(WorldPoint world) const {
        const WorldPoint p = worldToPanel(fit, world, map);
        return {float(p.x), float(p.y)};
    }
    /// @return Window units per metre of the plane at the current zoom (0 without a picture).
    double unitsPerMetre() const {
        if (!picture || map.size.width <= 0 || map.area.width() <= 0) {
            return 0;
        }
        return fit.width / map.area.width();
    }
};

/// @brief The pointer over the viewport this frame.
struct ViewportPointer {
    ImVec2 panel{};                    ///< Window position.
    std::optional<WorldPoint> world{}; ///< The plane point under it; empty off the picture.
    bool hovered = false;              ///< Over the viewport, nothing in front of it.
    bool pressed = false;              ///< The left button went down this frame (over the viewport).
    bool released = false;             ///< It went up this frame (after a press over the viewport).
    bool down = false;                 ///< It is held (after a press over the viewport).
    bool doubleClicked = false;
    bool rightPressed = false;
    ImVec2 dragDelta{}; ///< Since the press, window units.
    bool shift = false, ctrl = false, alt = false;
};

class ViewportTool {
public:
    virtual ~ViewportTool() = default;
    /// @return The toolbar's label ("Select", "Move", "Slit Wall").
    virtual const char* name() const = 0;
    /// @return The toolbar's tooltip.
    virtual const char* hint() const {
        return "";
    }
    /// @return Whether the tool used the left button this frame (see the file comment).
    virtual bool pointer(Workbench& bench, const ViewportFrame& frame, const ViewportPointer& pointer) = 0;
    /// @brief Draw after the picture (never in clean captures).
    virtual void overlay(Workbench& bench, const ViewportFrame& frame) {
        (void)bench;
        (void)frame;
    }
    /// @brief Esc. @return Whether there was something to cancel.
    virtual bool cancel(Workbench& bench) {
        (void)bench;
        return false;
    }
};
} // namespace michelsonMorley
