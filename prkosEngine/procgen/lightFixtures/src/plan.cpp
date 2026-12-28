#include "prkos/procgen/lightFixtures/plan.hpp"
#include "planar.hpp"

#include <algorithm>

namespace prkos::lightFixtures {
bool Shape::valid() const {
    return std::ranges::all_of(
        std::array{size, shape, variation, length, spread, bend, forkAt, thick, wrap, gravity},
        [](double value) { return value >= 0 && value <= 100; });
}

LampPlan planLamp(const PlanInput& input) {
    LampPlan plan;
    plan.glass = detail::hangBalloons(input, plan.problems);
    detail::growBranches(input, plan);
    return plan;
}

namespace detail {
bool Obstacle::meets(WorldPoint a, WorldPoint b, double radiusA, double radiusB) const {
    double enter = 0, leave = 1;
    for (const auto& line : lines) {
        const double u = dot(a, line.normal) - line.at - radiusA, v = dot(b, line.normal) - line.at - radiusB;
        if (u > 0 && v > 0) {
            return false;
        }
        if (u > 0) {
            enter = std::max(enter, u / (u - v));
        } else if (v > 0) {
            leave = std::min(leave, u / (u - v));
        }
        if (enter > leave) {
            return false;
        }
    }
    return true;
}

Obstacle obstacleOf(std::span<const WorldPoint> convex) {
    double area = 0;
    for (std::size_t k = 0; k < convex.size(); ++k) {
        area += cross(convex[k], convex[(k + 1) % convex.size()]);
    }
    Obstacle obstacle;
    for (std::size_t k = 0; k < convex.size(); ++k) {
        const WorldPoint a = convex[k], side = convex[(k + 1) % convex.size()] - a;
        if (const double size = length(side); size > 1e-9) {
            const WorldPoint normal = WorldPoint{side.y, -side.x} * ((area > 0 ? 1 : -1) / size);
            obstacle.lines.push_back({normal, dot(a, normal)});
        }
    }
    return obstacle;
}

Obstacle obstacleOf(const Glass& glass) {
    constexpr std::size_t count = 24;
    Obstacle obstacle;
    for (std::size_t k = 0; k < count; ++k) {
        const WorldPoint normal = direction(k, count);
        double most = -1e300;
        for (const auto p : glass.rim) {
            most = std::max(most, dot(p, normal));
        }
        obstacle.lines.push_back({normal, most});
    }
    return obstacle;
}

WorldPoint spanAxis(std::size_t k) {
    return direction(k, 2 * spanAxes);
}
Spans spansOf(std::span<const WorldPoint> outline) {
    Spans spans;
    for (std::size_t k = 0; k < spanAxes; ++k) {
        const WorldPoint axis = spanAxis(k);
        Span& span = spans[k] = {1e300, -1e300};
        for (const auto p : outline) {
            const double at = dot(p, axis);
            span = {std::min(span.from, at), std::max(span.to, at)};
        }
    }
    return spans;
}
} // namespace detail
} // namespace prkos::lightFixtures
