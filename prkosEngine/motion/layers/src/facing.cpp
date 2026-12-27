#include "prkos/motion/layers/facing.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {
namespace {
constexpr double followPerSecond = 90, slowsPerSecond = 28;
constexpr double thereDeg = .2;
} // namespace

double asideOf(const FacingRules& rules, State state) {
    switch (state) {
    case State::Cartwheel:
        return rules.cartwheel;
    case State::Tuck:
    case State::Roll:
        return rules.tuck;
    case State::Leap:
    case State::Wall:
        return rules.wall;
    default:
        return inAir(state) ? rules.air : rules.ground;
    }
}

void Facing::follow(double fastestDegPerSecond, double yawDeg, double toDeg, double seconds) {
    before_ = yaw_;
    target_ = toDeg;
    const double by = fastestDegPerSecond * seconds, way = std::clamp(yawDeg - yaw_, -by, by);
    yaw_ += way;
    speed_ = way / seconds;
}

void Facing::step(double fastestDegPerSecond, double targetDeg, double seconds) {
    before_ = yaw_;
    target_ = targetDeg;
    const double left = targetDeg - yaw_;
    const double wanted = std::clamp(left * slowsPerSecond, -fastestDegPerSecond, fastestDegPerSecond);
    speed_ += (wanted - speed_) * (1 - std::exp(-followPerSecond * seconds));
    if (std::abs(left) <= std::max(thereDeg, std::abs(speed_ * seconds)) && left * speed_ >= 0) {
        yaw_ = targetDeg;
        speed_ = 0;
    } else {
        yaw_ += speed_ * seconds;
    }
}
} // namespace prkos::layers
