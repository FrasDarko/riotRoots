/// @file
/// @brief Union, difference and intersection of polygons with holes, keeping a label on every edge: for
/// generators that join shapes of any angle (tunnels, their junctions, a tunnel's structure and a room's
/// wall) and need to know afterwards what each edge of the result was.
/// @details Metres, +X right, +Y down. A region is a set of closed rings with the solid on their right (the
/// file comment of contours.hpp): an outline runs clockwise on screen, a hole in it counter-clockwise. A
/// point belongs to a region when its rings wind round it (non-zero winding), so the rings of one region
/// may overlap: two outlines that overlap cover their union. Every edge of a result lies on an edge of an
/// input and carries that edge's label (where edges of both inputs coincide, the first input's). Points
/// of the inputs are kept bit for bit; new points are where edges cross. Points closer than a micrometre
/// are one (the first of them), and a point closer than that to an edge lies on it: shapes that should
/// meet but were computed apart still do. Pure and deterministic.
///
/// @code
///   using prkos::geometry::LabelledRing;
///   const LabelledRing hall = prkos::geometry::labelled({{0, 0}, {6, 0}, {6, 4}, {0, 4}}, 1);
///   const LabelledRing ramp = prkos::geometry::labelled({{5, 1}, {9, 2}, {9, 3}, {5, 2}}, 2);
///   auto joined = prkos::geometry::combine({&hall, 1}, {&ramp, 1}, prkos::geometry::BooleanOp::Union);
///   // One ring: the hall's edges labelled 1, the ramp's part outside it labelled 2, and two crossing
///   // points where the ramp leaves the hall.
///   auto carved = prkos::geometry::combine({&hall, 1}, {&ramp, 1}, prkos::geometry::BooleanOp::Difference);
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::geometry {
/// @brief A closed ring, solid on its right, with a label on each edge.
struct LabelledRing {
    Ring ring;
    std::vector<std::uint32_t> labels; ///< One per edge: from point k to point k + 1, the last back to 0.
    /// One per point of a result: whether it is a crossing of edges of the inputs rather than a point of
    /// an input. Ignored, and may be empty, on input.
    std::vector<bool> crossings;
    bool operator==(const LabelledRing&) const = default;
};
/// @return The ring with every edge labelled `label`.
LabelledRing labelled(Ring ring, std::uint32_t label);
/// @brief What combine() keeps.
enum class BooleanOp {
    Union,        ///< What either covers.
    Difference,   ///< What the first covers and the second does not.
    Intersection, ///< What both cover.
};
/// @brief Combine two regions.
/// @param a,b Rings, solid on the right; either may be empty (the union of one region with nothing tidies
/// it: overlapping rings join, a ring that winds the wrong way is turned round).
/// @return Rings of the result, solid on the right, with no edge crossing another, collinear points of
/// one label merged and nothing thinner than a micrometre; in the order their first edges have in the
/// inputs. Cost: about (n + k) log n for n edges and k crossings, and a winding test per piece of edge.
std::vector<LabelledRing> combine(std::span<const LabelledRing> a, std::span<const LabelledRing> b,
                                  BooleanOp op);
/// @return Whether the rings wind round `p` (non-zero winding): `p` lies in the region.
bool covers(std::span<const LabelledRing> region, WorldPoint p);
/// @return The area of the rings: positive for outlines, negative for holes, summed.
double area(std::span<const LabelledRing> region);
/// @brief The parts of an open polyline that `keep` accepts.
/// @param keep Called with the middle of each piece between the polyline's points and its crossings with
/// the region's edges, and with whether the region covers that point.
/// @return The pieces kept, joined where they meet, in order along the line.
template <class Keep>
std::vector<Ring> trimPath(std::span<const WorldPoint> path, std::span<const LabelledRing> region,
                           const Keep& keep);
/// @return Where the segment from `a` to `b` crosses the edges of the region, as shares of its length
/// from `a`, sorted, without 0 and 1.
std::vector<double> crossingsAlong(WorldPoint a, WorldPoint b, std::span<const LabelledRing> region);

template <class Keep>
std::vector<Ring> trimPath(std::span<const WorldPoint> path, std::span<const LabelledRing> region,
                           const Keep& keep) {
    std::vector<Ring> pieces;
    bool open = false;
    for (size_t k = 0; k + 1 < path.size(); ++k) {
        const auto a = path[k], b = path[k + 1];
        auto cuts = crossingsAlong(a, b, region);
        cuts.insert(cuts.begin(), 0.);
        cuts.push_back(1.);
        for (size_t c = 0; c + 1 < cuts.size(); ++c) {
            const auto at = [&](double t) {
                return WorldPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            };
            const auto from = c == 0 ? a : at(cuts[c]), to = c + 2 == cuts.size() ? b : at(cuts[c + 1]);
            const auto middle = at((cuts[c] + cuts[c + 1]) / 2);
            if (!keep(middle, covers(region, middle))) {
                open = false;
                continue;
            }
            if (!open) {
                pieces.push_back({from});
                open = true;
            }
            pieces.back().push_back(to);
        }
    }
    return pieces;
}
} // namespace prkos::geometry
