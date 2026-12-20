/// @file
/// @brief Pointer snapping of a room rectangle while it is drawn, moved or resized.
#include "editing/boxEditing.hpp"
#include "editor/levelEditor.hpp"
#include <algorithm>
#include <cmath>

namespace foundry {
void LevelEditor::snapBoxPointer(prkos::WorldPoint& point, double reach, bool bypass,
                                 std::optional<prkos::Bounds> moved, std::span<const prkos::Bounds> peers) {
    snapX.reset();
    snapY.reset();
    if (!roomSnap || bypass) {
        return;
    }
    const bool moving = moved.has_value();
    if (moving && std::hypot(point.x - origin.x, point.y - origin.y) < .001) {
        return;
    }
    // The rectangle as dragged; a corner being drawn is a point, and the room it starts reaches the
    // origin across each axis.
    prkos::Bounds b{point.x, point.x, point.y, point.y}, across = b;
    if (moving) {
        b = across = dragBox(*moved, resizeEdges, {point.x - origin.x, point.y - origin.y});
    } else if (dragging) {
        across = {std::min(point.x, origin.x), std::max(point.x, origin.x), std::min(point.y, origin.y),
                  std::max(point.y, origin.y)};
    }
    const SnapGrid steps = canvasGrid();
    auto axis = [&](bool horizontal, double& cursor, std::optional<double>& target) {
        const unsigned lower = horizontal ? leftEdge : topEdge, upper = horizontal ? rightEdge : bottomEdge;
        // A corner being drawn is both edges at once.
        const bool lowMoves = !moving || !resizeEdges || (resizeEdges & lower);
        const bool highMoves = !moving || !resizeEdges || (resizeEdges & upper);
        std::vector<SnapLine> lines;
        peerLines(across, peers, horizontal, reach, lines);
        const auto snap = horizontal ? snapAxis(b.left, b.right, lowMoves, highMoves, lines, steps.x, reach)
                                     : snapAxis(b.top, b.bottom, lowMoves, highMoves, lines, steps.y, reach);
        cursor += snap.correction;
        target = snap.line;
    };
    axis(true, point.x, snapX);
    axis(false, point.y, snapY);
}
} // namespace foundry
