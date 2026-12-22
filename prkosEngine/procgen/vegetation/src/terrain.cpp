#include "prkos/procgen/vegetation/field.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::vegetation {
namespace {
// A vertical line only meets edges in its metre column. A long horizontal plateau can have a low
// roof at one end, so the authored endpoints alone cannot determine planting clearance.
class Edges {
public:
    explicit Edges(std::span<const Segment> edges) {
        for (auto& e : edges) {
            int x0 = int(std::floor(std::min(e.a.x, e.b.x))), x1 = int(std::floor(std::max(e.a.x, e.b.x)));
            for (int x = x0; x <= x1; ++x) {
                columns[x].push_back(&e);
            }
        }
    }
    Knot sample(Vec2 p) const {
        Knot k{p};
        auto it = columns.find(int(std::floor(p.x)));
        if (it == columns.end()) {
            return k;
        }
        for (auto* edge : it->second) {
            Vec2 a = edge->a, b = edge->b;
            if (a.x == b.x) {
                continue;
            }
            double u = (p.x - a.x) / (b.x - a.x);
            if (u < 0 || u > 1) {
                continue;
            }
            double distance = std::lerp(a.y, b.y, u) - p.y;
            // The collision walk may be a few centimetres off the stone it belongs to.
            if (distance < -.055) {
                k.clearance = std::min(k.clearance, -distance);
            }
            if (distance > .055) {
                k.depth = std::min(k.depth, distance);
            }
        }
        return k;
    }

private:
    std::map<int, std::vector<const Segment*>> columns;
};
bool inside(Vec2 p, const Segment& box) {
    return p.x >= box.a.x && p.x <= box.b.x && p.y >= box.a.y && p.y <= box.b.y;
}
} // namespace
void fitTerrain(std::span<Surface> supports, std::span<const Segment> edges,
                std::span<const Segment> clearings) {
    Edges boundary(edges);
    for (auto& surface : supports) {
        if (surface.knots.size() < 2) {
            continue;
        }
        std::vector<Knot> knots;
        for (size_t i = 1; i < surface.knots.size(); ++i) {
            auto a = surface.knots[i - 1].position, b = surface.knots[i].position;
            auto delta = b - a;
            std::vector<double> cuts{0, 1};
            const double length = std::sqrt(math::dot(delta, delta));
            for (double s = .25; s < length; s += .25) {
                cuts.push_back(s / length);
            }
            // Split exactly at each clearing, even when it is narrower than one strip interval.
            for (auto& box : clearings) {
                if (b.x < box.a.x || a.x > box.b.x) {
                    continue;
                }
                for (int axis = 0; axis < 2; ++axis) {
                    if (!delta[axis]) {
                        continue;
                    }
                    for (double wall : {box.a[axis], box.b[axis]}) {
                        double u = (wall - a[axis]) / delta[axis];
                        if (u > 0 && u < 1) {
                            cuts.push_back(u);
                        }
                    }
                }
            }
            std::sort(cuts.begin(), cuts.end());
            for (size_t j = 1; j < cuts.size(); ++j) {
                if (cuts[j] - cuts[j - 1] < 1e-9) {
                    continue;
                }
                auto p = a + delta * cuts[j - 1];
                auto k = boundary.sample(p);
                auto mid = a + delta * ((cuts[j] + cuts[j - 1]) * .5);
                k.plantNext = std::ranges::none_of(clearings, [&](auto& box) { return inside(mid, box); });
                knots.push_back(k);
            }
        }
        knots.push_back(boundary.sample(surface.knots.back().position));
        surface.knots = std::move(knots);
    }
}
} // namespace prkos::vegetation
