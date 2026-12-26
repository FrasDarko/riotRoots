/// @file
/// @brief Walking and running: the gait on the ground, frame by frame - starts, stops, turns, the walk-run
/// switch, the crouched walk, the arms by what the hands hold, the bat carried low at speed.
/// @details `gait` poses the body moving at speed `vx` with its collision box at (x, y) (the physics
/// position, the feet on the ground). The cycle advances with the distance travelled (phase += |dx| /
/// stride), not with time, so a planted foot stays where it landed whatever the speed does; each leg keeps
/// its own state - a stance ends at toe-off, a swing at contact - so a change of speed never turns a
/// planted foot into a swinging one. The legs follow measured joint angles (Moissenet et al. 2019 walking
/// regressions, Novacheck 1998 running), scaled so the stance covers the stride; the walk and the run are
/// two setups mixed within one step after a switch, which happens only at a contact (with hysteresis,
/// `Tuning::gait.switchUp`/`switchDown`). Footprints are predicted from the current speed every frame until
/// the foot lands (Johansen 2009); on uneven ground `GaitInput::ground` says where the ground is and the
/// footholds avoid edges, bumps and slopes steeper than `Tuning::gait.foothold.maxSlope`. The pelvis rides
/// on the support line between the feet, as low as the legs need to reach; running, it bounces as a
/// spring-mass runner. Every number comes from `Tuning::gait` (and `Tuning::crouch` for the crouched walk).
///
/// Units are the world's (game units of 4 cm, y down; speeds in units/s), joint angles in degrees; the
/// tables' speeds are m/s (25 units per metre). The caller keeps `GaitState` between frames and passes the
/// pose's `gripK` back as `GaitInput::gripK`; `gaitStart` begins a gait from standing feet or a landing.
///
/// @code
///   using namespace prkos::biped;
///   Body body(defaultBodySpec());
///   Tuning tuning;
///   GaitState state;                                  // kept between frames
///   std::array<prkos::math::Vec3, 2> ankles = ...;    // where the standing feet are (world)
///   GaitInput input{.x = x, .y = y, .vx = vx, .dtSeconds = 0, .cheat = Cheat{10, 20, 25}};
///   Pose pose = gaitStart(body, tuning, state, input, ankles, GaitLanding{.pose = lastPose, .stand = true});
///   // then every frame:
///   input = {.x = x, .y = y, .vx = vx, .dtSeconds = dt, .cheat = Cheat{10, 20, 25}, .gripK = pose.gripK};
///   pose = gait(body, tuning, state, input);
///   Solved her = solve(body, pose, {.cheat = input.cheat});
///   GaitCycle cycle = gaitCycle(body, tuning, 1.4);    // the walk at 1.4 m/s: its frequency, length, duty
/// @endcode
#pragma once

#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/bat.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/brake.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief A gait's stride at a speed. Prototype: `gaitParams(v, run)`'s `{ fs, L, duty, sf }`.
struct StrideParams {
    double strideHz = 0;   ///< Strides (two steps) per second (`fs`).
    double strideM = 0;    ///< The stride's length (`L`).
    double duty = 0;       ///< The measured stance share of the stride.
    double cadenceSpm = 0; ///< Steps per minute (`sf`).
};

/// @brief The stride at `speedMs` walking (`run` false: Bruderlin & Calvert's cadence, Moissenet's
/// stance share) or running (`Tuning::gait.run.freq`, `.duty`).
StrideParams gaitParams(const Tuning& tuning, double speedMs, bool run);

/// @brief The walking gait's cycle at a speed, as other motions ask for its rhythm (a climb where the
/// ground is nearly level). Prototype: `gaitCycle(rig, v)`'s `{ f, Lc, duty, armA, armMean, el, elAmp }`.
struct GaitCycle {
    double frequencyHz = 0; ///< Cycles (strides) per second.
    double lengthCm = 0;    ///< The stride's length.
    double duty = 0;       ///< The stance share of the walk's own setup: the legs' reach and the foot's roll.
    double armAmpDeg = 0;  ///< The arm's swing amplitude.
    double armMeanDeg = 0; ///< The arm's mean flexion.
    double elbowDeg = 0;   ///< The elbow's mean flexion.
    double elbowAmpDeg = 0; ///< The elbow's swing amplitude.
};

/// @brief The walk's cycle at `speedMs` (m/s, rounded to 0.02 and at least 0.05, as the prototype caches
/// it), upright.
GaitCycle gaitCycle(const Body& body, const Tuning& tuning, double speedMs);

/// @brief What `gait` reads each frame. Prototype: `gait(rig, st, inp)`'s `inp`.
struct GaitInput {
    double x = 0; ///< The collision box's bottom (world units): the feet on the ground there.
    double y = 0;
    double vx = 0;        ///< Horizontal speed (world units/s); its size sets the gait, its change the lean.
    double dtSeconds = 0; ///< Time since the last frame; 0 holds the springs and filters where they are.
    double yawDeg = 0;    ///< The way she faces: cos(yaw) >= 0 is toward +x.
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose the gait adds to (its upper body); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    double crouch = 0; ///< 0 upright ... 1 crouched (the walk's setup bent, `Tuning::crouch`).
    std::optional<Absorption> brake{}; ///< A stop's absorption (`brakeAt`) or a landing's (`landAt`).
    /// The top of the ground below x near a height; unset: flat at `y`.
    std::optional<GroundQuery> ground{};
    bool air = false; ///< Off the ground: the feet move with the body, the ground is not asked.
    /// The largest drop the physics steps down; a footprint past a deeper drop stays on her level (a
    /// ledge). Unset: no ledges.
    std::optional<double> stepDown{};
    /// The bat's grip share the last pose had (`Pose::gripK`, handed on across generators); unset: none.
    std::optional<double> gripK{};
    /// The picture's projection for aiming the bat (`Tuning::gait.batLow.aim`); unset: `batAim`'s default.
    std::optional<math::ObliqueProjection> projection{};
    double styleLevel = 0;     ///< 0..1, extra knee drive and arm swing, fading to zero at contact.
    bool changingPace = false; ///< A walk/run transition, with the cycle still driven by distance.
    /// How far a swinging foot stays off the ground in the middle of its way, cm: with 0 it may brush it.
    double swingOverCm = 0;
};

/// @brief Which point of a planted foot it turns about: the heel (the heel rocker), the ball, the toe tip.
enum class FootPivot { None, Heel, Ball, Tip };

/// @brief A place for a foot: the heel's x, the ground's y there and the foot's slope (deg, toes up +);
/// `shiftCm`: how far the search moved it from where it was asked for (none when not searched).
/// Prototype: `footholdAt`'s `{ x, y, slope, o }`.
struct Foothold {
    double x = 0;
    double y = 0;
    double slopeDeg = 0;
    std::optional<double> shiftCm{};
};

/// @brief One leg's state in the gait. Prototype: `st.feet.R` / `.L`.
struct GaitFoot {
    bool initialised = false;      ///< The first call has set the leg up (`f.stance != null`).
    bool stance = false;           ///< Planted (true) or swinging.
    bool landed = false;           ///< This frame's contact.
    std::optional<double> phase{}; ///< The leg's phase last frame, 0..1 (`f.p`).
    double liftPhase = 0;          ///< The phase at which its swing began (`f.pLo`).
    double swingU = 0;             ///< The swing's progress, 0..1 (`f.u`).
    double swingU0 = 0;            ///< Where the swing started, part way (a leg already forward; `f.u0`).
    math::Vec3 footprint{};        ///< The planted heel's place on the ground, stepped out sideways (`f.fp`).
    double slopeDeg = 0;           ///< The footprint's slope (`f.slope`).
    double extraDeg = 0;           ///< The heel's rise the ankle's limit or the push-off demands (`f.extra`).
    std::optional<math::Vec3> ankle{}; ///< The ankle's target this frame (world).
    double toeDeg = 0;                 ///< The toes' bend this frame (`f.toe`).
    FootPivot pivot = FootPivot::None; ///< What a planted foot turns about.
    /// The leg's angles from the vertical at its last stance frame: thigh, shank (`f.loAng`); the swing
    /// starts from them.
    std::optional<std::array<double, 2>> liftAngles{};
    std::optional<math::Vec3> liftWorld{};  ///< A start from standing: where the swing foot stands (`f.loW`).
    std::optional<math::Vec2> liftOffset{}; ///< Its offset from the angles' path, faded out (`f.loOff`).
    std::optional<double> nominalX{};       ///< The predicted footprint's unsearched heel x (`f.nomL`).
    std::optional<double> shiftX{};         ///< The search's shift, followed by a spring (`f.dxF`)...
    double shiftV = 0;                      ///< ... and its rate (`f.dxV`).
    std::optional<double> predictedY{};     ///< The predicted footprint's height, followed (`f.pyF`)...
    double predictedV = 0;                  ///< ... and its rate (`f.pyV`).
    std::optional<Foothold> predicted{};    ///< The next footprint as predicted this swing (`f.pred`).
    std::optional<double> relDeg{};         ///< The swing ankle's angle against the shank (`f.rel`).
    std::optional<double> relHeldDeg{};     ///< Last frame's, its rate limited (`f.relW`).
    std::optional<double> relLiftDeg{};     ///< The ankle's angle at the last stance frame (`f.relLo`).
    double toeLiftDeg = 0;                  ///< The toes' bend at the last stance frame (`f.toeLo`).
};

/// @brief What a gait frame ran with. Prototype: `st.params`.
struct GaitParams {
    double speedMs = 0;
    bool run = false;       ///< The mix is mostly the run's.
    double runK = 0;        ///< The walk / run mix, 0 walk ... 1 run.
    double strideHz = 0;    ///< `fs`
    double strideM = 0;     ///< `L`
    double duty = 0;        ///< The setup's stance share.
    double cadenceSpm = 0;  ///< `sf`
    double leanDeg = 0;     ///< The trunk's lean (a stop's absorption included).
    double kAng = 0;        ///< The stance angles' scale that makes the stance cover the stride.
    double aheadUnits = 0;  ///< The ankle's place ahead of the hip at contact.
    double strideUnits = 0; ///< The stride in world units (`Lu`).
};

/// @brief What `gait` keeps between frames. Prototype: `st`. Reset it (or call `gaitStart`) to start over.
struct GaitState {
    std::optional<double> runK{};            ///< The walk / run mix; set on the first call from the speed.
    double runTarget = 0;                    ///< The mode it heads for, 0 or 1 (`st.runT`).
    std::optional<double> x{};               ///< Last frame's x.
    double phase = 0;                        ///< The cycle's phase, 0..1: the right leg's.
    std::optional<double> vx{};              ///< Last frame's speed.
    double accel = 0;                        ///< The filtered acceleration (units/s^2, `st.acc`).
    std::optional<double> lean{};            ///< The trunk's lean, followed by a spring (deg)...
    double leanV = 0;                        ///< ... and its rate.
    std::optional<double> groundY{};         ///< The reference ground: y when last on the ground (`st.gY`).
    std::array<GaitFoot, 2> feet{};          ///< By side.
    std::optional<math::Vec2> lastSupport{}; ///< The last planted foot's support point (`st.lastA`).
    std::optional<double> supportY{};        ///< The support level, followed by a spring (`st.gW`)...
    double supportV = 0;                     ///< ... and its rate (`st.gWv`).
    std::optional<double> lastHip{};         ///< Last frame's hip height over the ground (`st.lastHip`).
    std::optional<double> hipDiff{}; ///< Uneven ground's change of the hip height, followed (`st.dH`)...
    double hipDiffV = 0;             ///< ... and its rate.
    int hipKey = 0; ///< Which legs held the hip last frame: bit 0 right, bit 1 left (`st.hwKey`).
    std::optional<double> hipRaw{}; ///< The hip height they gave (`st.hwRaw`)...
    double hipRawV = 0;             ///< ... and its rate.
    double hipOff = 0;              ///< A leg let go: the drop it leaves, sprung back to 0 (`st.hwOff`)...
    double hipOffV = 0;             ///< ... and its rate.
    double downhill = 0;            ///< How much of a way downhill it is, 0..1, followed...
    double downhillV = 0;           ///< ... and its rate.
    std::optional<double> lowerF{}; ///< How far the pelvis is lowered to reach, followed (`st.lowF`)...
    double lowerV = 0;              ///< ... and its rate.
    double lowered = 0;             ///< How far it was lowered this frame (world units).
    /// A start from a drawn pose: the pelvis's joint parameters it came from, blended into the gait's over
    /// `Tuning::gait.pelvisIn` (`st.pelFrom`), and the time since (`st.pelT`).
    std::optional<rig::JointParams> pelvisFrom{};
    double pelvisSeconds = 0;
    std::optional<double> batLow{}; ///< The bat's low carry, 0..1, followed (`st.batLow`).
    BatAimState batAim{};           ///< The bat's aim (`Tuning::gait.batLow.aim`).
    GaitParams params{};            ///< What the last frame ran with.
};

/// @brief The gait's pose for this frame: joint parameters (the upper body on `base`), the legs' rotations
/// (thigh, shank, foot and toes, by IK), the root and the bat's grip (`gripK`, kept off the head).
Pose gait(const Body& body, const Tuning& tuning, GaitState& state, const GaitInput& input);

/// @brief How a gait begins on feet that are already somewhere. Prototype: `gaitStart`'s `land`.
struct GaitLanding {
    Pose pose{}; ///< The pose drawn last (the landing's, the standing one).
    /// The same where it is no `Pose`: the leg in the air goes on from it, the pelvis is the gait's own.
    /// Borrowed for the call.
    const Solved* drawn = nullptr;
    /// A start from standing: the foot behind lifts off from where it stands (`land.stand`); the other
    /// fields are not read.
    bool stand = false;
    /// The foot that lands (whichever is ahead in the air pose); unset: the one ahead of the other.
    std::optional<Side> foot{};
    std::optional<double> at{}; ///< How far into its stance it lands, 0..1; unset: at 3 % of the cycle.
    double swingU = 0;          ///< How far the other leg's swing is done.
    /// The foot standing in the last pose (off a climb): the stance goes on from where its ankle is.
    std::optional<Side> planted{};
    std::optional<double> phase{}; ///< The cycle's phase handed over; then `swing` says which feet swing.
    std::array<std::optional<double>, 2> swing{}; ///< By side: a foot in the air and its swing's share done.
};

/// @brief Starts the gait (resets `state`) on feet standing at `ankles` (world, by side): both planted -
/// the one behind lifts off first - or, with `land`, out of a landing or a drawn pose. Returns the first
/// frame's pose (dt 0).
Pose gaitStart(const Body& body, const Tuning& tuning, GaitState& state, const GaitInput& input,
               const std::array<math::Vec3, 2>& ankles,
               const std::optional<GaitLanding>& land = std::nullopt);

} // namespace prkos::biped
