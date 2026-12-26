/// @file
/// @brief A body's pose without where it is, which way it faces and how it is turned over: what the layers
/// work on.
/// @details In the neutral frame she stands upright and faces forward: x forward, y up, z to her right, from
/// the middle of the bottom of her box. The facing and the spin are laid on last, by `placed`:
///
/// `world = box + T(c) * R(spin about the plane's normal) * R(yaw about her up axis) * T(-c) * pose`
///
/// with `c`, her centre, a little above the pelvis on the axis of the box. So nothing in a pose has to know
/// whether she stands on her head.
///
/// @code
///   layers::NeutralPose pose = layers::neutralOf(body, solved, box);     // of any solved pose
///   biped::Solved her = layers::placed(body, pose, {.box = box, .yawDeg = -180, .spinRad = 1.2});
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"

#include <array>

namespace prkos::layers {

/// @brief How far above the pelvis' joint the body turns over, cm.
inline constexpr double centreAbovePelvisCm = 10;

struct NeutralPose {
    /// Each joint's rotation against its parent's; the pelvis' against the upright body.
    rig::Rotations local{};
    /// Where the pelvis' joint is: forward, up and to the right of the middle of the box's bottom, cm.
    math::Vec3 pelvisCm{};
    /// The way each held thing points in its hand's frame.
    std::array<math::Vec3, rig::maxAttachments> held{};
    std::array<double, 2> curl{1, 1};
    double breath = 0;
    double hairBend = 0;
    /// Where the body turns over, on the axis of the box, cm.
    math::Vec3 centreCm() const {
        return {0, pelvisCm.y + centreAbovePelvisCm, 0};
    }
};

/// @brief Where a neutral pose is put.
struct Placement {
    math::Vec2 box{};   ///< The middle of the bottom of her box, world.
    double yawDeg = 0;  ///< 0 faces +x, -180 faces -x, -90 the viewer.
    double spinRad = 0; ///< How far she is turned over in the plane of play, clockwise as it is seen.
};

/// @return The rotation of the upright body's frame in the world.
math::Quat frameOf(const Placement& placement);

/// @brief Take a solved pose apart: `placed(body, neutralOf(...), {box, solved.yawDeg})` gives it back. What
/// turns the body otherwise than by its yaw is in the pelvis' rotation.
NeutralPose neutralOf(const biped::Body& body, const biped::Solved& solved, math::Vec2 box);

/// @brief Forward kinematics of a neutral pose at a place. No limits, no shoulder rhythm: the pose is as it
/// is to be.
biped::Solved placed(const biped::Body& body, const NeutralPose& pose, const Placement& placement);

} // namespace prkos::layers
