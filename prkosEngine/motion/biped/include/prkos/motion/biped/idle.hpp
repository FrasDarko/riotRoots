/// @file
/// @brief Quiet standing: breathing, sway and weight shifts on planted feet, upright or crouched.
/// @details `idle` poses the body standing at (x, y) - the physics position, the feet on the ground -
/// each frame. The feet stay planted: their ankles are anchored where the standing template puts them (or
/// where the caller says, after walking) and the legs reach them by two-bone IK, so the pelvis can sway
/// and shift its weight while the soles stay on the ground (all of it from `Tuning::idle`):
///
/// - breathing: the chest's sections grow (`Pose::breath`), the clavicles rise, the chest extends a
///   little and the neck keeps the gaze level; rate and depth follow `exertion`;
/// - antero-posterior sway: the body leans about the ankles as an inverted pendulum (ankle strategy,
///   Winter 1995);
/// - weight shifts: the pelvis moves over the loaded leg and drops on the unloaded side (Winter 1995;
///   shifts at intervals, Duarte & Zatsiorsky 1999); the unloaded knee bends by itself through the IK, the
///   spine bends back so the head stays over the feet;
/// - a stop's absorption (`brake`, from `brakeAt`): the pelvis lower and behind the feet, the trunk back;
/// - crouched (`crouch` > 0, `Tuning::crouch`): the trunk leaned, the arms hanging from it, the pelvis
///   lower and moved until the centre of mass is where it is upright over the same feet; the heels rise
///   past the ankle's limit, the foot turning about its ball.
///
/// Units are the world's (game units of 4 cm, y down); joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   Body body(defaultBodySpec());
///   Tuning tuning;
///   IdleState state;                                  // kept between frames
///   IdleInput input{.timeSeconds = t, .x = 120, .y = 300, .cheat = Cheat{10, 20, 25}};
///   Pose pose = idle(body, tuning, state, input);
///   Solved her = solve(body, pose, {.cheat = input.cheat});
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/brake.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief A foot still stepping to its place: from `from` (world ankle) to its anchor in `durationSeconds`,
/// `tSeconds` of it done, lifted 6 cm at its middle.
struct IdleSettle {
    math::Vec3 from{};
    double tSeconds = 0;
    double durationSeconds = 0;
};

/// @brief What `idle` stands by. Prototype: `idle(rig, t, opts)`'s `t` and `opts`.
struct IdleInput {
    double timeSeconds = 0; ///< The clock the breathing, the sway and the shifts run on.
    /// Joint parameters of the standing pose; unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    double yawDeg = 0;
    double x = 0; ///< The physics position: the feet on the ground there.
    double y = 0;
    double exertion = 0; ///< 0 rested ... 1 right after a sprint (`Tuning::idle.recovery`).
    double amp = 1;      ///< Scales the idle motion, 0..1 (fading it out as she starts to move).
    std::optional<Cheat> cheat{};
    bool rhythm = true; ///< The clavicles follow the arms (`SolveOptions::rhythm`).
    double seed = 1;    ///< Varies the sway and the shifts; 0 counts as 1.
    double crouch = 0;  ///< 0 upright ... 1 crouched (the caller's, eased).
    /// The ankles' places in the world (after walking: where they are); unset: the standing template's.
    std::array<std::optional<math::Vec3>, 2> anchors{};
    std::array<std::optional<IdleSettle>, 2> settle{}; ///< By side; a foot stepping to its anchor.
    std::optional<Absorption> brake{};                 ///< A stop's absorption (`brakeAt`).
};

/// @brief What `idle` keeps between frames. Prototype: `opts.state`.
struct IdleState {
    double phase = 0;                 ///< The breath's phase, 0..1.
    std::optional<double> lastTime{}; ///< The last call's time (`st.t`).
    std::array<double, 2>
        heelDeg{};          ///< By side: the heel's rise about the ball, kept and corrected once a call.
    double crouchShift = 0; ///< The crouch's balance shift along the facing (world units, `st.crouchB`).
};

/// @brief The standing pose for this frame: joint parameters, the legs' rotations (thigh, shank, foot by IK),
/// the root and the breath. Solve it with the same cheat and rhythm.
Pose idle(const Body& body, const Tuning& tuning, IdleState& state, const IdleInput& input);

/// @brief The load on the legs at time t: a step function between `shift.levels`, switching once per
/// `shift.interval` at a hashed moment, smoothly over `shift.duration`. -0.8: 90/10 on the left leg.
/// Prototype: `weight(t, P, seed)`.
double idleWeight(const Tuning::Idle::Shift& shift, double tSeconds, double seed);

} // namespace prkos::biped
