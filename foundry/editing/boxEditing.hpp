#pragma once
/// @file
/// @brief Drawing, moving and resizing a rectangle with the pointer, snapped to a grid and to the lines
/// of what is around it: the rules every rectangle tool shares (rooms, windows).
/// @details Metres, +Y down. Head-less; the editor keeps only the gesture.
/// @code
///   // A room's right edge is dragged: it follows the pointer, snapped to the 0.5 m grid or to the
///   // edge of a neighbour within reach.
///   unsigned edges = foundry::edgesNear(room, pressedAt, tolerance);          // == foundry::rightEdge
///   auto dragged = foundry::dragBox(room, edges, {pointer.x - pressedAt.x, pointer.y - pressedAt.y});
///   std::vector<foundry::SnapLine> lines;
///   foundry::peerLines(dragged, neighbours, true, reach, lines);
///   auto snap = foundry::snapAxis(dragged.left, dragged.right, false, true, lines, grid.x, reach);
///   pointer.x += snap.correction;                                            // then drag again
/// @endcode
#include "editing/gridSettings.hpp"
#include "prkos/geometry/shapes.hpp"
#include <optional>
#include <span>
#include <vector>

namespace foundry {
/// Edges of a box, as bits: which of them follow the pointer in a drag. None moves the whole box.
enum BoxEdge : unsigned { leftEdge = 1, rightEdge = 2, topEdge = 4, bottomEdge = 8 };
/// @return The edges of `box` within `tolerance` metres of `point`; 0 when it is near none.
unsigned edgesNear(prkos::Bounds box, prkos::WorldPoint point, double tolerance);
/// @return `box` with `edges` moved by `delta` (the whole box when `edges` is 0); dragged past each
/// other, two edges swap, so left stays left of right and top above bottom.
prkos::Bounds dragBox(prkos::Bounds box, unsigned edges, prkos::WorldPoint delta);
/// @brief A line on one axis that a dragged edge may snap to: the edge of another box.
struct SnapLine {
    double at;        ///< Its coordinate on the axis, metres.
    bool low = true;  ///< The box's lower edge on the axis (left or top) may snap to it.
    bool high = true; ///< The box's upper edge on the axis (right or bottom) may snap to it.
};
/// @brief Where one axis of a dragged box snaps.
struct AxisSnap {
    double correction{};          ///< Add to the pointer on this axis.
    std::optional<double> line{}; ///< The line snapped to; none when it snapped to the grid.
};
/// @brief Snap one axis of a box being drawn, moved or resized: the nearest line within `reachM` of a
/// moving edge wins, otherwise the moving edge goes to the grid (the lower one when both move).
/// @param low,high The box's extent on the axis as dragged; for a corner being drawn, both are its
/// coordinate.
/// @param grid The axis's grid; without a step only the lines are snapped to.
/// @param lowMoves,highMoves Which of the two edges follow the pointer; neither returns no correction.
AxisSnap snapAxis(double low, double high, bool lowMoves, bool highMoves, std::span<const SnapLine> lines,
                  const AxisGrid& grid, double reachM);
/// @brief Append the edges of `peers` on one axis (left and right for `horizontal`, else top and
/// bottom) that `box` may snap to: those of peers that come within `reachM` of it across the axis.
void peerLines(prkos::Bounds box, std::span<const prkos::Bounds> peers, bool horizontal, double reachM,
               std::vector<SnapLine>& out);
} // namespace foundry
