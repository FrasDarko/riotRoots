#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace prkos::schrodinger {
using math::Vec2;

namespace {
/// The directions of a disc's rim that are tested.
const std::array<Vec2, 12>& rim() {
    static const auto directions = [] {
        std::array<Vec2, 12> points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const double angle = 2 * std::numbers::pi * double(i) / double(points.size());
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();
    return directions;
}
} // namespace

bool discTouches(collision::SolidQuery solid, Vec2 centre, double radius) {
    return solid(centre.x, centre.y) || std::ranges::any_of(rim(), [&](Vec2 direction) {
               return solid(centre.x + direction.x * radius, centre.y + direction.y * radius);
           });
}

Vec2 wayOut(collision::SolidQuery solid, Vec2 centre, double radius) {
    Vec2 out{};
    for (const Vec2 direction : rim()) {
        if (solid(centre.x + direction.x * radius, centre.y + direction.y * radius)) {
            out = out - direction;
        }
    }
    const double far = length(out);
    return far > 1e-6 ? out * (1 / far) : Vec2{};
}

std::optional<LevelHit> sweepDisc(collision::SolidQuery solid, Vec2 from, Vec2 way, double radius,
                                  double longestStep) {
    const int parts = std::max(1, int(std::ceil(length(way) / longestStep)));
    for (int i = 1; i <= parts; ++i) {
        const Vec2 next = from + way * (double(i) / parts);
        if (discTouches(solid, next, radius)) {
            const double share = double(i - 1) / parts;
            return LevelHit{share, from + way * share, wayOut(solid, next, radius)};
        }
    }
    return {};
}

std::optional<Meeting> discsMeet(const DiscWay& first, const DiscWay& second) {
    const Vec2 apart = first.from - second.from, way = first.way - second.way;
    const double reach = first.radius + second.radius;
    const double ways = dot(way, way), distance = dot(apart, apart), closing = dot(apart, way);
    if (ways <= 0) {
        return {};
    }
    if (distance <= 0) {
        return Meeting{0, way * (-1 / std::sqrt(ways))}; // one inside the other: apart the way it came
    }
    // (two that go side by side in touch do not close in by a rounding error)
    if (closing >= -1e-6 * std::sqrt(distance * ways)) {
        return {};
    }
    if (distance <= reach * reach) {
        return Meeting{0, apart * (1 / std::sqrt(distance))};
    }
    const double inside = closing * closing - ways * (distance - reach * reach);
    if (inside < 0) {
        return {};
    }
    const double share = (-closing - std::sqrt(inside)) / ways;
    if (share > 1) {
        return {};
    }
    const Vec2 between = apart + way * share;
    return Meeting{share, between * (1 / length(between))};
}

void slideDisc(collision::SolidQuery solid, Vec2& centre, Vec2& velocity, double radius, double seconds) {
    const Vec2 step = velocity * seconds;
    for (const Vec2 part : {step, Vec2{step.x, 0}, Vec2{0, step.y}}) {
        if (!discTouches(solid, centre + part, radius)) {
            centre = centre + part;
            velocity = {part.x == 0 ? 0 : velocity.x, part.y == 0 ? 0 : velocity.y};
            return;
        }
    }
}

} // namespace prkos::schrodinger
