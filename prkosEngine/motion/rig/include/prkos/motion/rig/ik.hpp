/// @file
/// @brief Inverse kinematics on a skeleton: joint rotations that put a limb's end on a target.
/// @details `twoBone` solves a limb of two bones (thigh and shank, upper arm and forearm) analytically
/// (Tolani et al. 2000) and returns the two joint rotations; `orient` gives the joint rotation under
/// which a bone has a wanted world rotation. Both read a solved pose, so the order of work is: solve,
/// ask for rotations, write them into the pose with `Pose::setRotation`, solve again.
///
/// The limb's bones must lie along their local -y at rest and bend about the upper bone's local z, as
/// arms and legs are usually described.
///
/// @code
///   using namespace prkos::rig;
///   Solved body = solve(skeleton, pose);
///   LimbRotations leg = twoBone(skeleton, body, thigh, shank, footTarget, /*pole=*/forward, +1);
///   pose.setRotation(thigh, leg.upper);
///   pose.setRotation(shank, leg.lower);
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/rig/pose.hpp"
#include "prkos/motion/rig/skeleton.hpp"

namespace prkos::rig {

/// @brief The joint rotations of a solved limb, and where it ended up.
struct LimbRotations {
    math::Quat upper;  ///< Local rotation of the upper bone.
    math::Quat lower;  ///< Local rotation of the lower bone.
    math::Vec3 middle; ///< The middle joint (knee, elbow), world.
    math::Vec3 end;    ///< The limb's end: the target, or as near as the limb reaches.
};

/// @brief Solve the limb `upper` + `lower` so the lower bone's end reaches `target` (world), the middle
/// joint bending toward `pole` (a world direction).
/// @param bendSign +1 when the middle joint moves toward the bones' local +x (a knee), -1 toward -x
/// (an elbow: the forearm flexes forward, the elbow points back).
LimbRotations twoBone(const Skeleton& skeleton, const Solved& solved, int upper, int lower, math::Vec3 target,
                      math::Vec3 pole, double bendSign = 1);

/// @brief The joint rotation that gives `bone` the world rotation `world` under its parent as solved.
math::Quat orient(const Skeleton& skeleton, const Solved& solved, int bone, math::Quat world);

} // namespace prkos::rig
