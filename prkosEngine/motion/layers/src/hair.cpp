#include "prkos/motion/layers/hair.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
double Hair::follow(const HairRules& rules, math::Vec3 head, math::Vec3 forward, double seconds) {
    if (seconds <= 0) {
        return bend_.x;
    }
    const math::Vec3 speed = last_ ? (head - *last_) * (1 / seconds) : math::Vec3{};
    if (!last_) {
        behind_ = speed;
    }
    last_ = head;
    const double comes = 1 - std::exp(-seconds / std::max(rules.lagSeconds, 1e-3));
    behind_ = math::lerp(behind_, speed, comes);
    const double wanted =
        std::clamp(rules.degPerSpeed * math::dot(speed - behind_, forward), -rules.mostDeg, rules.mostDeg);
    constexpr double longest = .1; // (after a pause: the spring takes no longer a step)
    bend_ = math::springStep(bend_, wanted, 2 * std::numbers::pi * rules.hertz, rules.damping,
                             std::min(seconds, longest));
    return bend_.x;
}
} // namespace prkos::layers
