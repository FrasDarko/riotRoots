/// @file
/// @brief The roll: a landing too hard to absorb standing (`Tuning::roll.h`, `.v`) turned into a forward
/// roll over the shoulders and the back, the feet pinned while the legs reach them and set down again
/// when the soles come round.
/// @details The roll's shape is a curve through keys by its progress u (`Tuning::roll.keys`: the legs, the
/// trunk's lean, the round back, the arms): the contact, the deepest of the feet phase, the dive, onto
/// the shoulder, over the back, the feet coming round, a crouch over them for the gait to rise from. Its
/// pace is one roll per `dist` m of ground at the box's speed, within `t` s, or the caller's. The body turns
/// once forward about its lateral axis (`Pose::spin`), slow - fast - slow, and tilts so that one shoulder
/// comes down below the tucked head (the diagonal roll). The centre of mass stays over the box along the
/// ground, the lowest point of the body on the ground. A foot that touches the ground before the dive is
/// pinned: its ball joint stays put, the heel coming down after the forefoot and rising only as far as the
/// ankle cannot dorsiflex; it lets go at the dive or once the leg is stretched, and the feet are pinned again
/// when they come round. The free feet turn flat to the ground they are about to stand on. What the hands
/// hold is kept out of the ground by the wrists; the bat's forearm turns so the bat lies along it.
///
/// `rollStart` once at the contact, with the last pose drawn (the limbs blend from it in `tEnter` s, the
/// pelvis over the box fades from its place); `roll` every frame until `RollState::done`; then the gait
/// rises from the crouch (`RollState::feet` are the ankles). Units are the world's (game units of 4 cm,
/// y down; speeds in units/s), joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   RollState tumble;
///   rollStart(body, tuning, tumble, RollStartInput{.prevPose = airPose, .prevX = boxX, .prevY = boxY});
///   // every frame until tumble.done:
///   Pose pose = roll(body, tuning, tumble, RollInput{.x = x, .y = y, .vx = vx, .dtSeconds = dt,
///                                                    .ground = ground});
/// @endcode
#pragma once

#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief What `rollStart` starts from. Prototype: `rollStart(rig, st, inp)`'s `inp`.
struct RollStartInput {
    /// The last pose drawn (the limbs blend from it); every joint of a pose counts - the prototype skips
    /// joints a pose does not list, here they are zero.
    std::optional<Pose> prevPose{};
    std::optional<double> prevX{}; ///< Its box's bottom: its pelvis's place over the box fades out.
    std::optional<double> prevY{};
    /// s: the limbs from the last pose into the keys (off a slope's top the stride goes on into the
    /// tuck); unset or 0: `Tuning::roll.tEnter`.
    std::optional<double> enterSeconds{};
};

/// @brief A pinned foot: its ball joint (the foot's end) where it touched the ground, the pitch it came
/// with (rad, against the standing foot's), when, and whether it was pinned as the soles came round.
struct RollPin {
    math::Vec3 ball{};
    double pitch0 = 0;
    double t0 = 0;
    bool late = false;
};

/// @brief A leg's joint parameters: thigh, shank, foot, toes.
struct RollLeg {
    rig::JointParams thigh{};
    rig::JointParams shank{};
    rig::JointParams foot{};
    rig::JointParams toes{};
};

/// @brief A released foot: when, and where the inverse kinematics had its leg - it goes from there into
/// the keys in `Tuning::roll.release` s.
struct RollRelease {
    double t0 = 0;
    RollLeg from{};
};

/// @brief What a roll frame ran with. Prototype: `st.params`.
struct RollParams {
    double u = 0;
    double durationSeconds = 0;
    double spin = 0;
    std::array<bool, 2> pinned{}; ///< By side.
};

/// @brief What `roll` keeps between frames. Prototype: `st`. Set by `rollStart`.
struct RollState {
    double tSeconds = 0;
    double u = 0;      ///< The roll's progress, 0..1.
    bool done = false; ///< The turn is complete.
    std::array<std::optional<RollPin>, 2> pin{};
    std::array<std::optional<RollRelease>, 2> released{};
    /// By side: the pinned leg's joint parameters as its inverse kinematics last set them (`st.ikP`).
    std::array<std::optional<RollLeg>, 2> pinnedLeg{};
    /// Per attachment: the wrist's change that keeps it out of the ground (`st.prop`).
    std::array<WristAngles, rig::maxAttachments> prop{};
    double enterSeconds = 0;
    /// By bone: the limbs' joint parameters the roll blends from.
    std::array<std::optional<rig::JointParams>, rig::maxBones> from{};
    std::optional<math::Vec2> prevRel{}; ///< The last pose's pelvis relative to its box, until placed.
    std::optional<math::Vec2> carry{};   ///< Its offset from the roll's, fading out.
    std::optional<std::array<math::Vec3, 2>> feet{}; ///< The ankles (world), by side.
    double dir = 1;                                  ///< +1 facing +x.
    RollParams params{};
};

/// @brief What `roll` reads each frame. Prototype: `roll(rig, st, inp)`'s `inp`.
struct RollInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double vx = 0; ///< Units/s: the roll's pace.
    double dtSeconds = 0;
    double yawDeg = 0;
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose (the template); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    std::optional<GroundQuery> ground{}; ///< Without one (or where it gives none): flat at y.
    /// Off the ground (a slope's top at speed): the feet not set down at the start, the last pose's
    /// pelvis height carried up as well as down.
    bool air = false;
    double seconds = 0; ///< How long the roll takes; 0: as its pace and `Tuning::roll.t` have it.
};

/// @brief Starts a roll (resets `state`).
void rollStart(const Body& body, const Tuning& tuning, RollState& state, const RollStartInput& input);

/// @brief The roll's pose for this frame: joint parameters, a pinned leg's rotations from its inverse
/// kinematics, the turn (`spin`, `tilt`) and the root placing the body on the ground.
Pose roll(const Body& body, const Tuning& tuning, RollState& state, const RollInput& input);

} // namespace prkos::biped
