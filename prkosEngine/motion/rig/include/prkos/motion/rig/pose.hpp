/// @file
/// @brief A pose of a skeleton and what it works out to: where every bone is in the world.
/// @details A `Pose` is what an animation produces each step: joint parameters per bone (or a rotation
/// given directly, which wins), where the root is and how the whole body is turned. `solve` runs the
/// forward kinematics and returns bone positions and rotations, the named points, the attachments and
/// the centre of mass.
///
/// **World.** Game units, y down, z away from the viewer.
/// `world = root + unitsPerCm * Rw * model`, with
/// `Rw = rotX(180 deg) * rotZ(wspin) * rotY(yaw) * rotX(tilt) * rotZ(spin)`. Yaw 0 faces +x with the
/// body's right side toward the viewer; yaw -180 faces -x; a turn passes through -90, facing the viewer.
///
/// A body with rules of its own (a shoulder girdle that follows the arm, say) uses the two halves
/// separately: `localRotations`, its own changes to them, then `solve` on the result.
///
/// @code
///   using namespace prkos::rig;
///   Pose pose;
///   pose.joints[thigh] = {30, 0, 0};          // degrees: [a, b, t]
///   pose.setRotation(shank, kneeRotation);    // or a rotation, e.g. from IK
///   pose.root = {120, 300, 0};
///   pose.yawDeg = -180;                       // facing left
///   Solved body = solve(skeleton, pose);
///   prkos::math::Vec3 knee = body.bones[shank].start;
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/rig/skeleton.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace prkos::rig {

/// @brief One rotation per bone, by bone index.
using Rotations = std::array<math::Quat, maxBones>;

/// @brief Where a skeleton is and how each joint is turned.
struct Pose {
    std::array<JointParams, maxBones> joints{}; ///< `[a, b, t]` in degrees, by bone index.
    Rotations rotations{};                      ///< Used for the bones flagged in `direct`.
    std::uint32_t direct = 0;                   ///< Bit per bone: its rotation is given, not its parameters.
    math::Vec3 root;                            ///< World position of the root bone's start.
    double yawDeg = 0;                          ///< Facing: 0 = +x, -180 = -x, -90 = toward the viewer.
    double spin = 0; ///< Radians about the body's own lateral axis, + = backward (a salto).
    double tilt = 0; ///< Radians about the direction faced, + = the right side down (a shoulder roll).
    double wspin =
        0; ///< Radians about the viewer's axis, applied before the yaw (a salto in the picture plane).
    /// The axis of each attachment in its bone's frame for this pose, where it differs from the
    /// skeleton's (a bat turned in the fingers).
    std::array<std::optional<math::Vec3>, maxAttachments> attachmentDirection{};

    /// @brief Give a bone's rotation directly; it then ignores `joints` for that bone.
    void setRotation(int bone, math::Quat q) {
        rotations[static_cast<std::size_t>(bone)] = q;
        direct |= std::uint32_t{1} << bone;
    }
    /// @brief Whether a bone's rotation was given directly.
    bool hasRotation(int bone) const {
        return (direct >> bone & 1U) != 0;
    }
    /// @brief Go back to the joint parameters for a bone.
    void clearRotation(int bone) {
        direct &= ~(std::uint32_t{1} << bone);
    }
};

/// @brief A bone placed in the world.
struct BoneState {
    math::Vec3 start; ///< The joint it turns about.
    math::Vec3 end;
    math::Quat rotation; ///< Bone frame to world.
    math::Quat local;    ///< Its joint's rotation, relative to the parent.
};

/// @brief An attachment placed in the world.
struct AttachmentState {
    math::Vec3 start;
    math::Vec3 end;
    math::Vec3 direction; ///< Unit vector from start to end.
    math::Vec3 grip;      ///< Where it is held.
};

/// @brief A solved pose.
struct Solved {
    std::array<BoneState, maxBones> bones{};
    std::array<math::Vec3, maxPoints> points{}; ///< By `Skeleton::points()` index.
    std::array<AttachmentState, maxAttachments> attachments{};
    math::Vec3 centreOfMass;     ///< Body segments and attachments.
    math::Vec3 bodyCentreOfMass; ///< Body segments alone.
    double mass = 0;             ///< kg, with attachments.
    double bodyMass = 0;
    math::Quat worldRotation; ///< `Rw`: the model frame in the world.
    double unitsPerCm = 0.25;
    double yawDeg = 0;

    /// @brief A point given in a bone's frame (cm), in the world.
    math::Vec3 at(int bone, math::Vec3 local) const {
        const BoneState& b = bones[static_cast<std::size_t>(bone)];
        return math::madd(b.start, math::rotate(b.rotation, local), unitsPerCm);
    }
    /// @brief The rotation of a bone's parent, or of the whole body for the root.
    math::Quat parentRotation(const Skeleton& skeleton, int bone) const {
        const int parent = skeleton.bone(bone).parent;
        return parent >= 0 ? bones[static_cast<std::size_t>(parent)].rotation : worldRotation;
    }
};

/// @brief The model frame's rotation in the world for a pose (`Rw` above).
math::Quat worldRotation(const Pose& pose);

/// @brief Each joint's rotation for a pose: from its parameters or as given, within the joint's limits
/// when `limits` is set (free bones are never limited).
Rotations localRotations(const Skeleton& skeleton, const Pose& pose, bool limits = true);

/// @brief Forward kinematics from joint rotations; the pose supplies the root, the body's turn and the
/// attachment directions.
Solved solve(const Skeleton& skeleton, const Rotations& locals, const Pose& pose);

/// @brief Forward kinematics of a pose: `solve(skeleton, localRotations(skeleton, pose, limits), pose)`.
Solved solve(const Skeleton& skeleton, const Pose& pose, bool limits = true);

} // namespace prkos::rig
