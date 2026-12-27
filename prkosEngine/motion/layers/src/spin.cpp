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

// Integral of a trapezoidal speed profile. The first and last quarters ramp up and down.
double rollLeft(const SpinRules& rules, double seconds) {
    constexpr double ramp = .25;
    const double u = std::clamp(seconds / std::max(rules.rollSeconds, .05), 0., 1.);
    const auto edge = [](double x) { return x * x / (2 * ramp * (1 - ramp)); };
    if (u < ramp) {
        return edge(u);
    }
    return u > 1 - ramp ? 1 - edge(1 - u) : (u - ramp / 2) / (1 - ramp);
}

/// The whole turn next to an angle, going one way.
double nextUpright(double angle, int way) {
    constexpr double hardly = 1e-6;
    return way > 0 ? std::ceil(angle / turn - hardly) * turn : std::floor(angle / turn + hardly) * turn;
}
} // namespace

double Spin::leftDeg() const {
    return std::abs(target_ - angle_);
}

void Spin::finishTurn(const SpinRules& rules) {
    target_ = std::round(angle_ / turn) * turn;
    quickSeconds_ = leftDeg() > 1e-6 || speed_ != 0 ? rules.leftSeconds : 0;
    tucked_ = true; // (what goes round fast is small)
}

void Spin::ask(const SpinRules& rules, const SpinInput& in) {
    if (in.takeOff == TakeOff::None) {
        return;
    }
    hopSeconds_ = quickSeconds_ = 0;
    if (in.takeOff == TakeOff::Wall || in.takeOff == TakeOff::Jump) {
        finishTurn(rules);
        return;
    }
    tucked_ = in.takeOff == TakeOff::Double;
    if (in.flightSeconds <= rules.tuckBelowSeconds) {
        hopSeconds_ = tucked_ ? in.flightSeconds - openBeforeSeconds : 0;
        return;
    }
    tucked_ = tucked_ || in.flightSeconds < rules.tucksBelowSeconds;
    turnOnce(in, takes(rules));
}

/// The next step of a turn that is at its end in `quickSeconds_`: evenly out of the speed it has, to a stop.
void Spin::endQuickly(double seconds) {
    const double time = quickSeconds_, u = seconds / time, left = target_ - angle_;
    quickSeconds_ -= seconds;
    if (quickSeconds_ < 1e-9) {
        angle_ = target_;
        speed_ = quickSeconds_ = seconds_ = 0;
        return;
    }
    angle_ += speed_ * time * u * (1 - u) * (1 - u) + left * u * u * (3 - 2 * u);
    speed_ = speed_ * (1 - u) * (1 - 3 * u) + 6 * left / time * u * (1 - u);
}

void Spin::turnOnce(const SpinInput& in, double seconds) {
    const int way = in.way != 0 ? in.way : in.facesLeft ? -1 : 1;
    // One more turn that way: on top of what she still turns the same way, or from the upright before it.
    const bool goesOn = (target_ - angle_) * way > 0;
    target_ = (goesOn ? target_ : nextUpright(angle_, way)) + way * turn;
    seconds_ = (goesOn ? std::max(0., seconds_) : 0) + seconds;
    way_ = way;
}

void Spin::steer(const SpinRules& rules, int way) {
    if (way == 0 || way == way_ || leftDeg() < 1e-6) {
        return;
    }
    const double finish = nextUpright(angle_, way_);
    const bool nearly = std::abs(finish - angle_) < nearlyDoneDeg;
    target_ = nearly ? finish : nextUpright(angle_, way);
    if (!nearly) { // (what she has done of it back again, once she has stopped)
        seconds_ = leftDeg() / turn * takes(rules) + std::abs(speed_) / rules.changePerSecond;
    }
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

/// The speed of the next step of a turn that sets out and ends at rest and has `seconds_` for what is left,
/// or the share of the flight, if that is less: up evenly, on as fast as it takes, and down evenly.
double Spin::inTheAir(const SpinRules& rules, double flightSeconds, double seconds) const {
    const double way = target_ < angle_ ? -1 : 1, left = leftDeg(), change = rules.changePerSecond;
    const double is = speed_ * way,
                 time = std::max(std::min(seconds_, rules.inFlight * flightSeconds), seconds);
    const double speedsUp = is + change * time;
    const double root = speedsUp * speedsUp - 4 * (is * is / 2 + change * left);
    double wanted = root < 0 ? fastest(rules) : (speedsUp - std::sqrt(root)) / 2;
    if (root >= 0 && wanted < is) { // (she is faster than she has to be)
        const double after = time - is / change;
        wanted = after > 0 ? std::max(0., left - is * is / (2 * change)) / after : is;
    }
    const double by = change * seconds;
    const double next = is + std::clamp(std::min(wanted, fastest(rules)) - is, -by, by);
    // (no faster than she can still stop in, step by step, at the upright)
    const double stops = by * (std::sqrt(.25 + 2 * left / (by * seconds)) - .5);
    return way * std::min(next, std::max(stops, by));
}

double Spin::aheadDeg(const SpinRules& rules, double seconds, double stepSeconds) const {
    Spin ahead = *this;
    SpinInput in = last_;
    in.takeOff = TakeOff::None;
    if (in.roll) {
        in.roll->share = 1; // (no other turn begins in it)
    }
    for (; seconds > stepSeconds; seconds -= stepSeconds) {
        in.flightSeconds = std::max(0., in.flightSeconds - stepSeconds);
        if (in.roll) {
            in.roll->secondsLeft = std::max(0., in.roll->secondsLeft - stepSeconds);
        }
        ahead.step(rules, in, stepSeconds);
    }
    return ahead.angle_ + ahead.speed_ * std::max(0., seconds);
}

void Spin::step(const SpinRules& rules, const SpinInput& in, double seconds) {
    before_ = angle_;
    last_ = in;
    ask(rules, in);
    const bool touches = in.flightSeconds <= 0;
    hopSeconds_ = touches ? 0 : std::max(0., hopSeconds_ - seconds);
    if (touches && !touched_ && quickSeconds_ <= 0 &&
        !(in.roll && rolled_)) { // (a roll begun in the air goes on over the ground)
        land(rules);
    }
    touched_ = touches;
    if (quickSeconds_ > 0) {
        rolled_ = in.roll ? std::optional(in.roll->share) : std::nullopt; // (jumped out of a roll)
        endQuickly(seconds);
        return;
    }
    const auto follow = [&](double wanted) {
        const double most = fastest(rules);
        wanted = std::clamp(wanted, -most, most);
        speed_ += (wanted - speed_) * (1 - std::exp(-rules.followPerSecond * seconds));
    };
    if (in.roll) {
        if ((!rolled_ || in.roll->share < *rolled_) && leftDeg() < rules.rollAboveDeg) {
            turnOnce(in, in.roll->secondsLeft); // (a roll out of an upright landing is a turn of its own)
        }
        rolled_ = in.roll->share;
        if (in.roll->outOfFall) {
            // A single roll eases in on the shoulder and brakes onto the feet. Follow the remaining
            // fraction of the curve, so a short last step and a turn begun in the air finish upright.
            const double time = in.roll->secondsLeft;
            const double part =
                time <= seconds ? 1 : 1 - rollLeft(rules, time - seconds) / rollLeft(rules, time);
            speed_ =
                std::clamp((target_ - angle_) * part / seconds, -rules.fastestRoll(), rules.fastestRoll());
        } else {
            follow((target_ - angle_) / std::max(in.roll->secondsLeft, seconds));
        }
    } else {
        rolled_.reset();
        if (touches) {
            const double left = target_ - angle_;
            follow(std::copysign(std::max(groundSlowest, std::abs(left) * groundPerSecond), left));
        } else {
            steer(rules, in.way);
            speed_ = inTheAir(rules, in.flightSeconds, seconds);
        }
    }
    seconds_ = std::max(0., seconds_ - seconds);
    rollsOut_ = rollsOut_ && touches && leftDeg() > rules.shapeUntilDeg;
    const double left = target_ - angle_, way = speed_ * seconds;
    if (std::abs(left) <= std::abs(way) && left * way >= 0) { // (there: she does not turn past the upright)
        angle_ = target_;
        speed_ = in.roll && !in.roll->outOfFall ? speed_ : 0; // (one roll goes over into the next)
    } else {
        angle_ += way;
    }
}
} // namespace prkos::layers
