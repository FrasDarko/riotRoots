/// @file
/// @brief A body's pose without where it is, which way it faces and how it is turned over: what the layers
/// work on.
/// @details In the neutral frame she stands upright and faces forward: x forward, y up, z to her right, from
/// the middle of the bottom of her box. The facing and the spin are laid on last, by `placed`:
///
/// `world = box + T(c) * R(spin about the plane's normal) * R(yaw about her up axis) * T(-c) * pose`
///
/// with `c` the point she turns over about, on the axis of the box: in the air her centre of mass, elsewhere
/// a little above the pelvis. So nothing in a pose has to know whether she stands on her head.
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

/// @brief How far above the pelvis' joint a generator's pose turns over, cm.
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
    /// The point the body turns over about, cm, in the same frame.
    math::Vec3 centreCm{};
    /// The bat arm's bones are as long as they are; its joints stand this many times as far from each other.
    double batArmStretch = 1;
};

/// @brief Where a neutral pose is put.
struct Placement {
    math::Vec2 box{};   ///< The middle of the bottom of her box, world.
    double yawDeg = 0;  ///< 0 faces +x, -180 faces -x, -90 the viewer.
    double spinRad = 0; ///< How far she is turned over in the plane of play, clockwise as it is seen.
};

/// @return The rotation of the upright body's frame in the world.
math::Quat frameOf(const Placement& placement);

/// @return A point of the world in the neutral frame of a pose turned over about `centreCm`, cm.
math::Vec3 intoNeutral(const biped::Body& body, math::Vec3 centreCm, const Placement& at, math::Vec3 world);

/// @brief Take a solved pose apart: `placed(body, neutralOf(...), {box, solved.yawDeg})` gives it back. What
/// turns the body otherwise than by its yaw is in the pelvis' rotation.
NeutralPose neutralOf(const biped::Body& body, const biped::Solved& solved, math::Vec2 box);

/// @brief Forward kinematics of a neutral pose at a place. No limits, no shoulder rhythm: the pose is as it
/// is to be.
biped::Solved placed(const biped::Body& body, const NeutralPose& pose, const Placement& placement);

/// @return The end of every bone from the middle of the box's bottom, in the neutral frame, cm.
std::array<math::Vec3, biped::boneCount> jointsCm(const biped::Body& body, const NeutralPose& pose);

/// @return The longest way any joint has from one to the other, cm.
double farthestCm(const std::array<math::Vec3, biped::boneCount>& from,
                  const std::array<math::Vec3, biped::boneCount>& to);

/// @return `from` with every joint turned `share` of the way to `to`, the short way.
NeutralPose between(const NeutralPose& from, const NeutralPose& to, double share);

/// @return A pose that was drawn with one yaw as it has to be to look the same with another.
NeutralPose facing(NeutralPose pose, double fromDeg, double toDeg);

/// @return The centre of mass of a pose, with what she holds, from its pelvis' joint: forward, up and to the
/// right, cm.
math::Vec3 centreOfMassCm(const biped::Body& body, const NeutralPose& pose);
/// @return How high the centre of mass is over her soles when she stands, cm.
double standingCentreCm(const biped::Body& body);

} // namespace prkos::layers
