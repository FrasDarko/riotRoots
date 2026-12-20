/// @file
/// @brief Outlines made of boxes, corners rounded off and smooth curves through control polygons: the
/// shared tools of every generator that turns rectangles drawn by a designer into cast, rounded shapes.
/// @details Metres, +X right, +Y down. A closed ring returned here keeps the solid on its right: the
/// outward normal of an edge from `a` to `b` is `(b.y - a.y, -(b.x - a.x))`. On screen the outline of
/// a solid runs clockwise and the outline of a hole in it counter-clockwise.
///
/// @code
///   // Two rooms side by side and a third on top of the first: one L-shaped outline.
///   const prkos::Bounds rooms[] = {{0, 6, 0, 4}, {6, 14, 0, 4}, {0, 6, -4, 0}};
///   std::vector<prkos::Ring> rings = prkos::geometry::boxOutlines(rooms);   // one ring, 6 corners
///   const prkos::Bounds door[] = {{5.5, 6.5, 2, 4}};
///   auto opened = prkos::geometry::boxOutlines(rooms, door); // a notch where the door is cut out
///
///   // Round its corners: each curve leaves its edges 1 m from the corner.
///   const std::vector<size_t> all{0, 1, 2, 3, 4, 5};
///   prkos::Ring cast = prkos::geometry::roundCorners(rings.front(), all, 1., {.steps = 8});
///
///   // Or one curve with continuous curvature: a corner with control points 1 m and 2 m along each
///   // edge leaves its edges exactly 1 m from the corner and runs straight beyond.
///   prkos::Ring controls{{-2, 0}, {-1, 0}, {0, 0}, {0, 1}, {0, 2}, ...};
///   prkos::Ring smooth = prkos::geometry::smoothRing(controls, .1);
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <span>

namespace prkos::geometry {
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
/// @param cutOut Boxes whose area is taken away again: the outline of what the boxes cover and these do
/// not. A cut that reaches the edge opens a notch, one inside leaves a hole.
/// @return Closed rings, solid on the right (see the file comment). Empty boxes are ignored.
std::vector<Ring> boxOutlines(std::span<const Bounds> boxes, std::span<const Bounds> cutOut = {});
/// @brief The closed curve of a control polygon: a uniform cubic B-spline, whose curvature never jumps.
/// @details The curve follows the polygon without passing through its points: where three control
/// points in a row lie on one line it touches that line at the middle one, where four do it runs
/// straight between the middle two, and a point given three times is a sharp corner of the curve.
/// It lies inside the convex hull of any four control points in a row, so a coordinate that four share
/// is kept exactly (an axis-aligned straight run stays on its line to the last bit).
/// @param stepM Longest chord of the polyline along a curved stretch, metres; a straight stretch is one
/// chord.
/// @param stretches When given, receives for every point of the curve the control point whose stretch
/// it lies on: the curve from near that point to near the next.
/// @return The curve as a closed polyline, without repeated points; the polygon itself when it has
/// fewer than three points.
Ring smoothRing(std::span<const WorldPoint> controls, double stepM, std::vector<size_t>* stretches = nullptr);
/// @brief A closed ring with fewer points: those left out lie no further from the new outline than their
/// own tolerance (Douglas and Peucker's method with a tolerance for every point).
/// @details For an outline that is rougher than its reader needs: give the points that matter a small
/// tolerance and the rest a large one.
/// @code
///   // the floor within 4 cm, the walls within 20
///   std::vector<double> tolerances(ring.size(), .2);
///   for (size_t i : floorPoints) { tolerances[i] = .04; }
///   prkos::Ring plain = prkos::geometry::simplifyRing(ring, tolerances);
/// @endcode
/// @param tolerancesM One for every point of `ring`, metres; a point with zero or less stays.
/// @return Points of `ring`, in their order; `ring` itself when fewer than three would be left or the
/// tolerances are not one a point. Narrow necks thinner than the tolerances may cross over themselves.
Ring simplifyRing(const Ring& ring, std::span<const double> tolerancesM);
} // namespace prkos::geometry
