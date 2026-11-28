#pragma once
/// @file
/// @brief Vertical parity decomposition of simple metric polygons in the +Y-down world plane.
#include "riot/organic.hpp"
#include <algorithm>
namespace riot::geometry {
using organic::Ring;
/// A nonvertical edge in world metres.
using Edge = std::pair<WorldPoint, WorldPoint>;
/// @brief Evaluate a nonvertical edge at the given world X.
inline double interpolate(Edge edge, double x) {
    auto [a, b] = edge;
    return a.y + (x - a.x) * (b.y - a.y) / (b.x - a.x);
}
/// @brief Visit occupied trapezoids between successive vertex X stations.
/// @param outline Simple closed outer ring, stored without a repeated endpoint.
/// @param hole Optional nonintersecting inner ring.
/// @param emit Consumes each temporary four-corner ring synchronously; tips may have coincident corners.
// Between two consecutive vertex Xs the vertical order cannot change. Pair crossings by parity
// to tessellate an outline minus its window, including asymmetrical or nearly vertical jambs.
template <class Visitor> void slabs(const Ring& outline, const Ring& hole, Visitor emit) {
    std::vector<double> xs;
    for (auto ring : {&outline, &hole}) {
        for (auto p : *ring) {
            xs.push_back(p.x);
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    for (size_t j = 1; j < xs.size(); ++j) {
        double l = xs[j - 1], r = xs[j], mid = (l + r) / 2;
        std::vector<Edge> crossings;
        for (auto ring : {&outline, &hole}) {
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
} // namespace riot::geometry
