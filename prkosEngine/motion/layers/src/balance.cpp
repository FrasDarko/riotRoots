#include "prkos/motion/layers/balance.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
constexpr double whole = 2 * std::numbers::pi;
constexpr double takesSeconds = .12; ///< From none of it to all of it.
/// The throw: up in the first part of it, down again in the rest.
constexpr double upSeconds = .11, throwSeconds = .42;
/// What throws her off balance swings about so often and dies away by so much of a full stop.
constexpr double swingsPerSecond = 1.9, damping = .3;
/// How hard it does: a change of her speed by the whole run, and the end of a turn.
constexpr double byChange = .55, byTurn = 1;
/// The legs come down for the landing: so much of their part is left then.
constexpr double reaching = .45;

// The most of each, degrees.
constexpr double freeRound = 34, batArmRound = 56, elbowRound = 22, batRound = 18,
                 spreadRound = 16;                                 // (the arms' round)
constexpr double armThrow = 48;                                    // (at the take-off)
constexpr double armOpens = 26, elbowOpens = 12, spreadOpens = 14; // (coming down)
constexpr double armUpset = 34, spreadUpset = 12;                  // (off balance)
constexpr double elbowLeast = 14; ///< An elbow bends the way it bends in the shape, and never less.
constexpr double lowLean = 4, upLean = 6, headLean = 3, tiltLean = 7; // (the trunk against them)
constexpr double thighTreads = 15, kneeTreads = 22, footTreads = 14;  // (the legs)

double approach(double value, double target, double by) {
    return value < target ? std::min(target, value + by) : std::max(target, value - by);
}
bool turnsOver(State state) {
    return state == State::Cartwheel || state == State::Tuck;
}
/// @return Whether she is in the air in a shape of her own.
bool flies(State state) {
    return inAir(state) && state != State::Over && state != State::Ledge;
}
} // namespace

void Balance::step(const BalanceRules& rules, const Moment& now) {
    if (!flies(state_) && flies(now.state)) {
        if (share_ <= 0) {
            rounds_ = now.otherFirst ? .5 : 0;
            tilt_ = tiltSpeed_ = 0;
        }
        thrown_ = now.state == State::PushOff || now.state == State::Leap
                      ? 1e9
                      : 0; // (off a wall its shape does it)
    }
    const double swings = whole * swingsPerSecond;
    if (flies(now.state) && flies(state_)) {
        // (she leans the way she went on, the arms swing out against it)
        tiltSpeed_ += (along_ - now.alongPerRun) * (now.toLeft ? -1 : 1) * byChange * swings;
        if (turnsOver(state_) && !turnsOver(now.state)) {
            tiltSpeed_ -= byTurn * swings; // (they go on the way she turned)
            rounds_ = .5;                  // (and so does their round)
        }
    }
    if (flies(now.state)) {
        // (off a wall while she still balances: from there on the arms go round as the push throws them)
        const bool pushes = now.state == State::PushOff && state_ != State::PushOff;
        if (share_ > 0 && (pushes || now.otherFirst != otherFirst_)) {
            rounds_ = now.otherFirst ? .5 : 0;
        }
        otherFirst_ = now.otherFirst;
    }
    state_ = now.state;
    along_ = now.alongPerRun;
    const double by = now.seconds / takesSeconds;
    const double share = !flies(now.state)          ? 0
                         : turnsOver(now.state)     ? rules.turning
                         : now.strikes              ? rules.striking
                         : now.state == State::Leap ? rules.leaping
                         : now.betweenWalls         ? rules.betweenWalls
                                                    : 1;
    share_ = approach(share_, share, by * std::max({1., share, share_}));
    legs_ = approach(legs_,
                     now.betweenWalls            ? rules.treadsMore
                     : now.state == State::Reach ? reaching
                                                 : 1,
                     by);
    falls_ = std::clamp(-now.risePerJump, 0., 1.);
    rounds_ += now.seconds / rules.roundSeconds * (now.betweenWalls ? rules.roundsQuicker : 1);
    thrown_ += now.seconds;
    // (a spring let go, exactly: how it swings does not go by the frames)
    const double rate = damping * swings, sways = swings * std::sqrt(1 - damping * damping);
    const double left = std::exp(-rate * now.seconds), c = std::cos(sways * now.seconds),
                 s = std::sin(sways * now.seconds) / sways;
    const double way = tilt_, speed = tiltSpeed_;
    tilt_ = left * (way * (c + rate * s) + speed * s);
    tiltSpeed_ = left * (speed * (c - rate * s) - way * swings * swings * s);
}

void Balance::apply(const BalanceRules& rules, double weight, Shape& shape) const {
    const double share = share_ * weight;
    if (share <= 0) {
        return;
    }
    // A sine and one that is a part of a round behind it: what hangs on an arm comes after it.
    const auto round = [&](double behind) { return std::sin((rounds_ - behind) * whole); };
    const double more = share * (1 + rules.falling * falls_), arms = more * rules.arms;
    const double tilt = std::clamp(tilt_, -1.2, 1.2) * share * rules.upsets;
    const double thrown =
        share * rules.throws *
        (thrown_ < upSeconds ? math::smoothstep(thrown_ / upSeconds)
                             : 1 - math::smoothstep((thrown_ - upSeconds) / (throwSeconds - upSeconds)));
    const double opens = share * rules.opens * math::smoothstep(falls_);
    // The free arm is before her and the bat's behind: a greater angle takes the one up, the other down.
    // (the one a little out of step with the other)
    const double up = armThrow * thrown + armOpens * opens,
                 aside = spreadOpens * opens + spreadUpset * std::abs(tilt);
    const bool open = state_ == State::Rise || state_ == State::Middle || state_ == State::Reach ||
                      state_ == State::PushOff;
    const auto arm = [&](double& upper, double& lower, double most, double behind, double upwards) {
        const double bends = std::remainder(lower - upper, 360);
        const double least = std::min(elbowLeast, std::abs(bends));
        const double bent =
            std::max(least, std::abs(bends) + arms * elbowRound * round(behind + .2) + elbowOpens * opens);
        // Lift the leading arm and counter with the trailing one, even when the hands swap roles.
        // Soften the sweep at its extremes. The midpoint of the two bones controls the visible span.
        const bool front = std::cos(upper * whole / 360) > 0;
        const double lift = open ? (front ? 1 : -1) : upwards;
        upper += arms * most * round(behind) + lift * up + armUpset * tilt;
        const double elbow = std::copysign(open ? std::min(bent, 48.) : bent, bends);
        if (open) {
            const double level = front ? 14 : 198;
            const double offset = std::remainder(upper + .5 * elbow - level, 360);
            upper += 46 * std::tanh(offset / 42) - offset;
        }
        lower = upper + elbow;
    };
    arm(shape.freeArm, shape.freeForearm, freeRound, 0, 1);
    arm(shape.batArm, shape.batForearm, batArmRound, .21, -1);
    shape.armSpread += arms * spreadRound * round(.25) + aside;
    shape.forearmSpread += arms * spreadRound * round(.4) + aside;
    if (open) {
        shape.armSpread = std::clamp(shape.armSpread, 12., 36.);
        shape.forearmSpread = std::clamp(shape.forearmSpread, 2., 22.);
    }
    shape.bat += arms * batRound * round(.33);
    const double trunk = more * rules.trunk, leans = tiltLean * tilt * rules.trunk;
    shape.spineLow -= trunk * lowLean * round(.06) + leans;
    shape.spineUp -= trunk * upLean * round(.12) + leans;
    shape.head += trunk * headLean * round(.2) - leans * .5;
    const double legs = share * legs_ * rules.legs;
    // (a knee only bends: a shin goes with its thigh and further back)
    const double nearly = thighTreads * round(.1), far = -nearly;
    const auto bends = [&](double behind) { return kneeTreads * (.5 + .5 * round(behind)); };
    shape.nearThigh += legs * nearly;
    shape.nearShin += legs * (nearly - bends(.3));
    shape.nearFoot += legs * (nearly - bends(.3) - footTreads * round(.45));
    shape.farThigh += legs * far;
    shape.farShin += legs * (far - bends(.8));
    shape.farFoot += legs * (far - bends(.8) - footTreads * round(.95));
}
} // namespace prkos::layers
