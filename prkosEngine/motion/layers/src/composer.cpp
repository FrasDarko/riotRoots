#include "prkos/motion/layers/composer.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <numbers>

namespace prkos::layers {
namespace {
// How fast a joint goes against the middle of the box. The feet of a sprint stay well below both.
constexpr double changedCmPerSecond = 1700; ///< Faster: a generator went over to another pose by itself.
constexpr double fastestCmPerSecond = 2300; ///< No joint is drawn faster than this.
constexpr double shortestFrame = 1. / 240;
/// How long it takes her to come down on the ground for a roll, and to leave it again.
constexpr double settleSeconds = .08;

/// The end of every bone from the point she turns over about, as she is placed, cm.
std::array<math::Vec3, biped::boneCount> aboutCentre(const biped::Body& body, const NeutralPose& pose,
                                                     const Placement& at) {
    const math::Quat turned = frameOf(at);
    auto joints = jointsCm(body, pose);
    for (math::Vec3& joint : joints) {
        joint = math::rotate(turned, joint - pose.centreCm);
    }
    return joints;
}
double approach(double value, double target, double by) {
    return value < target ? std::min(target, value + by) : std::max(target, value - by);
}
} // namespace

Composer::Composer(const biped::Body& body, const Animation& animation)
    : body_(&body), animation_(&animation), standingCm_(standingCentreCm(body)) {}

NeutralPose Composer::base(const Moment& now) const {
    const auto shape = [&](ShapeName name, ShapeName next) {
        const double drift = animation_->air.drift * through(animation_->air, now.state, now.risePerJump);
        NeutralPose pose =
            posed(*body_, between(animation_->shapes[name], animation_->shapes[next], drift), standingCm_);
        pose.curl = now.generated.curl;
        pose.breath = now.generated.breath;
        pose.hairBend = now.generated.hairBend;
        return pose;
    };
    switch (now.state) {
    case State::PushOff:
        return shape(ShapeName::PushOff, ShapeName::Rise);
    case State::Rise:
        return shape(ShapeName::Rise, ShapeName::Middle);
    case State::Middle:
        return shape(ShapeName::Middle, ShapeName::Reach);
    case State::Reach:
        return shape(ShapeName::Reach, ShapeName::Reach);
    case State::Cartwheel:
        return shape(ShapeName::Cartwheel, ShapeName::Cartwheel);
    case State::Tuck:
        return shape(ShapeName::Tuck, ShapeName::Tuck);
    case State::Roll:
        return shape(ShapeName::Roll, ShapeName::Roll);
    case State::Landing:
        return shape(ShapeName::Landing, ShapeName::Landing);
    default:
        return neutralOf(*body_, now.generated, now.box);
    }
}

double Composer::secondsInto(State state) const {
    const TransitionTimes& t = animation_->transitions;
    switch (state) {
    case State::Idle:
        return inAir(state_) ? t.landing : t.idle;
    case State::Run:
    case State::Slope:
        return inAir(state_) ? t.landing : t.run;
    case State::Wall:
        return t.wall;
    case State::Roll:
        return t.roll;
    case State::Landing:
        return t.landing;
    case State::PushOff:
        return t.pushOff;
    case State::Cartwheel:
        return t.cartwheel;
    case State::Tuck:
    case State::Over:
        return t.tuck;
    case State::Rise:
        return t.rise;
    case State::Middle:
    case State::Reach:
        return t.fall;
    }
    return 0;
}

/// No joint is drawn faster than it may go: what the turn over leaves is shared by the pose and the facing.
void Composer::limitWay(NeutralPose& pose, Placement& at, double weight, double seconds) {
    const NeutralPose wanted = pose;
    const double yaw = at.yawDeg, most = fastestCmPerSecond * seconds / weight;
    double share = 1;
    for (int tries = 0; tries < 6; ++tries) { // (a joint goes round, not straight: each share is a guess)
        const double way = farthestCm(aboutCentre(*body_, pose, at), lastWas_);
        if (way <= most) {
            return;
        }
        share *= std::min(.9, .98 * most / way);
        pose = between(*last_, wanted, share);
        at.yawDeg = lastYawDeg_ + (yaw - lastYawDeg_) * share;
    }
}

/// How far she is raised for the ground: a roll and a landing rest on it; coming down, with
/// something left of a turn and between two poses she is kept out of it.
double Composer::raisedUnits(const NeutralPose& pose, const Placement& at, const Moment& now) {
    const double by = animation_->layers.weight(Layer::Transition) > 0 ? now.seconds / settleSeconds : 1;
    rests_ = approach(rests_, now.state == State::Roll || now.state == State::Landing ? 1 : 0, by);
    // (coming down the legs reach further than the ground is, and between two poses a foot can too)
    const bool turns = now.turning && animation_->layers.weight(Layer::Spin) > 0;
    const bool changes = animation_->layers.weight(Layer::Transition) > 0 && change_.left() > 0;
    const bool near = now.landsIn && *now.landsIn < settleSeconds;
    stands_ = approach(stands_, near && (turns || changes || inAir(now.state)) ? 1 : 0, 2 * by);
    if (rests_ <= 0 && stands_ <= 0) {
        return 0;
    }
    // (in the air a roll goes with the box)
    const double deep = biped::depthInGround(*body_, placed(*body_, pose, at),
                                             now.landsIn == 0. ? now.ground : std::nullopt, at.box.y);
    const double rests = math::smoothstep(rests_), stands = math::smoothstep(stands_);
    return rests * deep + (1 - rests) * stands * std::max(0., deep);
}

const biped::Solved& Composer::compose(const Moment& now) {
    const LayerSettings& layers = animation_->layers;
    NeutralPose pose = base(now);
    change_.advance(now.seconds);
    const double seconds = std::max(now.seconds, shortestFrame);
    const auto joints = jointsCm(*body_, pose);
    const bool afresh = farthestCm(joints, baseWas_) > changedCmPerSecond * seconds;
    baseWas_ = joints;
    if (last_ && (now.state != state_ || afresh)) {
        change_.start(*body_, *last_, pose, secondsInto(now.state));
    }
    state_ = now.state;
    const double facing = layers.weight(Layer::Facing), spin = layers.weight(Layer::Spin);
    Placement at{.box = now.box,
                 .yawDeg = now.generated.yawDeg + (now.yawDeg - now.generated.yawDeg) * facing,
                 .spinRad = now.spinDeg * spin * std::numbers::pi / 180};
    if (const double weight = layers.weight(Layer::Transition); last_ && weight > 0) {
        change_.apply(pose, weight);
        limitWay(pose, at, weight, seconds);
    }
    last_ = pose;
    lastYawDeg_ = at.yawDeg;
    lastWas_ = aboutCentre(*body_, pose, at);
    at.box.y -= raisedUnits(pose, at, now);
    bat_.apply(*body_, animation_->arcs, animation_->strike,
               {.at = at,
                .box = now.box,
                .strike = now.strike,
                .spinDegPerSecond = now.spinDegPerSecond * spin,
                .legsFree = inAir(now.state),
                .ground = now.ground,
                .weight = layers.weight(Layer::Bat),
                .seconds = now.seconds},
               pose);
    armStretch_ = pose.batArmStretch;
    drawn_ = placed(*body_, pose, at);
    const double unit = body_->unitsPerCm();
    centre_ = {at.box.x + pose.centreCm.x * unit, at.box.y - pose.centreCm.y * unit, -pose.centreCm.z * unit};
    return drawn_;
}
} // namespace prkos::layers
