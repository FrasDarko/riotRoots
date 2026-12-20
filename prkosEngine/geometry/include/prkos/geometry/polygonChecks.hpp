/// @file
/// @brief Exact predicates on metric segments and rings.
/// @details All inputs are binary64 metres with +X right and +Y down. The predicates use closed
/// comparisons: touching counts as meeting. They borrow their arguments for the call only.
///
/// @code
///   using namespace prkos::geometry;
///   prkos::Ring wall{{0, 0}, {1, 0}, {1, 3}, {0, 3}};
///   bool sound = simple(wall);                                    // true: no self-intersection
///   bool crossing = intersects({0, 1}, {2, 1}, {1, 0}, {1, 3});   // true: the segments cross
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <algorithm>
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
} // namespace prkos::geometry
