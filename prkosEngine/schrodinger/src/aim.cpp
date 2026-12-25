#include "prkos/schrodinger/aim.hpp"

#include <cmath>

namespace prkos::schrodinger {
using math::Vec2;

std::optional<Aim> aimAt(Vec2 from, double speed, double gravity, Vec2 target, Vec2 targetVelocity) {
    // The way it would go without falling, for the time it takes: found by trying the time it took last.
    // Each round corrects the one before by the target's and the fall's share of the speed.
    double seconds = length(target - from) / speed;
    for (int round = 0; round < 40; ++round) {
        const Vec2 place = target + targetVelocity * seconds;
        const Vec2 way = place - from - Vec2{0, gravity * seconds * seconds / 2};
        const double far = length(way), takes = far / speed;
        if (!(far > 0) || !std::isfinite(far)) {
            return {};
        }
        if (std::abs(takes - seconds) <= 1e-9 * takes) {
            return Aim{way * (1 / far), place, takes};
        }
        seconds = takes;
    }
    return {};
}

} // namespace prkos::schrodinger
