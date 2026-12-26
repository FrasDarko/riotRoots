#include "prkos/motion/layers/spin.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {
namespace {
constexpr double turn = 360;
/// Steered the other way: with less than this left she finishes the turn.
constexpr double nearlyDoneDeg = 120;
/// Landed: with less than this done she goes back.
constexpr double hardlyBegunDeg = 60;
/// On the ground: the speed for each degree left, and the least of it.
constexpr double groundPerSecond = 14, groundSlowest = 200;
/// The tuck of a jump without a turn opens this long before the contact.
constexpr double openBeforeSeconds = .12;

/// The whole turn next to an angle, going one way.
double nextUpright(double angle, int way) {
    constexpr double hardly = 1e-6;
    return way > 0 ? std::ceil(angle / turn - hardly) * turn : std::floor(angle / turn + hardly) * turn;
}
} // namespace

double Spin::leftDeg() const {
    return std::abs(target_ - angle_);
}

void Spin::ask(const SpinRules& rules, const SpinInput& in) {
    if (in.takeOff == TakeOff::None) {
        return;
    }
    tucked_ = in.takeOff == TakeOff::Double;
    hopSeconds_ = 0;
    if (in.takeOff == TakeOff::Jump) {
        return;
    }
    if (tucked_ && in.flightSeconds < rules.tuckBelowSeconds) {
        hopSeconds_ = in.flightSeconds - openBeforeSeconds;
        return;
    }
    turnOnce(in);
}

void Spin::turnOnce(const SpinInput& in) {
    const int way = in.way != 0 ? in.way : in.facesLeft ? -1 : 1;
    // One more turn that way: on top of what she still turns the same way, or from the upright before it.
    const bool goesOn = (target_ - angle_) * way > 0;
    target_ = (goesOn ? target_ : nextUpright(angle_, way)) + way * turn;
    way_ = way;
}

void Spin::steer(int way) {
    if (way == 0 || way == way_ || leftDeg() < 1e-6) {
        return;
    }
    const double finish = nextUpright(angle_, way_);
    target_ = std::abs(finish - angle_) < nearlyDoneDeg ? finish : nextUpright(angle_, way);
    way_ = way;
}

void Spin::land(const SpinRules& rules) {
    if (leftDeg() < 1e-6) {
        return;
    }
    const int way = target_ > angle_ ? 1 : -1;
    const double back = nextUpright(angle_, -way);
    target_ = std::abs(back - angle_) < hardlyBegunDeg ? back : nextUpright(angle_, way);
    rollsOut_ = leftDeg() > rules.rollAboveDeg;
}

void Spin::step(const SpinRules& rules, const SpinInput& in, double seconds) {
    before_ = angle_;
    ask(rules, in);
    hopSeconds_ = std::max(0., hopSeconds_ - seconds);
    const bool touches = in.flightSeconds <= 0;
    if (touches && !touched_ && !(in.roll && rolled_)) { // (a roll begun in the air goes on over the ground)
        land(rules);
    }
    touched_ = touches;
    double wanted = 0;
    if (in.roll) {
        if ((!rolled_ || in.roll->share < *rolled_) && leftDeg() < rules.rollAboveDeg) {
            turnOnce(in); // (a roll out of an upright landing is a turn of its own)
        }
        rolled_ = in.roll->share;
        wanted = (target_ - angle_) / std::max(in.roll->secondsLeft, seconds);
    } else {
        rolled_.reset();
        if (touches) {
            const double left = target_ - angle_;
            wanted = std::copysign(std::max(groundSlowest, std::abs(left) * groundPerSecond), left);
        } else {
            steer(in.way);
            wanted = (target_ - angle_) / std::max(rules.inFlight * in.flightSeconds, seconds);
        }
    }
    rollsOut_ = rollsOut_ && touches && leftDeg() > rules.shapeUntilDeg;
    wanted = std::clamp(wanted, -rules.fastestDegPerSecond, rules.fastestDegPerSecond);
    speed_ += (wanted - speed_) * (1 - std::exp(-rules.followPerSecond * seconds));
    const double left = target_ - angle_, way = speed_ * seconds;
    if (std::abs(left) <= std::abs(way) && left * way >= 0) { // (there: she does not turn past the upright)
        angle_ = target_;
        speed_ = in.roll ? speed_ : 0; // (one roll goes over into the next)
    } else {
        angle_ += way;
    }
}
} // namespace prkos::layers
