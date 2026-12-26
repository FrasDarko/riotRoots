/// @file
/// @brief Gives a body its inertia: what moves goes on moving, and what stands sets out, however suddenly the
/// pose it follows changes its mind.
/// @details `Transition` lets no joint jump, but its speed may: a change of shape begins at rest, a trunk
/// held back to its limit starts and stops at once, a generator goes over to another step. Here the speed of
/// every joint is watched. Up to a change a body can do (`mostChange`) the pose is left as it is. What is
/// more than that is taken from the pose and given to an offset that carries on with the old speed and comes
/// to rest by itself, without swinging over. So nothing is late that moves steadily, and nothing stops dead.
///
/// The bat and what stands or holds come after it, and are at their places all the same.
///
/// @code
///   layers::Inertia inertia;                                // one per character
///   if (changes) inertia.restart();                         // `Transition` begins at the pose drawn last
///   inertia.apply(body, rules, at.yawDeg, dt, 1, pose);     // before the bat and the contacts
///   inertia.drawn(pose, at.yawDeg, dt);                     // whatever became of it since
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

#include <array>

namespace prkos::layers {

struct InertiaRules {
    double mostChange = 350; ///< Of the speed of a joint's far end, m/s in a second: more is a jolt.
    double settleSeconds =
        .035; ///< How soon what is carried on dies away: a third is left after about twice that.
    bool operator==(const InertiaRules&) const = default;
};

class Inertia {
public:
    /// @param yawDeg Where she is turned to, as her `Placement` has it. @param seconds Since the last pose.
    /// @param weight How much of what is carried on is laid on the pose, 0..1.
    void apply(const biped::Body& body, const InertiaRules& rules, double yawDeg, double seconds,
               double weight, NeutralPose& pose);
    /// @brief The same for how far she is lifted by the ground, as `apply` moves her pose.
    /// @param least No less than this, whatever is carried on: the ground does not give way. @return cm
    double lifted(const InertiaRules& rules, double cm, double seconds, double weight, double least);
    /// @brief She was drawn so much higher than `lifted` had it, and goes on from there.
    void lift(double cm) {
        lift_.off.y += cm;
    }
    /// @brief The pose as it was drawn in the end.
    void drawn(const NeutralPose& pose, double yawDeg, double seconds);
    /// @brief The same for one joint of which another layer knows better. @param speed Of its turning, rad/s.
    void drawn(biped::Bone bone, math::Quat turn, math::Vec3 speed);
    /// @brief What is followed sets out from the pose drawn last: that goes on as fast as it went.
    void restart();
    /// @return The turning speed from one rotation of a joint to another, rad/s.
    static math::Vec3 speedOf(math::Quat from, math::Quat to, double seconds);

private:
    /// One part: the speed of what it follows, and what it is drawn away from there.
    struct Part {
        math::Vec3 speed{}, off{}, offSpeed{};
        /// @param now The speed of what it follows. @param most A change of it that is no jolt.
        /// @param watches Whether jolts are taken up.
        math::Vec3 follow(math::Vec3 now, double most, double settleSeconds, double seconds, bool watches);
    };
    /// The hips are against the level: the turn about her own axis is theirs too.
    struct Drawn {
        std::array<math::Quat, biped::boneCount> turns{};
        std::array<math::Vec3, biped::boneCount> speeds{};
        math::Vec3 hips{}, hipsSpeed{};
    };
    std::array<Part, biped::boneCount> turns_{};
    std::array<math::Quat, biped::boneCount> turnsWere_{};
    Part hips_{}, lift_{};
    math::Vec3 hipsWere_{};
    double liftWas_ = 0;
    Drawn drawn_{};
    int seen_ = 0; ///< Poses there were: one has no speed yet.
};

} // namespace prkos::layers
