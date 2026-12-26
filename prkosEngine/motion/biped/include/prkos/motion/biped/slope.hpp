/// @file
/// @brief Climbing steep ground on hands and feet: one generator for any slope, from the walk at its foot to
/// the walk over its top.
/// @details `slope` poses the body on ground between a gentle rise and a wall. Every value is a smooth
/// function of the slope's angle, so there is no switch of generators and no jerk where a slope starts or
/// ends. The pelvis rides on the surface smoothed by a Gaussian (`Tuning::slope.sigma`) at a height that
/// falls as the slope steepens; the legs climb in a cycle whose length and stance share follow the speed
/// (Flash & Hogan's minimum-jerk path for each foot, lifted off the slope by a bell and kept above the
/// ground), each stance placed in the leg's room (what the hip, the knee and the ankle allow), and a foot
/// that the body has climbed away from lets go before the leg would drag it. On the steepest ground the
/// right hand stabs the bat's knob into the slope like a dagger, an empty left hand lays its palm on it, and
/// a left hand that holds nothing is held out for balance. The climb starts from the last pose
/// (`slopeStart`): the trunk, the pelvis and the arms are carried in over `Tuning::slope.enterT`, the pelvis
/// waits for the slope's own place when it comes in ahead of or above it, and the feet go on from where they
/// were - a gait's phase and stances included. By the angle under the body the climb is the walk's (0) or its
/// own (1): `SlopeResult::climbShare` says how far, so the physics can run the walk's rhythm at a slope's
/// foot and its top.
///
/// The physics' climb cycle (`SlopeCycle`) is what the limbs keep time with: the phase runs on in time and
/// the body's speed follows the limbs; without it the phase follows the distance and the body covers the
/// cycle evenly. The surface is a `GroundQuery` that answers with the surface's height at x (any height
/// near `yNear`; none where there is none).
///
/// Units are the world's (game units of 4 cm, y down; speeds in units/s except where a name says m/s),
/// joint angles in degrees. `biped` does not depend on the platformer: the caller passes what the physics
/// knows (`SlopeCycle`) and hands on what the pose found (`SlopeResult`).
///
/// @code
///   using namespace prkos::biped;
///   SlopeState state;                                        // kept while she climbs
///   slopeStart(body, tuning, state,
///              SlopeStartInput{.previous = SlopeBefore{lastPose, lastX, lastY}, .beforeThat = ..., .gait =
///              &gait,
///                              .speedMs = speed, .cheat = cheat});
///   // the limbs' phase goes on from the gait's: state.phase
///   // every frame:
///   auto surface = [&](double x, double yNear) -> std::optional<double> { return level.surfaceAt(x, yNear);
///   }; SlopeResult found = slope(body, tuning, state,
///                             SlopeInput{.x = x, .y = y, .side = +1, .surface = surface, .dtSeconds = dt,
///                                        .cheat = cheat, .cycle = cycle});
///   Pose pose = found.pose;
///   // state.feet for the next generator
/// @endcode
#pragma once

#include "prkos/math/oblique.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/gait.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>
#include <unordered_map>

namespace prkos::biped {

/// @brief The physics' climb rhythm for one frame: where in its cycle the limbs are and how the body's
/// distance is shared over the cycle. Prototype: the playground's `cyc`.
/// @details The callables are borrowed (`FunctionRef`): they must outlive the call of `slope`.
struct SlopeCycle {
    double phase = 0;       ///< The cycle's phase, 0..1 (`phi`).
    double lengthCm = 0;    ///< Slope covered by one cycle, cm (`Lc`).
    double frequencyHz = 0; ///< Cycles a second (`f`).
    double speedMs = 0;     ///< The base speed along the slope, m/s (`v`).
    double duty = 0;        ///< The share of its cycle a foot stands.
    /// The share of the cycle's length the body covers over `span` of phase from `from`: `ahead(from, span)`.
    FunctionRef<double(double from, double span)> ahead;
    /// The phase (0..1) by which the body has covered `share` of the cycle's length from phase 0.
    FunctionRef<double(double share)> phaseAt;
    /// The trunk's push at a phase, -1..1 (scaled by the climb's share); unset: a cosine of the step.
    std::optional<FunctionRef<double(double phase)>> push{};
};

/// @brief What `slope` reads each frame. Prototype: `slope(rig, st, inp)`'s `inp`.
struct SlopeInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double side = 1; ///< +1: up to the right (+x), -1: up to the left. 0 counts as +1.
    /// The surface's height at x near a height (the true surface for the feet; the body is placed on its
    /// Gaussian smoothing, which is sampled every 1/8 unit); none where there is none.
    std::optional<GroundQuery> surface{};
    double dtSeconds = 0; ///< Time since the last frame; 0 holds the springs and filters where they are.
    double yawDeg = 0;
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose the climb adds to; unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    /// The picture's projection, to keep what the hands hold off the face (`shearX` and `shearY` only);
    /// unset: {0, 0.4}.
    std::optional<math::ObliqueProjection> projection{};
    std::optional<double> gripK{}; ///< The bat's grip share the last pose had (`Pose::gripK`); unset: none.
    std::optional<SlopeCycle> cycle{};
    /// The ground's angle under her, positive up to `side`, as the physics averages it: chips of rough rock
    /// do not rock the trunk. Unset: the angle of the smoothed surface at x.
    std::optional<double> angleDeg{};
    double styleLevel = 0; ///< 0..1, upper-body drive on the push to the next hold.
    /// Her hips stay over the box's middle (`Tuning::Slope::InBox`), and a run up the steepest stays a run.
    bool inBox = false;
};

/// @brief The last pose a climb starts from. Prototype: `slopeStart`'s `prevPose`, `prevX`, `prevY`.
struct SlopeBefore {
    Pose pose{};
    double x = 0; ///< The collision box's bottom when it was drawn.
    double y = 0;
};

/// @brief The pose before that, for the feet's and the pelvis's speeds. Prototype: `prev2`.
struct SlopeFrameBefore {
    Pose pose{};
    double dtSeconds = 0; ///< The time between it and `SlopeBefore::pose`.
};

/// @brief What `slopeStart` starts from. Prototype: `slopeStart(rig, st, inp)`'s `inp`.
struct SlopeStartInput {
    std::optional<SlopeBefore>
        previous{}; ///< Without it the climb starts on the slope, standing below the hips.
    std::optional<SlopeFrameBefore> beforeThat{};
    const GaitState* gait = nullptr; ///< The gait it comes from: its phase and stances go on. Borrowed.
    std::optional<double>
        speedMs{}; ///< The speed she comes with, m/s: the cycle's length from the first frame.
    std::optional<Cheat> cheat{};
};

/// @brief One foot's state in the climb. Prototype: `st.f.R` / `st.f.L`.
struct SlopeFoot {
    bool stance = true;                       ///< Planted (the shoe tip at `tip`) or moving.
    math::Vec3 tip{};                         ///< The planted shoe tip, world.
    double pitch = 0;                         ///< The foot's pitch (deg, toes up, world) when planted.
    std::optional<double> phase{};            ///< The leg's phase last frame (`p`).
    std::optional<math::Vec3> from{};         ///< The move's start: the shoe tip then (`T0`).
    std::optional<double> fromPitch{};        ///< ... and its pitch (`P0`).
    std::optional<math::Vec3> fromVelocity{}; ///< ... and the tip's speed (`V0`, world units/s).
    double u = 0;                             ///< The move's progress, 0..1.
    std::optional<double> liftPhase{};        ///< The phase at which it left (`pLo`).
    bool wrapped = false;                     ///< The phase has wrapped since it left.
    bool early = false; ///< Landed early in the cycle: not let go before the phase wraps.
    bool entry = false; ///< A move taken over from the last generator.
    bool joins =
        false; ///< And it goes on in the swing it would be in had the last step been one up this slope.
    std::optional<math::Vec3> kneeDirection{}; ///< The knee's direction last frame (`kDir`).
    double toeDeg = 0; ///< The toes' bend at the start (`toe0`), straightened over `toeT`.
    std::optional<math::Vec3> ankleAtStart{}; ///< The drawn ankle at the start (`ank0`).
    std::optional<math::Vec3> ankleOffset{};  ///< Its difference to the ankle the foot's tip gives (`aOff`).
    struct Aim {
        double x = 0;
        double vx = 0;
        double pitch = 0;
        double vPitch = 0;
        std::optional<double> y{};
        double vy = 0;
    };
    std::optional<Aim> aim{};       ///< Where the move is heading, followed by springs.
    math::Vec3 to{};                ///< The move's end (`T1`)...
    double toPitch = 0;             ///< ... and its pitch (`P1`).
    bool hasTo = false;             ///< `to` is set.
    std::optional<double> waited{}; ///< How long the end has waited for the leg (`wait`).
    std::optional<double>
        shortCm{}; ///< How far the drawn shoe tip was off its path last frame (`short`), world units.
    std::optional<double>
        drawnU{}; ///< The progress as drawn (`uE`): the move waits where the leg cannot go on.
    std::optional<double> drawnU0{}; ///< Last frame's (`uE0`).
    bool drawnUCleared =
        false; ///< `drawnU` was cleared by a landing (the prototype's `null`, not `undefined`).
    std::optional<math::Vec3> holdOffset{}; ///< Out of a wait: the offset from the path, sprung away.
    math::Vec3 holdOffsetV{};
    double holdOffsetPitch = 0;
    double holdOffsetPitchV = 0;
    struct Hold {
        math::Vec3 tip{};
        double pitch = 0;
    };
    std::optional<Hold> hold{};   ///< Where it waited.
    std::optional<double> solo{}; ///< The share of the weight this foot alone holds, followed.
};

/// @brief An elbow's turn-out kept between frames (`armToWrist`'s memo). Prototype: `st.elbow.R`,
/// `st.elbow.L`.
struct SlopeElbow {
    std::optional<double> turnOut{};       ///< The ladder's value in use (`k`).
    bool free = false;                     ///< The hand is moving: a lower value may be taken.
    std::optional<math::Vec3> direction{}; ///< Left only: the elbow from the shoulder, last frame (`e`).
};

/// @brief One hand's steps on the slope: the knob's (right) or the palm's (empty left). Prototype: `st.hand`,
/// `st.palm`.
struct SlopeHand {
    bool stance = false;
    std::optional<double> phase{};
    std::optional<double> liftPhase{};
    double u = 0;
    math::Vec3 from{};
    bool wrapped = false;
    struct Aim {
        math::Vec3 p{};
        math::Vec3 v{};
    };
    std::optional<Aim> aim{};
    math::Vec3 contact{}; ///< Where it is (`c`).
    math::Vec3 knob{};    ///< The right hand's: the knob's place.
    math::Vec3 knobDug{}; ///< ... dug into the slope as far as the stab is (`knobT`).
};

/// @brief The pelvis waiting for the slope's own place, from the entry. Prototype: `st.wait`.
struct SlopeWait {
    math::Vec3 from{};                              ///< The last pose's pelvis (`p0`).
    math::Vec3 bob{};                               ///< The slope's bob then (`b0`).
    math::Vec3 velocity{};                          ///< The pelvis's speed (`v0`).
    bool along = false;                             ///< Waiting on the slope's axis (`ax`).
    bool up = false;                                ///< Waiting in height (`ay`).
    double seconds = 0;                             ///< (`t`)
    std::optional<std::array<double, 2>> carried{}; ///< The excess carried away over the entry (`res`).
    bool carriedDrop = false;                       ///< (`resD`)
    double drop = 0; ///< Lowered at the rate a swing near its end lacks to its hold.
};

/// @brief The last pose the climb is entered from. Prototype: `st.from`.
struct SlopeFrom {
    std::array<math::Quat, 14> rotation{};     ///< By `Tuning::slopeIds`.
    std::array<rig::JointParams, 14> joints{}; ///< ... and the joint parameters.
    math::Vec3 offset{};                       ///< The pelvis from the box.
    math::Vec3 velocity{};                     ///< The pelvis's speed (units/s).
    double approachMs = 0;                     ///< Incoming gait speed before the climb took over (m/s).
};

/// @brief A foot as the last pose had it. Prototype: `st.feet0`.
struct SlopeFootBefore {
    math::Vec3 tip{};
    double pitch = 0;
    math::Vec3 velocity{};
    bool stance = true;
    math::Vec3 kneeDirection{};
    double toeDeg = 0;
    math::Vec3 ankle{};
};

/// @brief The leg's room along the slope, cm from the point under the box: the lowest and the highest place a
/// planted shoe tip can be. Prototype: `st.room`.
struct SlopeRoom {
    double lo = 0;
    double hi = 0;
};

/// @brief What the last frame ran with. Prototype: `st.params`.
struct SlopeParams {
    double angleDeg = 0; ///< The ground's angle under the body, -20..80 (`ang`).
    double speedMs = 0;
    double phase = 0;
    double duty = 0;
    double lengthCm = 0;
    double climbShare = 0; ///< `kA`.
    double hipCm = 0;      ///< The pelvis off the surface (`h`).
    double liftCm = 0;     ///< What the knees needed (`lift`).
    double enter = 0;      ///< How far the entry is done, 0..1 (`kE`).
    std::optional<SlopeRoom> room{};
};

/// @brief What `slope` keeps between frames. Prototype: `st`. `slopeStart` resets it.
struct SlopeState {
    double seconds = 0;                                      ///< Since the start (`t`).
    std::array<WristAngles, rig::maxAttachments> propKept{}; ///< What the hands hold, kept clear (`st.prop`).
    std::optional<SlopeFrom> from{};
    std::optional<std::array<SlopeFootBefore, 2>> feetBefore{}; ///< By side.
    std::optional<double> speedMs{}; ///< The body's speed along the slope, m/s, followed (`v`).
    double phase = 0;                ///< The limbs' phase, 0..1 (`phi`): a gait's, handed over, at the start.
    std::optional<math::Vec3> lastOnSurface{}; ///< The point on the smoothed surface under the box (`B0`).
    double climbShare = 0;                     ///< `kA`.
    double groundAngleDeg = 0;                 ///< `aP`: the angle under the body, 0 at least.
    double lift = 0;  ///< The pelvis lifted while a knee is in the slope, followed...
    double liftV = 0; ///< ... and its rate.
    std::optional<math::Vec3> carry{};
    bool entered = false;
    std::optional<SlopeWait> wait{};
    std::array<SlopeFoot, 2> feetState{}; ///< By side (`f`).
    bool feetPlaced = false;
    std::optional<SlopeRoom> room{};
    std::optional<double> drop{};
    std::optional<double> armShare{}; ///< `kArm`, followed...
    double armShareV = 0;
    std::optional<bool> stabOn{};
    std::optional<double> stabShare{}; ///< `kStab`, followed...
    double stabShareV = 0;
    std::optional<SlopeHand> knob{}; ///< The right hand's steps.
    std::optional<SlopeHand> palm{}; ///< The empty left hand's steps.
    double latDeg = 0;               ///< The spine's side bend this frame.
    std::optional<math::Vec3> stabOffset{};
    std::optional<WristAngles> batAngles{};
    SlopeElbow rightElbow{};               ///< The right elbow's turn-out, kept (`st.elbow.R`).
    std::optional<SlopeElbow> leftElbow{}; ///< The left's (`st.elbow.L`); made with the palm's first arm.
    struct Carry {
        math::Vec3 x{};
        math::Vec3 v{};
    };
    std::optional<Carry> leftCarry{};
    std::optional<WristAngles> palmAngles{};
    /// The arms' bones as last drawn, rate limited: upper arm, forearm, hand of the right arm, then the left.
    std::array<std::optional<math::Quat>, 6> armRotations{};
    bool armsActive = false;
    /// The feet's world ankles after the pose, for the next generator (`st.feet`).
    std::array<math::Vec3, 2> feet{};
    SlopeParams params{};
};

/// @brief What the pose found, for the caller to pass on to the physics.
struct SlopeResult {
    Pose pose{};
    /// How much of a climb the pose is, 0 (the walk, where the ground under her is nearly level) to 1
    /// (`kA`).
    double climbShare = 0;
    double groundAngleDeg = 0; ///< The angle of the ground under the body (`aP`).
    /// The leg's room on the slope (its highest place minus its lowest), cm; unset before the first search.
    std::optional<double> legRoomCm{};
    std::array<math::Vec3, 2> ankles{}; ///< The feet's world ankles, by side.
};

/// @brief Starts a climb from the last pose (resets `state`): the trunk, the pelvis and the arms are carried
/// in from it, the feet go on from where they were, a gait's phase and stances go on. Prototype:
/// `slopeStart`.
void slopeStart(const Body& body, const Tuning& tuning, SlopeState& state, const SlopeStartInput& input);

/// @brief The climbing pose for this frame. Prototype: `slope`.
SlopeResult slope(const Body& body, const Tuning& tuning, SlopeState& state, const SlopeInput& input);

} // namespace prkos::biped
