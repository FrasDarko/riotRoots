/// @file
/// @brief The Crawler wearing a skin: a model of it following a `crawler::Pose`.
/// @details A Crawler's skin is modelled in the rig's neutral stance (`crawler::neutralPose`) in the skin
/// contract's space: glTF axes and metres, the claws' contacts on Y = 0, the body's centre above the origin,
/// its +x end toward +Z and its near side (the right) toward -X. `CrawlerSkin` finds the model's joints by
/// name and gives each the move of the part of the machine it is named after, from the neutral stance to
/// the pose:
///
/// | Joint | Follows |
/// | --- | --- |
/// | `body` | the body: its place and its roll (required) |
/// | `hip_LF`, `femur_LF`, `tibia_LF` ... | the coxa, the femur, the tibia: along it, in the leg's plane |
/// | `foot_LF` ... | the contact, laid along the surface's normal |
/// | `clawFore_LF`, `clawAft_LF`, `clawMid_LF` ... | a claw, root to tip, stretched as it curls |
/// | the gears and rings of `figures::crawlerSpinners` | the body, turned about their pivots by the clock |
/// | `heart` | the body, scaled about its pivot by the core's glow |
/// | `lidFront`, `lidRear` | the body, turned about its -z through their pivots as the eyes light up |
/// | `stalk.L`, `lamp.L`, `pupil.L` and their right counterparts | the geared turn and the gaze |
/// | other joints with facing keys | their parent, rotated locally at the rig's current facing angle |
///
/// Legs are `LF`, `RF`, `LH`, `RH` (`crawler::legName`). A pivot is where the joint's bind frame puts its
/// origin. A joint of another name follows the joint above it, so a model made by hand (a GLB with these
/// names) may leave out what it does not have. `figures::crawlerModel` makes one.
///
/// @code
///   using namespace prkos;
///   const crawler::Rig rig = crawler::build({});
///   character::CrawlerSkin skin(std::make_shared<const model::Model>(figures::crawlerModel(rig)), rig);
///   character::SkinPose placed;
///   skin.pose(crawler::step(rig, state, input), placed);      // every frame; draw the model with it
/// @endcode
#pragma once
#include "prkos/character/skinBinding.hpp"
#include "prkos/math/affine.hpp"
#include "prkos/motion/crawler/pose.hpp"
#include "prkos/motion/crawler/rig.hpp"
#include "prkos/procgen/figures/crawler.hpp"

#include <array>
#include <memory>
#include <vector>

namespace prkos::character {

/// @brief A Crawler's skin, bound.
class CrawlerSkin {
public:
    /// @param look Where the gears, the rings, the heart and the lids turn and how fast (the model's
    /// pivots are its own).
    /// @throws std::runtime_error when the model has no joint named `body`.
    CrawlerSkin(std::shared_ptr<const model::Model> model, const crawler::Rig& rig,
                const figures::CrawlerLook& look = {});

    const model::Model& model() const {
        return *model_;
    }
    const std::shared_ptr<const model::Model>& shared() const {
        return model_;
    }

    /// @return The joint carrying each joint's shadow geometry, or -1 for omitted details.
    /// Only the body and main leg segments cast capsules.
    std::vector<int> shadowJoints() const;

    /// @brief The palette for a pose of the rig this skin was bound to.
    void pose(const crawler::Pose& pose, SkinPose& out) const;

    /// @brief Core intensity relative to rest, including the idle pulse and the boost from running.
    double intensity(const crawler::Pose& pose) const;

private:
    /// What moves a joint.
    enum class Role { Body, Hip, Femur, Tibia, Foot, ClawFore, ClawAft, ClawMid, Spin, Heart, Lid, Follow };
    enum class Optic { None, Linkage, Stalk, Lamp, Pupil, Wheel, Pinion };
    struct Link {
        Optic optic = Optic::None;
        std::size_t eye = 0;
        Role role = Role::Follow;
        int leg = 0;
        int parent = -1;
        math::Vec3 pivot;  ///< As modelled (metres).
        math::Vec3 axis{}; ///< A spinner's, in the model's axes.
        double turnsPerCycle = 0;
        double turnsPerSecond = 0;
    };
    /// A part's frame in the world (units): its origin, its axes, how far it is stretched along its x.
    struct Frame {
        math::Vec3 origin;
        math::Affine axes;
        double stretch = 1;
    };
    using LegFrames = std::array<Frame, 7>; ///< Hip, femur, tibia, foot, the claws fore, aft and mid.

    LegFrames legFrames(const crawler::Pose& pose, std::size_t leg) const;
    Frame bodyFrame(const crawler::Pose& pose) const;
    /// The move of a part from the neutral stance to its frame now, in the world (units).
    static math::Affine moved(const Frame& from, const Frame& to);

    std::shared_ptr<const model::Model> model_;
    crawler::Rig rig_;
    figures::CoreGlow glow_;
    struct Antenna {
        int base = -1;
        int elbow = -1;
        int piston = -1;
        int gimbal = -1;
        int sleeve = -1;
        int lamp = -1;
        int pupil = -1;
    };
    void articulate(const Antenna& arm, const crawler::EyePose& eye) const;
    std::array<Antenna, 2> antennae_;
    std::vector<Link> links_;
    std::vector<int> order_;   ///< Joints, parents first.
    math::Affine modelToRest_; ///< The model's space to the world's at the neutral stance (units).
    Frame bodyRest_;
    std::array<LegFrames, crawler::legCount> legsRest_{};
    mutable std::vector<math::Affine> placed_; ///< Scratch, kept to avoid an allocation per frame.
};

} // namespace prkos::character
