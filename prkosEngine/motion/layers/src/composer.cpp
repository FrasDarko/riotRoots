#include "prkos/motion/layers/composer.hpp"

#include <algorithm>

namespace prkos::layers {
namespace {
// How fast a joint goes against the middle of the box. The feet of a sprint stay well below both.
constexpr double changedCmPerSecond = 1700; ///< Faster: a generator went over to another pose by itself.
constexpr double fastestCmPerSecond = 2300; ///< No joint is drawn faster than this.
constexpr double shortestFrame = 1. / 240;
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
    case State::PushOff:
        return t.pushOff;
    case State::Cartwheel:
        return t.cartwheel;
    case State::Tuck:
        return t.tuck;
    case State::Rise:
        return t.rise;
    case State::Middle:
    case State::Reach:
        return t.fall;
    }
    return 0;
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
    if (const double weight = layers.weight(Layer::Transition); last_ && weight > 0) {
        change_.apply(pose, weight);
        const double most = fastestCmPerSecond * seconds / weight;
        for (int tries = 0; tries < 3; ++tries) { // (a joint goes round, not straight: the share is a guess)
            const double way = farthestCm(jointsCm(*body_, pose), lastWas_);
            if (way <= most) {
                break;
            }
            pose = between(*last_, pose, .98 * most / way);
        }
    }
    last_ = pose;
    lastWas_ = jointsCm(*body_, pose);
    drawn_ = placed(*body_, pose, {.box = now.box, .yawDeg = now.yawDeg});
    return drawn_;
}
} // namespace prkos::layers
