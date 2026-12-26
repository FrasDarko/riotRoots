#include "prkos/motion/layers/facing.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {
namespace {
constexpr double followPerSecond = 90, slowsPerSecond = 28;
constexpr double thereDeg = .2;
} // namespace

void Facing::step(const FacingRules& rules, double targetDeg, double seconds) {
    before_ = yaw_;
    const double left = targetDeg - yaw_;
    const double wanted =
        std::clamp(left * slowsPerSecond, -rules.fastestDegPerSecond, rules.fastestDegPerSecond);
    speed_ += (wanted - speed_) * (1 - std::exp(-followPerSecond * seconds));
    if (std::abs(left) <= std::max(thereDeg, std::abs(speed_ * seconds)) && left * speed_ >= 0) {
        yaw_ = targetDeg;
        speed_ = 0;
    } else {
        yaw_ += speed_ * seconds;
    }
}
} // namespace prkos::layers
