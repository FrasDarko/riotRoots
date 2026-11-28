#pragma once
/// @file
/// @brief Vertical parity decomposition of simple metric polygons in the +Y-down world plane.
#include "riot/organic.hpp"
#include <algorithm>
#include <array>
namespace riot::geometry {
using organic::Ring;
/// A nonvertical edge in world metres.
using Edge = std::pair<WorldPoint, WorldPoint>;
/// @brief Evaluate a nonvertical edge at the given world X.
inline double interpolate(Edge edge, double x) {
    auto [a, b] = edge;
    return a.y + (x - a.x) * (b.y - a.y) / (b.x - a.x);
}
/// @brief Decompose the occupied parity intervals of disjoint, simple boundary rings.
/// @param boundaries Non-owning pointers to one exterior and its strictly interior disjoint holes.
/// @param emit Synchronously consumes each temporary trapezoid in positive world winding.
template <class Visitor> void ringSlabs(std::span<const Ring* const> boundaries, Visitor emit) {
    // Vertical order can change only at a vertex station for nonintersecting contours.
    std::vector<double> xs;
    for (auto ring : boundaries) {
        for (auto p : *ring) {
            xs.push_back(p.x);
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    for (size_t j = 1; j < xs.size(); ++j) {
        double l = xs[j - 1], r = xs[j], mid = (l + r) / 2;
        std::vector<Edge> crossings;
        for (auto ring : boundaries) {
            if (ring->empty()) {
                continue;
            }
            auto a = ring->back();
            for (auto b : *ring) {
                if (std::min(a.x, b.x) < mid && mid < std::max(a.x, b.x)) {
                    crossings.emplace_back(a, b);
                }
                a = b;
            }
        }
        std::sort(crossings.begin(), crossings.end(),
                  [&](auto a, auto b) { return interpolate(a, mid) < interpolate(b, mid); });
        for (size_t k = 1; k < crossings.size(); k += 2) {
            auto upper = crossings[k - 1], lower = crossings[k];
            emit(Ring{{l, interpolate(upper, l)},
                      {r, interpolate(upper, r)},
                      {r, interpolate(lower, r)},
                      {l, interpolate(lower, l)}});
        }
    }
}
/// @brief Decompose a simple polygon with one optional aperture. Both input rings remain caller-owned.
template <class Visitor> void slabs(const Ring& outline, const Ring& hole, Visitor emit) {
    const std::array<const Ring*, 2> boundaries{&outline, &hole};
    ringSlabs(boundaries, emit);
}
} // namespace riot::geometry
