#include "prkos/motion/layers/transition.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
constexpr double fastestCmPerSecond = 1900; ///< Of a joint, at the steepest place of the change.
constexpr double armsCmPerSecond = 750;     ///< Of a hand that only sinks.
constexpr double steepest = 1.9; ///< How steep the weight is there: times the change over its time.
constexpr int parts = 6;         ///< The way is measured in so many.

using math::Vec3;

bool ofArm(biped::Bone bone) {
    for (const biped::Side side : biped::sides) {
        for (const biped::Bone right : {biped::ClavicleR, biped::UpperarmR, biped::ForearmR, biped::HandR}) {
            if (bone == biped::sided(right, side)) {
                return true;
            }
        }
    }
    return false;
}

/// How far a joint is turned past what it can do, radians.
double strain(const rig::Bone& bone, const math::Quat& turn) {
    return math::length(math::logMap(math::normalized(turn * math::conjugate(rig::clampQuat(bone, turn)))));
}

/// The turn of a joint from one rotation to another: the short way, or, when the two ways are nearly as
/// long, the one the joint can go. (A folded thigh is stretched past the front, not over the back.)
Vec3 between(const rig::Bone& bone, const math::Quat& from, const math::Quat& to) {
    constexpr double nearlyHalf = 2.4, clearly = .2;
    const Vec3 brief = math::logMap(math::normalized(to * math::conjugate(from)));
    const double angle = math::length(brief);
    if (angle < nearlyHalf) {
        return brief;
    }
    const Vec3 round = brief * (1 - 2 * std::numbers::pi / angle);
    const auto halfWay = [&](Vec3 way) { return math::expMap(way * .5) * from; };
    return strain(bone, halfWay(round)) + clearly < strain(bone, halfWay(brief)) ? round : brief;
}

/// The shortest turn from one direction to another.
Vec3 between(Vec3 from, Vec3 to) {
    const Vec3 axis = math::cross(to, from);
    const double sine = math::length(axis);
    if (sine < 1e-9) {
        return math::dot(from, to) < 0 ? Vec3{0, 0, std::numbers::pi} : Vec3{};
    }
    return axis * (std::atan2(sine, math::dot(from, to)) / sine);
}
} // namespace

void Transition::start(const biped::Body& body, const NeutralPose& from, const NeutralPose& to,
                       double seconds, Pace pace) {
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        turns_[i] = between(body.bone(static_cast<biped::Bone>(i)), to.local[i], from.local[i]);
    }
    for (std::size_t i = 0; i < held_.size(); ++i) {
        held_[i] = between(from.held[i], to.held[i]);
    }
    pelvisCm_ = from.pelvisCm - to.pelvisCm;
    centreCm_ = from.centreCm - to.centreCm;
    elapsed_ = 0;
    duration_ = armsDuration_ = seconds;
    if (pace != Pace::InTime) {
        const Ways ways = steepestCm(body, to);
        duration_ = armsDuration_ = std::max(seconds, steepest * ways.all / fastestCmPerSecond);
        if (pace == Pace::ArmsApart) {
            duration_ = seconds;
        }
        if (pace == Pace::ArmsAfter) {
            armsDuration_ = std::max(duration_, steepest * ways.arms / armsCmPerSecond);
        }
    }
}

Transition::Ways Transition::steepestCm(const biped::Body& body, const NeutralPose& to) const {
    auto was = jointsCm(body, to);
    Ways most;
    for (int i = 1; i <= parts; ++i) {
        NeutralPose pose = to;
        lay(pose, double(i) / parts, double(i) / parts);
        const auto is = jointsCm(body, pose);
        most.all = std::max(most.all, farthestCm(was, is));
        for (const biped::Bone hand : {biped::HandR, biped::HandL}) {
            most.arms = std::max(most.arms, math::length(is[hand] - was[hand]));
        }
        was = is;
    }
    return {most.all * parts, most.arms * parts};
}

double Transition::leftOf(double duration) const {
    if (elapsed_ >= duration) {
        return 0;
    }
    const double u = std::max(0., elapsed_ / duration), v = 1 - u;
    return v * v * v * (1 + 3 * u + 6 * u * u);
}

void Transition::apply(NeutralPose& pose, double weight) const {
    if (const double arms = leftOf(armsDuration_) * weight; arms > 0) { // (they are never there before)
        lay(pose, left() * weight, arms);
    }
}

void Transition::lay(NeutralPose& pose, double w, double arms) const {
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        pose.local[i] = math::normalized(
            math::expMap(turns_[i] * (ofArm(static_cast<biped::Bone>(i)) ? arms : w)) * pose.local[i]);
    }
    for (std::size_t i = 0; i < held_.size(); ++i) {
        pose.held[i] = math::rotate(math::expMap(held_[i] * arms), pose.held[i]);
    }
    pose.pelvisCm = pose.pelvisCm + pelvisCm_ * w;
    pose.centreCm = pose.centreCm + centreCm_ * w;
}
} // namespace prkos::layers
