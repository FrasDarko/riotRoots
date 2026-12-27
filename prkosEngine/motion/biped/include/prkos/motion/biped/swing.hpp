/// @file
/// @brief The swing: whatever is held in the right hand swung through a plane, an overlay on whatever pose
/// the body has - hold, charge, strike, contact, follow-through, recovery.
/// @details The generators (idle, gait, air) move the body; this layer swings the held thing on top of
/// their pose - after the style layer, whose springs (4-7 Hz) would drag a 0.2 s swing behind them. It owns
/// the trunk's turn, the arms, the head's aim and, on the ground, the pelvis's turn (the legs reach the
/// planted feet or the standing stride by IK). Its weight `w` fades it in and out. The thing is the
/// attachment of the right hand (`Body::heldIndex(Side::Right)`); the numbers are the bat's (a batter's,
/// measured), so a lighter or heavier thing swings the same.
///
/// **The swing plane.** The aim is an angle in the picture's plane (deg, + up, from the facing). At
/// contact the thing sweeps through a plane that contains the aim, pointing along it: what the sweep
/// crosses there is what it hits (the game's convention; a projectile's way out is the aim's). For aims
/// near forward the plane is about her vertical axis, as a batter swings, tilted down toward the contact
/// as the batter's is (5-18 deg below the horizontal, Milanovich & Nesbit 2014 [M]); for aims up or down it
/// turns into the picture's plane - an overhead swing, back, up, front, down, as a serve or a smash (`psi`,
/// the plane's turn from the horizontal family [D]). In the plane's frame the hands are at angle `a` from
/// the aim, radius `r` (cm from the shoulders' midpoint) and elevation `e` above the plane (minus
/// `SwingTuning::drop`: the hands' plane is steeper than the bat's, 16-24 deg against 5-18, M&N [M]); the
/// thing at angle `b` and elevation `eb`.
///
/// **The charge.** Held, the swing winds up: `c` rises over `SwingTuning::charge` s; the load deepens with it
/// (the backswing, the trunk's coil - the X-factor -, the weight back), and above a charge of 0.3-0.55 the
/// empty left hand joins the right on the handle: a weak swing is one-handed and the arm drives it, a strong
/// one two-handed and the trunk drives it (Genevois et al. 2015: one-handed backhands turn the shoulders
/// 30-59 deg and the hips 19-33 from the backswing to contact, two-handed ones 71-85 and 43-59 [M]).
/// Released (or, in mode `Jump`, at full charge by itself) the strike runs from the load to contact and on
/// through the follow-through; then the weight fades out over `SwingTuning::recover` s.
///
/// **The strike** follows the kinematic sequence, proximal to distal (Putnam 1993 [S]): the pelvis turns
/// first, the chest after, the hands and the thing last, fastest at contact. The hands slow down before
/// contact as the wrists release it: their speed peaks 74 ms before contact (6.2 m/s) and is 3.6 m/s at it
/// (M&N [M]); the bat's swing velocity peaks at contact, 29.6 rad/s, the centre of percussion at 19.7 m/s
/// (M&N, women college players [M]). From the strike's start to contact: 0.16 s for elite batters (Hubbard
/// & Seng 1954 [S]); here it follows from the arc and the speed at contact (`SwingTuning::wC`), within
/// 0.1-0.3 s [D].
///
/// **What a game calls each frame**, after the generator and the style layer and before `solve`:
/// `swingUpdate` with the keys' state (it returns the events), then `swingPose` on the pose the generator
/// made (`SwingPoseInput::dtSeconds` the same frame time), then `look` if the head follows a target. The
/// game keeps one `SwingState` (and a `LookState`); the swing's own state machine, its arms' last solution
/// and the body's frame for the plan are all in it. A hit is found from the events (`Contact` once, with the
/// fraction `f` of the frame at which the thing passed its contact; the hitting part of the strike is
/// `swingActive`) and the solved pose's `swingBat`: sweep its `hit0 .. tip` segment (or `cop`) from the last
/// frame to this one against what can be hit. To know the strike before it happens (a projectile to meet)
/// `swingReleasePlan` gives the state a release would start and `swingPlanBat` the thing's barrel at any time
/// into it.
///
/// Units are the world's (game units of 4 cm, y down), angles in degrees, times in seconds.
///
/// @code
///   using namespace prkos::biped;
///   SwingTuning swing;  SwingState state;                       // kept between frames
///   SwingInput keys{.held = pressed, .aim = aimDeg, .allowed = onGroundOrAir};
///   for (const SwingEvent& e : swingUpdate(swing, state, keys, dt)) {
///       if (e.kind == SwingEvent::Kind::Contact) { /* the hit's moment: e.f of the frame ago */ }
///   }
///   pose = swingPose(body, tuning, swing, state, pose, {.solve = options, .air = inAir, .dtSeconds = dt});
///   Solved her = solve(body, pose, options);
///   if (auto bat = swingBat(body, swing, her); bat && swingActive(state)) { /* sweep bat->hit0 .. bat->tip
///   */ }
/// @endcode
#pragma once
#include "prkos/math/oblique.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/swingTuning.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief What the swing's state machine is in.
enum class SwingPhase { Off, Wind, Strike };

/// @brief A swing's event. Prototype: `{ kind, c, two, f }`.
struct SwingEvent {
    enum class Kind {
        Strike,  ///< The release: the strike starts from the load.
        Contact, ///< The thing passes its contact.
        End,     ///< The strike is over, or (`cut`) cut off because the body can no longer swing.
    };
    Kind kind = Kind::End;
    double c = 0;     ///< The charge (Strike, Contact).
    bool two = false; ///< Two-handed (Strike, Contact).
    double f = 0;     ///< Contact: where between the last frame and this one it passed its contact, 0..1.
    bool cut = false; ///< End: cut off.
};

/// @brief The events of one `swingUpdate` (at most three: a cut-off end, a strike or a contact and an end).
struct SwingEvents {
    std::array<SwingEvent, 3> items{};
    int count = 0;

    const SwingEvent* begin() const {
        return items.data();
    }
    const SwingEvent* end() const {
        return items.data() + count;
    }
    void add(const SwingEvent& e) {
        items[static_cast<std::size_t>(count++)] = e;
    }
};

/// @brief A swing on the caller's own clock: a game whose rules count fixed steps says how far the swing is,
/// and the state machine follows instead of timing it itself.
struct SwingCue {
    int number = 0;               ///< Which strike it is: a new one starts from wherever the bat is.
    bool striking = false;        ///< From the strike's start to its end.
    double seconds = 0;           ///< Into the strike.
    double loadSeconds = 0;       ///< So long of it she only gets ready: the bat stays at its load.
    double contactSeconds = 0.07; ///< When the thing passes its contact.
    double endSeconds = 0.27;     ///< When the strike is over; the follow-through lasts until then.
};

/// @brief What the swing's state machine reads each frame. Prototype: `update`'s `inp`.
struct SwingInput {
    bool held = false; ///< The key is down.
    double aim = 0;    ///< The keys' aim (deg).
    /// A generator that can swing is running (idle, gait, air); a swing is cut off when it is not.
    bool allowed = false;
    std::optional<SwingTuning::Mode> mode{}; ///< Unset: `SwingTuning::mode`.
    double chargeSeconds = 0;                ///< To a full charge; 0: `SwingTuning::charge` (at least 0.05).
    double speed = 0; ///< The strike's tempo (x); 0: `SwingTuning::speed` (at least 0.2).
    /// s the strike a release starts waits at its load first: the caller's timing (up to `waitSeconds`).
    double delaySeconds = 0;
    std::optional<double> waitSeconds{}; ///< The most `delaySeconds` counts; unset: `SwingTuning::wait`.
    double setupSeconds = 0; ///< Time for a preparatory step or turn, in addition to the pitch wait.
    /// The caller's clock; with it only `aim` and `allowed` are read of the rest.
    std::optional<SwingCue> cue{};
};

/// @brief A strike: its keys (from the load `L`, to contact `C`, to the finish `F`), its times and speed
/// laws. Prototype: what `strikePlan` returns, and the fields of the state `update` keeps for the strike.
struct StrikePlan {
    SwingQuantities L{};
    SwingQuantities C{};
    SwingQuantities F{};
    bool two = false; ///< One or two hands.
    double cS = 0;    ///< The charge.
    double frame = 0; ///< The aim the strike is in (deg).
    double mB = 0;    ///< The bat's speed at contact against its mean arc speed.
    double D = 0;     ///< s the strike waits at its load first.
    double Tc = 0;    ///< s from the load to contact.
    double Tf0 = 0;   ///< s the follow-through would take (before it is limited by the arc).
    double Tf = 0;    ///< s the follow-through takes.
    double sB = 0;    ///< The thing's slope entering the follow-through (the speed law's).
    double sA = 0;    ///< The hands'.
};

/// @brief The swing plane (model frame): the aim `a`, the way the sweep goes on `w`, `n` = a x w.
/// Prototype: `planeOf`.
struct SwingPlane {
    math::Vec3 a{};
    math::Vec3 w{};
    math::Vec3 n{};
    double psi = 0; ///< deg: the plane's turn from the horizontal family.
    double th = 0;  ///< The aim (deg).
};

/// @brief The body's frame the swing is built on: the shoulders' midpoint, the root's turn, the scale and
/// the weight's share. Prototype: `st.diag.fr`.
struct SwingFrame {
    math::Vec3 C0{};   ///< The shoulders' midpoint without the weight's shift.
    math::Quat Rh{};   ///< The body's world rotation.
    double S = 0.25;   ///< World units per cm.
    double standK = 1; ///< The weight's share: 1 standing, 0 in the air or moving.
    math::Vec3 v{};    ///< Its velocity (world units/s) for `swingPlanBat`.
};

/// @brief What the last `swingPose` drew. Prototype: `st.diag`.
struct SwingDrawn {
    math::Vec3 G{};             ///< The right hand's grip point (world).
    math::Vec3 d{};             ///< The thing's direction (world).
    math::Vec3 C{};             ///< The shoulders' midpoint, shifted.
    double vR = 0;              ///< The right arm's excess over the joints' ranges (deg).
    std::optional<double> vL{}; ///< The left arm's, when it holds the handle.
    SwingPlane P{};
};

/// @brief An arm's roll about the handle and elbow swivel (deg). Prototype: `{ phi, sig }`.
struct SwingArmAngles {
    double phi = 0;
    double sig = 0;
};

/// @brief The arms' last solution, kept so the next search starts from it. Prototype: `st.prev`.
struct SwingArmMemory {
    std::optional<SwingArmAngles> R{};
    std::optional<SwingArmAngles> L{};
    std::optional<math::Vec3> G{}; ///< The grip point from the shoulders' midpoint.
    math::Vec3 d{};                ///< The direction.
};

/// @brief What the swing keeps between frames. Prototype: `st` (`create()`).
struct SwingState {
    SwingState() = default;
    /// A state that starts with the aim at `tuning.aim.fwd`.
    explicit SwingState(const SwingTuning& tuning) : aim(tuning.aim.fwd), frame(tuning.aim.fwd) {}

    SwingPhase phase = SwingPhase::Off;
    double w = 0;     ///< The overlay's weight, 0..1 (a smoothstep of `z`).
    double z = 0;     ///< Its ramp.
    double c = 0;     ///< The charge, 0..1.
    double k = 0;     ///< The load's build-up, 0..1 (over `SwingTuning::coil`).
    double tw = 0;    ///< The left hand's share on the handle, 0..1.
    double aim = -15; ///< The aim followed by a spring while winding up (deg).
    double aimV = 0;
    int cued = 0;           ///< The last strike a caller's clock started (`SwingCue::number`).
    double t = 0;           ///< s into the wind-up or the strike.
    double windSeconds = 0; ///< Held time at release, to carry the ready motion through the transition.
    bool held = false;      ///< The key as of the last frame.
    double buf = 0; ///< s a press is remembered for (a press during a strike starts the next wind-up).
    std::optional<SwingQuantities> Q{}; ///< The quantities now; unset until the first wind-up.
    SwingQuantities Q0{};               ///< The quantities the wind-up started from.
    double frame = -15;                 ///< The aim the quantities are in (deg).
    double contactB = 0;                ///< Barrel angle at contact in that plane (deg).
    StrikePlan strike{};
    double returnSeconds = 0;      ///< Time to bring the barrel back from a running finish on a second press.
    bool runningStrike = false;    ///< Keep the running footwork through the finish, even if braking.
    bool planPending = false;      ///< A strike has started and `swingPose` has not planned its ground yet.
    std::optional<double> spin0{}; ///< The thing's angle at the strike's start (deg) for the air spin.
    bool active = false;           ///< The strike's hitting part.
    double tOut = 0;               ///< s the overlay takes out (0: `SwingTuning::cancel`).
    std::optional<double> airK{};  ///< The share in the air, followed over 0.1 s.
    std::optional<double> movK{};  ///< The share moving, likewise.
    double stride = 0; ///< Progress of the lead foot from gathered to planted, held through recovery.
    SwingArmMemory prev{};
    std::optional<SwingFrame> bodyFrame{}; ///< The body's frame as of the last `swingPose`.
    std::optional<SwingDrawn> drawn{};     ///< What the last `swingPose` drew; unset when it drew nothing.
};

/// @brief The state machine: hold, charge, strike, contact, follow-through, recover. Prototype: `update`.
SwingEvents swingUpdate(const SwingTuning& tuning, SwingState& state, const SwingInput& input,
                        double dtSeconds);

/// @brief Whether the strike is in its hitting part. Prototype: `active(st)`.
inline bool swingActive(const SwingState& state) {
    return state.active;
}

/// @brief What `swingPose` is told. Prototype: `pose`'s `inp`.
struct SwingPoseInput {
    SolveOptions solve{}; ///< Forward kinematics' options (`fo`).
    bool air = false;     ///< In the air: the weight not shifted, the body against an overhead swing.
    bool moving = false;  ///< The gait: no weight shift.
    double gripK = 0; ///< The grip's share turned in the fingers at a sprint: undone as the swing comes in.
    std::optional<double> groundY{}; ///< The floor under her (world y): the follow-through is kept off it.
    std::optional<math::ObliqueProjection> projection{}; ///< For that (only `shearY`; default 0.4).
    /// With the swing out: the body's frame alone is worked out (`SwingState::bodyFrame`), for the strike a
    /// tap would make (`swingStrikePlan`, `swingPlanBat`).
    bool wantFrame = false;
    double dtSeconds = 0;
    double styleLevel = 0; ///< 0..1, exaggeration of the load and finish outside the hitting arc.
};

/// @brief The base pose with the swing on top: the weight, the pelvis's and the trunk's turn, the head's
/// aim, the arms holding the handle (the left free, or on it by the two-hand share), the stride and toe
/// pivot when standing, the grip turned. Returns `base` unchanged while the overlay's weight is 0.
/// @pre The right hand holds something (`Body::held(Side::Right)`).
Pose swingPose(const Body& body, const Tuning& tuning, const SwingTuning& swing, SwingState& state,
               const Pose& base, const SwingPoseInput& input);

/// @brief The held thing's world points in a solved pose. Prototype: `bat(r)`'s result.
struct SwingBat {
    math::Vec3 knob{};
    math::Vec3 grip{};
    math::Vec3 cop{}; ///< The centre of percussion.
    math::Vec3 tip{};
    math::Vec3 dir{};
    math::Vec3 hit0{}; ///< Where the barrel that hits starts (`SwingTuning::hit[0]` from the knob).
};

/// @brief The held thing's points, or none when the right hand holds nothing. Prototype: `bat(r)`.
std::optional<SwingBat> swingBat(const Body& body, const SwingTuning& swing, const Solved& solved);

/// @brief The strike a release now would make from a wind-up's state (none outside one). Prototype:
/// `strikePlan(st, speed)`.
std::optional<StrikePlan> swingStrikePlan(const SwingTuning& swing, const SwingState& state, double speed);

/// @brief The strike the next frames would start (`dtSeconds` each, input as given): from a wind-up a
/// release in the next frame, from none (or one fading out) a tap - pressed in the next, released in the one
/// after. `aim` given: held there (where would a strike at that aim go), else the aim's spring as the frames
/// move it. Prototype: `releasePlan(st, inp, h, aim)`. On a caller's clock the strike starts in the next
/// frame.
struct SwingReleasePlan {
    SwingState state; ///< The state as the strike starts (`state.strike`, `state.frame`, `state.z` ...).
    int frames = 0;   ///< The frames until it starts.
};
std::optional<SwingReleasePlan> swingReleasePlan(const SwingTuning& swing, const SwingState& state,
                                                 const SwingInput& input, double dtSeconds,
                                                 std::optional<double> aim = std::nullopt);

/// @brief The held thing's barrel `tSeconds` into a strike plan, in the body's frame. Prototype:
/// `planBat`'s result.
struct SwingBatPlan {
    math::Vec3 a{};   ///< The barrel's start (`SwingTuning::hit[0]` cm from the knob).
    math::Vec3 b{};   ///< Its tip.
    math::Vec3 cop{}; ///< The centre of percussion.
    math::Vec3 knob{};
    math::Vec3 dir{};
    bool active = false; ///< The strike's hitting part.
};

/// @brief The thing's points `tSeconds` into the strike, in the body's frame (`SwingState::bodyFrame`,
/// moved by `frame.v` t) - the drawn thing within 0.1 unit of it (the arms' solve is not asked).
/// @pre The right hand holds something.
SwingBatPlan swingPlanBat(const Body& body, const SwingTuning& swing, const StrikePlan& plan, double tSeconds,
                          const SwingFrame& frame);

/// @brief The quantities `tSeconds` into a strike. Prototype: `strikeAt`.
SwingQuantities swingStrikeAt(const SwingTuning& swing, const StrikePlan& plan, double tSeconds);

/// @brief The swing plane for an aim (deg). Prototype: `planeOf`.
SwingPlane swingPlane(const SwingTuning& swing, double aimDeg);

/// @brief The plane's turn from the horizontal family at an aim (deg): none within 12 deg of forward, all
/// of it 72 deg away [D]. Prototype: `psiOf`.
double swingPsi(const SwingTuning& swing, double aimDeg);

/// @brief The keys at an aim: the two families either side of it mixed by the aim (beyond the ends, the
/// end's); `L` the load at charge `c`, `C` the contact and `F` the finish at the left hand's share `two`.
/// Prototype: `keysFor`.
struct SwingKeysAt {
    SwingQuantities L{};
    SwingQuantities C{};
    SwingQuantities F{};
};
SwingKeysAt swingKeysFor(const SwingTuning& swing, double aimDeg, double charge, double two);

/// @brief Shortens a strike plan's follow-through (toward the contact) until the thing's tip stays 8 cm over
/// the floor as drawn (a chop on the ground), in the body's frame where the strike starts. Prototype:
/// `groundPlan`. `swingPose` does this once a strike starts when it is given `groundY`.
void swingGroundPlan(const Body& body, const SwingTuning& swing, StrikePlan& plan, const SwingFrame& frame,
                     double groundY, std::optional<math::ObliqueProjection> projection = std::nullopt);

} // namespace prkos::biped
