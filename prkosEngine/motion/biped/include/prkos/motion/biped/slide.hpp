/// @file
/// @brief The slide down steep ground: carried down a big slope on her heels, the arms spread and waving
/// for balance, as on ice.
/// @details She faces down the slope: the leading leg (`Tuning::slide.lead`) nearly straight on its heel
/// ahead, the other bent under her, its heel behind; the pelvis over them, sitting back up the slope -
/// lower and further back the steeper it is, and at least `clear` cm off it along its normal; the trunk
/// leaning a little forward. The soles are pitched toes up against the slope, the heels on it (the knees by
/// the legs' inverse kinematics). The arms wheel in two slow waves out of step, the trunk swaying against
/// them; the heels chatter on the ground. The slope's angle is a line fitted through the surface over
/// +-12 units about the box, followed in ~0.1 s (0 to 70 deg); where the slope ends the angle goes to the
/// flat and the pose with it.
///
/// `slideStart` once when the slide begins, with the last pose drawn: over `Tuning::slide.enterT` s the
/// trunk and the pelvis go from that pose's to the slide's, the arms by their rotations, the shoe tips
/// from where they were (relative to the box) to their places, kept above the slope. `slide` every frame.
/// What the hands hold is kept out of the slope and, in the picture, off the face.
///
/// Units are the world's (game units of 4 cm, y down), joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   SlideState slip;
///   slideStart(body, tuning, slip, SlideStartInput{.prevPose = lastPose, .prevX = boxX, .prevY = boxY});
///   // every frame down the slope:
///   Pose pose = slide(body, tuning, slip, SlideInput{.x = x, .y = y, .side = +1, .surface = ground,
///                                                    .dtSeconds = dt, .yawDeg = 0});
///   // slip.feet: the ankles, for the generator that follows
/// @endcode
#pragma once

#include "prkos/math/oblique.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief What `slideStart` starts from. Prototype: `slideStart(rig, st, inp)`'s `inp`.
struct SlideStartInput {
    std::optional<Pose> prevPose{}; ///< The last pose drawn; none: no entry.
    std::optional<double> prevX{};  ///< Its box's bottom; no entry without prevX.
    std::optional<double> prevY{};
    std::optional<Cheat> cheat{};
};

/// @brief The entry, from the last pose: by bone, the rotations (`Tuning::slideIds`: all of them) and the
/// trunk's and the pelvis's joint parameters (`Tuning::trunkIds`); the shoe tips and the root relative to
/// the box. Prototype: `st.from`.
struct SlideFrom {
    std::array<math::Quat, rig::maxBones> rotation{};
    std::array<rig::JointParams, rig::maxBones> joints{};
    std::array<math::Vec3, 2> tip{};
    math::Vec3 root{};
};

/// @brief What a slide frame ran with. Prototype: `st.params`.
struct SlideParams {
    double angleDeg = 0; ///< The slope as followed.
    double kE = 0;       ///< The entry's progress, 0..1.
};

/// @brief What `slide` keeps between frames. Prototype: `st`.
struct SlideState {
    double tSeconds = 0;
    /// Per attachment: the wrist's change that keeps it out of the slope (`st.prop`).
    std::array<WristAngles, rig::maxAttachments> prop{};
    std::optional<SlideFrom> from{};
    std::optional<double> angleRad{};                ///< The slope's angle as followed (`st.ang`).
    std::optional<std::array<math::Vec3, 2>> feet{}; ///< The ankles (world), by side.
    SlideParams params{};
};

/// @brief What `slide` reads each frame. Prototype: `slide(rig, st, inp)`'s `inp`.
struct SlideInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double side = 1; ///< +1: down to the right, -1 to the left (0 counts as +1).
    /// The ground; where it gives none (or without one), at the box's bottom.
    std::optional<GroundQuery> surface{};
    double dtSeconds = 0;
    double yawDeg = 0;
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose (the template); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    /// The picture's projection (only its shears), for keeping what the hands hold off the face; unset:
    /// shears 0 and 0.4.
    std::optional<math::ObliqueProjection> projection{};
};

/// @brief Starts the slide (resets `state`), entering from the last pose when given with its box.
void slideStart(const Body& body, const Tuning& tuning, SlideState& state, const SlideStartInput& input);

/// @brief The slide's pose for this frame: joint parameters with the legs' rotations from their inverse
/// kinematics (and, entering, the arms'), the root placed over the slope.
Pose slide(const Body& body, const Tuning& tuning, SlideState& state, const SlideInput& input);

} // namespace prkos::biped
