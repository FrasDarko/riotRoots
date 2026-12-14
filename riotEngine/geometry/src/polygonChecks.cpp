#include "riot/geometry/polygonChecks.hpp"

namespace riot::geometry {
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
} // namespace riot::geometry
