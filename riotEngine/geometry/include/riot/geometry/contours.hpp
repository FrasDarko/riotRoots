/// @file
/// @brief Outlines made of boxes, and corners rounded off: the shared tools of every generator that
/// turns rectangles drawn by a designer into cast, rounded shapes.
/// @details Metres, +X right, +Y down. A closed ring returned here keeps the solid on its right: the
/// outward normal of an edge from `a` to `b` is `(b.y - a.y, -(b.x - a.x))`. On screen the outline of
/// a solid runs clockwise and the outline of a hole in it counter-clockwise.
///
/// @code
///   // Two rooms side by side and a third on top of the first: one L-shaped outline.
///   const riot::Bounds rooms[] = {{0, 6, 0, 4}, {6, 14, 0, 4}, {0, 6, -4, 0}};
///   std::vector<riot::Ring> rings = riot::geometry::boxOutlines(rooms);   // one ring, 6 corners
///
///   // Round its corners: each curve leaves its edges 1 m from the corner.
///   const std::vector<size_t> all{0, 1, 2, 3, 4, 5};
///   riot::Ring cast = riot::geometry::roundCorners(rings.front(), all, 1., {.steps = 8});
/// @endcode
#pragma once
#include "riot/geometry/shapes.hpp"
#include <span>

namespace riot::geometry {
/// @brief How corners are rounded.
struct CornerStyle {
    int steps = 6;          ///< Segments of each corner's curve.
    double edgeShare = .45; ///< A curve takes at most this share of either edge it leaves.
    bool closed = true;     ///< The ring closes; an open line never rounds its two ends.
};
/// @brief The curve that rounds the corner `at` between the edge from `before` and the edge to `after`:
/// a quadratic curve with the corner as its control point, so it is tangent to both edges.
/// @param radiusM How far from the corner the curve leaves each edge, metres; at most
/// `style.edgeShare` of that edge. Zero gives the corner itself, `style.steps + 1` times.
/// @return `style.steps + 1` points from the edge coming from `before` to the edge going to `after`.
Ring cornerCurve(WorldPoint before, WorldPoint at, WorldPoint after, double radiusM,
                 const CornerStyle& style);
/// @brief Round chosen corners of a ring (or an open line), each by cornerCurve() between its original
/// neighbours.
/// @param corners Indices into `ring`, in any order. The ends of an open line stay as they are.
/// @param radiusM As for cornerCurve(). Zero or less returns `ring` unchanged.
Ring roundCorners(const Ring& ring, std::span<const size_t> corners, double radiusM,
                  const CornerStyle& style);
/// @brief The outline of the union of axis-aligned boxes: every boundary of the area they cover,
/// with collinear corners merged.
/// @details Boxes that overlap or share part of an edge join into one outline; boxes that touch at a
/// corner only do not. A space enclosed by boxes becomes a hole: a ring of its own, running the other
/// way. Rings start at their top-left corner and come in order of that corner (top to bottom, then
/// left to right). Exact: corners lie on the boxes' own coordinates. Cost O(n^2) cells for n boxes.
/// @return Closed rings, solid on the right (see the file comment). Empty boxes are ignored.
std::vector<Ring> boxOutlines(std::span<const Bounds> boxes);
} // namespace riot::geometry
