/// @file
/// @brief Makes a model follow a rig: which joint of the model is which bone, and the joint matrices
/// for a solved pose.
/// @details A skin is modelled once, standing in a bind pose. `SkinBinding` matches the model's joints
/// to the rig's bones by name and, for every pose after that, produces the `Palette` the renderer
/// skins the model with. Three rules make any reasonable model fit any rig:
///
/// - **Joints go where the bones are.** A matched joint's pivot is put on its bone's joint, so a model
///   whose limbs are a little longer or shorter is stretched onto the rig instead of floating off it.
/// - **Bones turn by how far they have turned since the bind pose**, measured in the world, so the
///   model's own joint frames do not matter.
/// - **A model in another stance is turned into the rig's** (`BindingOptions::fitDirections`): each
///   matched joint is first turned so that its bone points the way the rig's does in the bind pose.
///
/// Joints the rig has no bone for (fingers, hair, a held prop's mesh) follow the joint above them, and
/// can be given an extra turn each frame — that is how fingers curl.
///
/// **Spaces.** The model is in glTF space (metres, +Y up, facing +Z, its left at +X). A solved pose is
/// in the rig's world (game units, y down, z away from the viewer). The palette takes the model to
/// metres in the world's axes, relative to `SkinPose::originM`, so its numbers stay small wherever
/// the character stands in a level.
///
/// @code
///   using namespace prkos;
///   rig::Solved bind = rig::solve(skeleton, bindPose, /*limits=*/false);      // as the skin was modelled
///   character::SkinBinding binding(model, skeleton, bind);
///   character::SkinPose placed;
///   binding.pose(rig::solve(skeleton, pose), /*unitsPerMetre=*/25, {}, placed);   // every frame
///   // renderer: draw `model` with placed.palette at placed.originM
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/model/model.hpp"
#include "prkos/motion/rig/pose.hpp"
#include "prkos/motion/rig/skeleton.hpp"

#include <map>
#include <span>
#include <string>
#include <vector>

namespace prkos::character {

/// @brief A model placed for one frame.
struct SkinPose {
    math::Vec3 originM;               ///< World metres (x right, y down, z away from the viewer).
    model::Palette palette;           ///< Model space to metres from `originM`, in the world's axes.
    std::vector<math::Affine> frames; ///< Joint frames before inverse bind, reused between calls to pose().
};

/// @brief How a model's joints are matched to a rig's bones.
struct BindingOptions {
    /// Bone id to joint name, where the model names a joint differently (`"shank_R": "calf_r"`).
    std::map<std::string, std::string> jointOfBone;
    /// Turn each matched joint so its bone points as the rig's does in the bind pose. Does nothing for
    /// a model made on the rig; makes one modelled in another stance usable.
    bool fitDirections = true;
};

/// @brief A model bound to a rig.
class SkinBinding {
public:
    SkinBinding() = default;
    /// @param bindPose The rig solved in the pose the model stands in, root at the origin, yaw 0.
    SkinBinding(const model::Model& model, const rig::Skeleton& skeleton, const rig::Solved& bindPose,
                const BindingOptions& options = {});

    int jointCount() const {
        return static_cast<int>(links_.size());
    }
    /// @return The bone that drives a joint, or -1 when it follows the joint above it.
    int boneOf(int joint) const {
        return links_[static_cast<std::size_t>(joint)].bone;
    }
    /// @return The joint a bone drives, or -1.
    int jointOf(int bone) const {
        return jointOfBone_[static_cast<std::size_t>(bone)];
    }
    /// @return The nearest bone at or above a joint: the frame its extra turn is given in.
    int carrierOf(int joint) const {
        return links_[static_cast<std::size_t>(joint)].carrier;
    }
    /// @return Ids of the rig's bones no joint was found for. They are skipped; what they would move
    /// follows the bone above.
    const std::vector<std::string>& unmatchedBones() const {
        return unmatched_;
    }

    /// @brief The palette for a solved pose.
    /// @param unitsPerMetre The solved pose's world units in a metre.
    /// @param extra Optional, by joint: a rotation in the frame of the joint's carrier bone, applied
    /// about the joint to it and everything below it. Empty, or identity, for none.
    void pose(const rig::Solved& solved, double unitsPerMetre, std::span<const math::Quat> extra,
              SkinPose& out) const;

private:
    struct Link {
        int bone = -1;    ///< Driving bone, or -1.
        int parent = -1;  ///< Joint above it in the model, or -1.
        int carrier = 0;  ///< Nearest bone at or above it.
        math::Vec3 bindM; ///< Its pivot as modelled.
        math::Quat fit;   ///< For a driven joint: the turn from the model's stance to the rig's bind pose.
        /// For a driven joint: where the model's axes point in its bone's frame at the bind pose.
        math::Vec3 axisX{}, axisY{}, axisZ{};
    };
    std::vector<Link> links_;
    std::vector<int> order_; ///< Joints, parents first.
    std::vector<int> jointOfBone_;
    int anchor_ = -1; ///< The driven joint that joints under no other joint follow.
    std::vector<std::string> unmatched_;
};

} // namespace prkos::character
