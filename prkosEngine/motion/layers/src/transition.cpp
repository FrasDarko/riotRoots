#include "prkos/motion/layers/transition.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
constexpr double fastestCmPerSecond = 1300; ///< Of a joint, at the steepest place of the change.
constexpr double steepest = 1.9; ///< How steep the weight is there: times the change over its time.

using math::Vec3;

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
        // (logMap: the short way round)
        turns_[i] = math::logMap(math::normalized(from.local[i] * math::conjugate(to.local[i])));
    }
    for (std::size_t i = 0; i < held_.size(); ++i) {
        held_[i] = between(from.held[i], to.held[i]);
    }
    pelvisCm_ = from.pelvisCm - to.pelvisCm;
    centreCm_ = from.centreCm - to.centreCm;
    elapsed_ = 0;
    duration_ = seconds;
    if (pace == Pace::Unhurried) {
        const double farthest = farthestCm(jointsCm(body, from), jointsCm(body, to));
        duration_ = std::max(seconds, steepest * farthest / fastestCmPerSecond);
    }
}

double Transition::left() const {
    if (elapsed_ >= duration_) {
        return 0;
    }
    const double u = std::max(0., elapsed_ / duration_), v = 1 - u;
    return v * v * v * (1 + 3 * u + 6 * u * u);
}

void Transition::apply(NeutralPose& pose, double weight) const {
    const double w = left() * weight;
    if (w <= 0) {
        return;
    }
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        pose.local[i] = math::normalized(math::expMap(turns_[i] * w) * pose.local[i]);
    }
    for (std::size_t i = 0; i < held_.size(); ++i) {
        pose.held[i] = math::rotate(math::expMap(held_[i] * w), pose.held[i]);
    }
    pose.pelvisCm = pose.pelvisCm + pelvisCm_ * w;
    pose.centreCm = pose.centreCm + centreCm_ * w;
}
} // namespace prkos::layers
