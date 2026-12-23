/// @file
/// @brief The rules of a platformer character's body: one fixed step of running, jumping, wall
/// sliding, climbing, sliding down slopes and crouching against a level.
/// @details The body is a box (bottom centre `Body::position`) moved through anything that answers
/// "is this point solid". Each step turns what the player asks for (`Intent`) into a speed and moves the
/// box in whole units, stepping up low steps and staying on ground that drops away.
///
/// - On level ground the speed follows the speed curves; in the air a constant acceleration.
/// - A jump and a double jump follow their height curves; released early they are lower. A jump asked
///   for shortly before landing is kept (the buffer); shortly after walking off an edge it still counts
///   (coyote time).
/// - Falling beside a wall while pressing toward it is a slide; a jump there, or shortly after leaving
///   it, pushes off away from it and ignores the move input for a moment.
/// - Ground between `climbMinDeg` and `climbMaxDeg` is climbed, up only, while pressed toward; let go,
///   the character holds on. Its speed is the base speed times the limbs' rhythm.
/// - Ground falling away by `slideMinDeg` or more is slid down, keeping the horizontal speed it was
///   reached with; over its top fast enough the body leaves the ground instead.
/// - Crouching lowers the box; from a run the body first slows to the walk. It stands up only where the
///   standing box has room.
/// - The front aerial is a ballistic hop with no control in the air.
///
/// THE STEPPING CONTRACT. The rules were tuned at `fixedStepSeconds`; the caller owns the loop and
/// calls `step` with that step as often as its frame needs, keeping the state before the last step if it
/// wants to draw between two steps. `step` neither respawns a body that fell out of the level nor reads
/// a clock.
///
/// WHAT THE BODY NEEDS FROM AN ANIMATION. Three things, all explicit: the walk's cycle at a speed (a
/// `WalkCycleQuery`, asked while climbing where the ground is nearly level), what the climbing pose
/// found (`reportClimbPose`), and the limbs' phase at the hand-over from a gait to the climb
/// (`Body::climbPhase`, written directly). A character without such an animation passes a constant walk
/// cycle and reports nothing: the climb is then a steady walk up the slope.
///
/// Units: game units (4 cm), y downwards, seconds, degrees.
///
/// @code
///   using namespace prkos::platformer;
///   Model model;
///   auto solid = [](double x, double y) { return y >= 560; };
///   auto walkCycle = [&](double metresPerSecond) { return gait.cycleAt(metresPerSecond); };
///   Level level{solid, {0, 0, 3200, 700}};
///   Body body;
///   place(body, model.params, level, {60, 559});
///
///   Intent intent;
///   intent.move = 1;
///   intent.jumpHeld = intent.jumpPressed = jumpKeyWentDown;
///   for (accumulator += frameSeconds; accumulator >= fixedStepSeconds; accumulator -= fixedStepSeconds) {
///       step(body, fixedStepSeconds, intent, level, model, walkCycle);
///       intent.jumpPressed = intent.aerialPressed = false;       // an edge counts once
///   }
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/platformer/body.hpp"
#include "prkos/motion/platformer/model.hpp"

#include <memory>
#include <optional>
#include <type_traits>

namespace prkos::platformer {

/// The step the rules were tuned at, s. Other steps work but give slightly different movement.
inline constexpr double fixedStepSeconds = 1.0 / 120;

/// @brief What the player (or an AI) asks of the body in one step. No device appears here: a keyboard,
/// a pad or a script fills it.
struct Intent {
    /// The way to go: negative left, positive right, 0 neither. Only the sign is read.
    int move = 0;
    /// Walk instead of run.
    bool walk = false;
    /// The jump is held: let go, a jump under way is cut short.
    bool jumpHeld = false;
    /// The jump was asked for since the last step (an edge: true for one step). Starts the jump buffer.
    bool jumpPressed = false;
    /// Crouch. The caller decides what else the same control means (in the prototype "down" aims the
    /// bat while its key is held, and is no crouch then).
    bool crouch = false;
    /// The front aerial was asked for since the last step (an edge). Starts its buffer.
    bool aerialPressed = false;
    /// Optional grounded hop this tick, in world units. Carry horizontal speed when moving.
    double hopHeight = 0;
};

/// @brief The part of a level the body may be in.
struct LevelBounds {
    double left;   ///< The box stays right of this.
    double top;    ///< `place` keeps the box below this.
    double right;  ///< The box stays left of this.
    double bottom; ///< `place` keeps the box's bottom above this. Falling below it is the caller's to notice.
};

/// @brief The level as the body sees it: what is solid, and how far it reaches.
/// @warning `solid` is a borrowed reference: the callable must outlive the `Level`.
struct Level {
    collision::SolidQuery solid;
    LevelBounds bounds;
};

/// @brief A walking gait's cycle at some speed.
struct WalkCycle {
    double frequencyHz; ///< Cycles (two steps) a second.
    double lengthCm;    ///< Ground covered by one cycle, cm.
    double duty;        ///< The share of its cycle a foot stands.
};

/// @brief A borrowed reference to a callable `WalkCycle(double metresPerSecond)`: the walk of the
/// character's animation at a speed along the ground (asked for speeds up to 3 m/s).
/// @warning The callable must outlive every use of the query. A temporary lambda passed directly as a
/// function argument lives until the call returns.
class WalkCycleQuery {
public:
    template <typename F>
        requires(std::is_class_v<F> && !std::is_same_v<F, WalkCycleQuery> &&
                 std::is_invocable_r_v<WalkCycle, const F&, double>)
    WalkCycleQuery(
        const F& callable) // NOLINT(google-explicit-constructor): a query is meant to be passed as its source
        : object_(std::addressof(callable)), call_([](const void* object, double speed) -> WalkCycle {
              return (*static_cast<const F*>(object))(speed);
          }) {}

    WalkCycle operator()(double metresPerSecond) const {
        return call_(object_, metresPerSecond);
    }

private:
    const void* object_;
    WalkCycle (*call_)(const void*, double);
};

/// @brief Advance a body by one step.
/// @param body The body; a copy may be stepped to look ahead.
/// @param dt The step, s: `fixedStepSeconds`. Must be positive.
/// @param intent What is asked this step.
/// @param level The level and its bounds; the box's centre is kept half a width inside left and right.
/// @param model Parameters and curves.
/// @param walkCycle The animation's walk at a speed; asked only while climbing.
void step(Body& body, double dt, const Intent& intent, const Level& level, const Model& model,
          WalkCycleQuery walkCycle);

/// @brief Put a body into the level, in the air and at rest: at `at` (its bottom centre) brought inside
/// the bounds, then up in whole units until the standing box is free (or the top is reached).
/// @details Clears the motion (speed, jump, timers, wall, climb, slide, crouch) and sets `jumpsMade` to
/// 1. Every other member is kept: `facing` and `wallJumpCount`, and with them the aerial under way, the
/// latched cues and what the animation reported. So a fresh `Body` is placed clean, and a body moved by
/// a tool keeps its facing.
/// @pre The bounds are finite at the top: the search upwards ends there.
void place(Body& body, const Params& params, const Level& level, math::Vec2 at);

/// @brief Whether a box touches the level: its outline sampled every 0.9 units.
/// @param bottomCentre The middle of the box's bottom edge.
bool boxHits(collision::SolidQuery solid, math::Vec2 bottomCentre, double width, double height);

// ---------------------------------------------------------------------------------------------------
// The climb, as an animation asks about it and reports to it.

/// @brief The slope is at the character's feet: the ground 2 to 7 units ahead of the box's centre, or
/// under it, is steep, so the next step lands on it. False when the body is not climbing.
/// @details The body climbs from the box's front corner on; an animation that runs up to the slope's
/// foot and steps onto it starts its climb from here.
bool climbAtFeet(const Body& body, const Params& params, collision::SolidQuery solid);

/// @brief The slope's top is at the character's hands: the ground 8 to 14 units ahead (where the hands
/// reach) is no longer steep, so the character goes on up on the feet alone. False when the body is not
/// climbing.
bool climbTopAtHands(const Body& body, const Params& params, collision::SolidQuery solid);

/// @brief The limbs' cycle of a climb under way: the walk where the ground is nearly level, the climb's
/// rhythm where it is steep, mixed by `Body::climbShare`.
struct ClimbCycle {
    double phase = 0;                ///< The cycle's phase, 0..1.
    double lengthCm = 0;             ///< Slope covered by one cycle, cm.
    double frequencyHz = 0;          ///< Cycles a second: the rate `Body::climbPhase` runs at.
    double speedMetresPerSecond = 0; ///< The base speed along the slope, m/s.
    double duty = 0;                 ///< The share of its cycle a foot stands.
    double climbShare = 0;           ///< `Body::climbShare` (0: the walk's even speed).

    /// @return The share of the cycle's length the body covers from `phase` over `phaseSpan` more.
    double ahead(const ClimbRhythm& rhythm, double fromPhase, double phaseSpan) const;
    /// @return The phase (0..1) by which the body has covered `share` of the cycle's length from phase 0.
    double phaseAt(const ClimbRhythm& rhythm, double share) const;
    /// @return The push at a phase (see `ClimbRhythm::push`), scaled by the climb's share.
    double push(const ClimbRhythm& rhythm, double atPhase) const;
};
/// @brief The cycle of the body's climb; nothing when it is not climbing.
/// @param phase The phase to report: the caller's interpolated one when it draws between two steps;
/// `Body::climbPhase` when omitted.
std::optional<ClimbCycle> climbCycle(const Body& body, const Model& model, WalkCycleQuery walkCycle,
                                     std::optional<double> phase = std::nullopt);

/// @brief What a climbing animation found while posing a frame.
struct ClimbPose {
    /// The leg's room on the slope (from the lowest to the highest place a planted foot can be), cm;
    /// nothing when the pose has none.
    std::optional<double> legRoomCm;
    /// How much of a climb the pose is, 0 (the walk) to 1; nothing while the pose has not settled it.
    std::optional<double> climbShare;
    /// The angle of the ground under the body, degrees (read with `climbShare`).
    double groundAngleDeg = 0;
};
/// @brief Store a climbing pose's findings in the body, for its next steps: the leg's room always, the
/// share and the ground's angle only while the body is climbing and the pose gave a share.
void reportClimbPose(Body& body, const ClimbPose& pose);

/// @brief The climb editor's live point: the phase given and the body's speed along the slope, m/s.
struct ClimbChartPoint {
    double phase;
    double metresPerSecond;
};
/// @return The live point of a climb under way; nothing when the body is not climbing.
std::optional<ClimbChartPoint> climbChartPoint(const Body& body, double phase);

} // namespace prkos::platformer
