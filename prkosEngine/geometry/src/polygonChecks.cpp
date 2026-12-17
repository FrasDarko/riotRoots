#include "prkos/geometry/polygonChecks.hpp"

namespace prkos::geometry {
bool blocksWalk(const SolidRegion& solid, const Path& walk) {
    auto boxesApart = [](Bounds a, Bounds b) {
        return a.right < b.left || b.right < a.left || a.bottom < b.top || b.bottom < a.top;
    };
    const auto b = solid.bounds;
    for (size_t i = 1; i < walk.points.size(); ++i) {
        auto p = walk.points[i - 1], q = walk.points[i];
        if (boxesApart(b, {std::min(p.x, q.x), std::max(p.x, q.x), std::min(p.y, q.y), std::max(p.y, q.y)})) {
            continue;
        }
        if (solid.contains(p) || solid.contains(q)) {
            return true;
        }
        auto crosses = [&](const Ring& ring) {
            auto last = ring.back();
            for (auto v : ring) {
                if (intersects(p, q, last, v)) {
                    return true;
                }
                last = v;
            }
            return false;
        };
        if (crosses(solid.exterior) || std::ranges::any_of(solid.holes, crosses)) {
            return true;
        }
    }
    return false;
}
std::optional<double> groundBelow(const SolidRegion& solid, double x, double fromY) {
    if (x < solid.bounds.left || x > solid.bounds.right || fromY > solid.bounds.bottom) {
        return std::nullopt;
    }
    // Every ring edge that straddles the vertical line, half-open at its right end so that a
    // vertex exactly on the line is counted once. Above all crossings the line is outside.
    std::vector<double> crossings;
    auto collect = [&](const Ring& ring) {
        auto a = ring.back();
        for (auto b : ring) {
            if ((a.x <= x) != (b.x <= x)) {
                crossings.push_back(a.y + (x - a.x) * (b.y - a.y) / (b.x - a.x));
            }
            a = b;
        }
    };
    collect(solid.exterior);
    std::ranges::for_each(solid.holes, collect);
    std::ranges::sort(crossings);
    const auto below = std::ranges::lower_bound(crossings, fromY);
    if ((below - crossings.begin()) % 2 != 0 || below == crossings.end()) {
        return std::nullopt; // inside, or nothing underneath
    }
    return *below;
}
} // namespace prkos::geometry
