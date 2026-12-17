/// @file
/// @brief Exact predicates on metric segments, rings and solid regions.
/// @details All inputs are binary64 metres with +X right and +Y down. The predicates use closed
/// comparisons: touching counts as meeting. They borrow their arguments for the call only.
///
/// @code
///   using namespace prkos::geometry;
///   prkos::Ring wall{{0, 0}, {1, 0}, {1, 3}, {0, 3}};
///   bool sound = simple(wall);                                    // true: no self-intersection
///   bool blocked = obstructed(wall, {u"door", {.5, 2, 1, 2}});    // true: the ring enters the box
///   auto ground = prkos::solidRegion({{-5, 4}, {5, 4}, {5, 9}, {-5, 9}});
///   bool buried = blocksWalk(ground, {u"deck", {{-2, 5}, {2, 5}}});  // true: the walk is inside
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <algorithm>
#include <array>
#include <optional>
namespace prkos::geometry {
/// @brief Signed doubled area of a metric triangle.
inline double turn(WorldPoint a, WorldPoint b, WorldPoint c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
/// @brief Test two closed segments, including collinear contacts.
inline bool intersects(WorldPoint a, WorldPoint b, WorldPoint c, WorldPoint d) {
    if (std::max(a.x, b.x) < std::min(c.x, d.x) || std::min(a.x, b.x) > std::max(c.x, d.x) ||
        std::max(a.y, b.y) < std::min(c.y, d.y) || std::min(a.y, b.y) > std::max(c.y, d.y)) {
        return false;
    }
    auto side = [](double value) { return (value > 0.) - (value < 0.); };
    return side(turn(a, b, c)) * side(turn(a, b, d)) <= 0 && side(turn(c, d, a)) * side(turn(c, d, b)) <= 0;
}
/// @brief Check an implicitly closed ring for duplicate edges and self-intersections.
inline bool simple(const Ring& ring) {
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if (a == b) {
            return false;
        }
        for (size_t j = i + 2; j < ring.size(); ++j) {
            if (i == 0 && j + 1 == ring.size()) {
                continue;
            }
            if (intersects(a, b, ring[j], ring[(j + 1) % ring.size()])) {
                return false;
            }
        }
    }
    return true;
}
/// @brief Check a solid ring against a closed authored clearance rectangle.
/// @return True if the ring touches or covers the rectangle, or the rectangle is not a valid box.
inline bool obstructed(const Ring& ring, const Reservation& space) {
    const auto [l, r, t, b] = space.bounds;
    if (!isResolvableCoordinate(l) || !isResolvableCoordinate(r) || !isResolvableCoordinate(t) ||
        !isResolvableCoordinate(b) || r <= l || b <= t) {
        return true;
    }
    const std::array<WorldPoint, 4> corners{{{l, t}, {r, t}, {r, b}, {l, b}}};
    if (insidePolygon(corners[0], ring)) {
        return true;
    }
    auto a = ring.back();
    for (auto p : ring) {
        if (p.x >= l && p.x <= r && p.y >= t && p.y <= b) {
            return true;
        }
        for (size_t i = 0; i < 4; ++i) {
            if (intersects(a, p, corners[i], corners[(i + 1) % 4])) {
                return true;
            }
        }
        a = p;
    }
    return false;
}
/// @brief Test an open polyline for any point inside a solid region or on its boundary.
bool blocksWalk(const SolidRegion& solid, const Path& walk);
/// @brief Drop a vertical line from a point and find where it first enters the solid.
/// @details Used to stand columns on the ground below a deck. A crossing exactly at `fromY` counts.
/// @code
///   auto ground = prkos::solidRegion({{-5, 4}, {5, 4}, {5, 9}, {-5, 9}});
///   auto top = groundBelow(ground, 0, 1);    // 4: the top of the solid, 3 m below the point
///   auto none = groundBelow(ground, 0, 6);   // nothing: the point is already inside
/// @endcode
/// @return The Y of that boundary crossing, or nothing if the point lies inside the solid or there
/// is no solid below it.
std::optional<double> groundBelow(const SolidRegion& solid, double x, double fromY);
} // namespace prkos::geometry
