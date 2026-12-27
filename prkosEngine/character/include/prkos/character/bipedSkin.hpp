/// @file
/// @brief A biped wearing a skin: the model bound to the body, its fingers curled and its crest swept
/// as the pose says, and the items in its hands placed.
/// @details Skins of bipeds are modelled in one bind pose, the **A-pose**: arms 45 degrees out to the
/// sides, everything else straight (`biped::bindPose`). Besides the 22 bones a skin may have 30 finger
/// joints (`thumb1_R` ... `pinky3_L`, each under the one before, the first under the hand, modelled
/// straight) and crest joints (`crest1`, `crest2`, ... under the head). `BipedSkin` drives those from
/// the pose (a model with other names gives them in `BindingOptions::jointOfBone`, as `skin.json`'s `bones`
/// does: `"index1_R": "index_01_r"`, `"crest1": "Hair.Crown"`; crest joints need not form a chain, each
/// sweeps about its own pivot): an empty hand's fingers by `biped::Pose::curl`, a hand that holds something
/// closed round it, the crest by `biped::Pose::hairBend`.
///
/// @code
///   using namespace prkos;
///   auto model = std::make_shared<const model::Model>(model::loadGlb(skinFolder / "model.glb"));
///   character::BipedSkin skin(model, body);
///   character::SkinPose placed;
///   skin.pose(body, biped::solve(body, pose), placed);        // every frame; then draw model with it
///
///   character::SkinPose batPlaced = character::itemPose(solved.attachments[bat],
///   solved.bones[biped::HandR].rotation, 25);
/// @endcode
#pragma once
#include "prkos/character/skinBinding.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"

#include <array>
#include <memory>
#include <vector>

namespace prkos::character {

/// @brief How far the joints of a finger bend (degrees, knuckle to tip).
struct FingerTuning {
    std::array<double, 3> gripDeg{72, 92, 48}; ///< Closed round a handle.
    double thumbOppositionDeg = 28;            ///< The thumb's turn across the palm, at rest; more in a grip.
    std::array<double, 2> thumbFlexDeg{10, 18}; ///< Its two outer joints at rest.
    double crestLimitDeg = 20;                  ///< The crest tips at most this far either way.
};

/// @brief A biped's skin, bound.
class BipedSkin {
public:
    /// @throws std::runtime_error when the model has none of the body's joints.
    BipedSkin(std::shared_ptr<const model::Model> model, const biped::Body& body,
              const BindingOptions& options = {});

    const model::Model& model() const {
        return *model_;
    }
    const std::shared_ptr<const model::Model>& shared() const {
        return model_;
    }
    const SkinBinding& binding() const {
        return binding_;
    }
    bool hasFingers() const {
        return fingers_;
    }
    int crestJoints() const {
        return static_cast<int>(crest_.size());
    }
    FingerTuning tuning;

    /// @return The joint carrying each joint's shadow geometry, or -1 for omitted details.
    /// Used once at model upload. Fingers share the hand's capsule and toes share the foot's.
    std::vector<int> shadowJoints() const;

    /// @brief The palette for a solved pose of the body this skin was bound to (or one of the same
    /// proportions holding other things).
    void pose(const biped::Body& body, const biped::Solved& solved, SkinPose& out) const;

private:
    std::shared_ptr<const model::Model> model_;
    SkinBinding binding_;
    /// Finger joints by side, finger (thumb, index, middle, ring, pinky) and joint; -1 without fingers.
    std::array<std::array<std::array<int, 3>, 5>, 2> finger_{};
    bool fingers_ = false;
    std::vector<int> crest_;
    mutable std::vector<math::Quat> extra_; ///< Scratch, kept to avoid an allocation per frame.
};

/// @brief Where a held item's model goes: its origin on the attachment's start, its +Y along it, its
/// roll taken from the hand that holds it.
SkinPose itemPose(const rig::AttachmentState& attachment, math::Quat handRotation, double unitsPerMetre);

/// @brief Place an item in reusable storage. After the first call the palette needs no allocation.
void itemPose(const rig::AttachmentState& attachment, math::Quat handRotation, double unitsPerMetre,
              SkinPose& out);

} // namespace prkos::character
