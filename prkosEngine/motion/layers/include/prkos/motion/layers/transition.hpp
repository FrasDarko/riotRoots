/// @file
/// @brief Takes the jump out of any change of shape: the new pose counts from its first moment, and what it
/// differs from the last picture by fades away.
/// @details For each joint the turn from the new pose to the last one drawn is taken once, the short way
/// round (or, where both ways are nearly as long, the one the joint can go), and laid on the new pose with a
/// weight that goes from 1 to 0 with neither a jump nor a jerk. Starting again before the end starts from
/// what is drawn then. The way round is never chosen again in between: a joint does not change its mind on
/// the way.
///
/// @code
///   layers::Transition change;
///   if (stateChanged) { change.start(body, lastDrawn, pose, .12); }
///   change.advance(seconds);
///   change.apply(pose);                        // every frame
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

namespace prkos::layers {

class Transition {
public:
    enum class Pace { Unhurried, InTime };
    /// @param from What was drawn last. @param to The new pose at this moment.
    /// @param seconds How long it takes.
    /// @param pace Whether it may take longer, when a joint would else have to go faster than a body can.
    void start(const biped::Body& body, const NeutralPose& from, const NeutralPose& to, double seconds,
               Pace pace = Pace::Unhurried);
    void advance(double seconds) {
        elapsed_ += seconds;
    }
    /// @param weight 1 all of it, 0 none.
    void apply(NeutralPose& pose, double weight = 1) const;
    /// @return How much of the difference is left, 1..0.
    double left() const;

private:
    /// Lays the difference on a pose with this weight, 1 the pose it began from.
    void lay(NeutralPose& pose, double weight) const;
    /// How far a joint goes for the whole weight where it goes farthest, cm: round, not straight across.
    double steepestCm(const biped::Body& body, const NeutralPose& to) const;

    std::array<math::Vec3, biped::boneCount> turns_{};
    std::array<math::Vec3, rig::maxAttachments> held_{};
    math::Vec3 pelvisCm_{}, centreCm_{};
    double elapsed_ = 0, duration_ = 0;
};

} // namespace prkos::layers
