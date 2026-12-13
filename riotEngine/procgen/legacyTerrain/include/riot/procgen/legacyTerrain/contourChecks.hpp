#pragma once
/// @file
/// @brief Exact edge predicates shared by the geological generators in metric space.
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/geometry/shapes.hpp"
#include <algorithm>
#include <array>
#include <cmath>
namespace riot::legacyTerrain::detail {
/// @brief Signed doubled area of a metric triangle.
inline double turn(WorldPoint a, WorldPoint b, WorldPoint c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
/// @brief Check an authored open walking line for resolvable points in monotone X order.
inline bool validProfile(const organic::Ring& points, bool sampled = false) {
    if (points.size() < 2) {
        return false;
    }
    const bool ascending = points.front().x < points.back().x;
    for (size_t i = 0; i < points.size(); ++i) {
        auto p = points[i];
        if (!isResolvableCoordinate(p.x) || !isResolvableCoordinate(p.y) ||
            (i && (sampled ? (ascending ? p.x <= points[i - 1].x : p.x >= points[i - 1].x)
                           : (ascending ? p.x - points[i - 1].x : points[i - 1].x - p.x) <
                                 minimumPointSpacingM))) {
            return false;
        }
    }
    return true;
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
inline bool simple(const organic::Ring& ring) {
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
inline bool obstructed(const organic::Ring& ring, const organic::Reservation& space) {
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
/// @brief Check each exposed segment at both endpoints and all crossed ground corners.
inline bool clearsGround(const organic::Ring& line, const organic::Ring& ground) {
    // A piecewise linear edge can enter the ground between two samples only at
    // a receiver corner or an endpoint. Check both so a crest cannot pierce a flank.

    for (size_t j = 1; j < line.size(); ++j) {
        const auto a = line[j - 1], b = line[j];
        for (auto p : {a, b}) {
            if (p.x >= ground.front().x && p.x <= ground.back().x &&
                p.y > profileHeight(ground, p.x) + 1e-8) {
                return false;
            }
        }
        for (auto p : ground) {
            if (p.x > std::min(a.x, b.x) && p.x < std::max(a.x, b.x) &&
                std::lerp(a.y, b.y, (p.x - a.x) / (b.x - a.x)) > p.y + 1e-8) {
                return false;
            }
        }
    }
    return true;
}
} // namespace riot::legacyTerrain::detail
