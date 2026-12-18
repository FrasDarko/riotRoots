#include "prkos/motion/ballistics/sweptHit.hpp"

#include "prkos/math/easing.hpp"

#include <cmath>

namespace prkos::ballistics {

std::optional<math::Vec2> sweptSegmentHit(const Segment& before, const Segment& now, math::Vec2 centreBefore,
                                          math::Vec2 centreNow, double radius) {
    for (int i = 0; i <= 6; ++i) {
        const double u = i / 6.0;
        // The segment and the centre at this instant.
        const double ax = before.a.x + (now.a.x - before.a.x) * u;
        const double ay = before.a.y + (now.a.y - before.a.y) * u;
        const double dx = before.b.x + (now.b.x - before.b.x) * u - ax;
        const double dy = before.b.y + (now.b.y - before.b.y) * u - ay;
        const double bx = centreBefore.x + (centreNow.x - centreBefore.x) * u;
        const double by = centreBefore.y + (centreNow.y - centreBefore.y) * u;
        // The segment's point nearest the centre.
        const double length2 = dx * dx + dy * dy;
        const double k = length2 > 1e-9 ? math::clamp(((bx - ax) * dx + (by - ay) * dy) / length2, 0, 1) : 0;
        if (std::hypot(ax + dx * k - bx, ay + dy * k - by) <= radius) {
            return math::Vec2{bx, by};
        }
    }
    return std::nullopt;
}

} // namespace prkos::ballistics
