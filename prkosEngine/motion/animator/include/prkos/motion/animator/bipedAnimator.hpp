/// @file
/// @brief The animation driver of one biped character on a platformer body: from the body's state and
/// cues it decides which generator poses the character, starts and ends each, hands over between them,
/// and lays the style, the bat swing and the look on top.
/// @details `biped` has the generators (idle, gait, air, wall, slide, roll, cartwheel, slope climb) and
/// the layers (style, swing, look); `platformer` has the body they follow. Neither says when a
/// generator starts or ends, what it takes over from the last one, or what the body must be told back
/// (the phase a climb begins in). That is this class. It owns every generator's state for ONE character; a
/// game with N characters makes N of them.
///
/// Per drawn frame the caller steps the body (see `fixedStep.hpp`, which does this), then calls
/// `update` once with the frame's time. `update` only reads the body: it remembers which of its cues
/// (`Body::aerialCount`, `Body::slopeLeaveCount`) it has followed. A climb that begins goes on from the
/// gait's phase; the animator in charge of the body tells its rhythm so (`Frame::climbBegins`,
/// `takeClimbPhase`).
///
/// What it does NOT know: keys (the swing's aim arrives as an angle), balls (the strike's release delay
/// and the look target arrive as values), drawing and sound (events are returned, not played).
///
/// Units are the prototype's game units (1 unit = 4 cm, y down), seconds, degrees. The crouch's depth is
/// derived each frame from `model.params.crouchHeight` (`platformer::crouchDepthForHeight`) into the
/// animator's own copy of the tuning; the caller's tuning is never written.
///
/// @code
///   biped::Body body(biped::defaultBodySpec());
///   biped::Tuning tuning;  biped::SwingTuning swing;  biped::StyleTuning style;  biped::LookTuning look;
///   animator::BipedAnimator animator(body, {tuning, swing, style, look});   // tunings are borrowed
///   platformer::Body physics;  platformer::Model model;
///   animator::StepBlend blend;                                   // what the fixed-step loop keeps
///   ...
///   animator::Input in{.body = physics, .blend = blend, .model = model, .solid = solid, .dtSeconds = dt};
///   in.overlay.swing.held = swingKeyDown;                        // the overlay requests, plain values
///   const animator::Frame& frame = animator.update(in);          // frame.pose, frame.move, frame.events
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/air.hpp"
#include "prkos/motion/biped/brake.hpp"
#include "prkos/motion/biped/cartwheel.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/gait.hpp"
#include "prkos/motion/biped/idle.hpp"
#include "prkos/motion/biped/landing.hpp"
#include "prkos/motion/biped/look.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/roll.hpp"
#include "prkos/motion/biped/slide.hpp"
#include "prkos/motion/biped/slope.hpp"
#include "prkos/motion/biped/style.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/wall.hpp"
#include "prkos/motion/platformer/model.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <array>
#include <memory>
#include <optional>

namespace prkos::animator {

namespace detail {
struct State;
}

/// @brief Which generator poses the character now.
enum class Move { Idle, Gait, Air, Wall, Slide, Roll, Cartwheel, Climb };

/// @brief What a fixed-step loop keeps from before its last physics step, so a frame between two steps
/// is drawn between them (`FixedStepLoop` fills it, and `takeClimbPhase` when a climb begins).
struct StepBlend {
    math::Vec2 previousPosition{}; ///< The body's position before the last step.
    math::Vec2 previousVelocity{}; ///< Its velocity before the last step.
    double previousClimbPhase = 0; ///< `Body::climbPhase` before the last step.
    double previousDrawnBelow = 0; ///< `Body::drawnBelow` before the last step.
    /// How far the frame is from the last step toward the next, 0..1 (the accumulator over the step).
    double alpha = 0;

    /// @brief Keep the body as it is before a step.
    void keep(const platformer::Body& body);
    /// @return Where the body is drawn between the two steps: what the poses stand on (`Body::drawnBelow`).
    math::Vec2 drawn(const platformer::Body& body) const;
};

/// @brief What a game's aim help answers: the swing's aim and the strike's release delay for this frame.
struct SwingAim {
    double aimDeg = 0;       ///< Replaces `SwingInput::aim`.
    double delaySeconds = 0; ///< Replaces `SwingInput::delaySeconds`.
};

/// @brief A borrowed callable a game's aim help is asked through: `SwingAim(const biped::SwingState&
/// before, const biped::SwingInput& input, double dtSeconds)`. `update` calls it once, after it has chosen
/// the generator and before it steps the swing: `before` is the swing as the last frame left it (its
/// body's frame included), `input` the overlay's swing with `allowed` set for this frame's move.
/// @warning The callable must outlive the `update` it is given to.
using SwingAimHelp = biped::FunctionRef<SwingAim(const biped::SwingState& before,
                                                 const biped::SwingInput& input, double dtSeconds)>;

/// @brief The requests laid over the generator's pose; plain values a game fills from its keys, aim
/// logic and targets.
struct Overlay {
    /// The projection of the picture (the generators keep hands and the bat off the face by it).
    math::ObliqueProjection projection{0, 0.4, 0};
    biped::Cheat cheat{10, 20, 25}; ///< Degrees the pelvis, chest and head are turned toward the viewer.
    double styleLevel = 0.5;        ///< The style layer's level, 0..1.
    /// The swing: key held, aim (deg), mode, charge time, speed, release delay and the longest wait.
    /// `allowed` is set by the animator (idle, gait and air can swing, the other moves cut it off).
    biped::SwingInput swing{};
    /// A game that aims the swing at something (a thrown thing to meet) and times its release from the
    /// swing's own state: asked for the aim and the delay once the frame's move is known. Unset: `swing`'s
    /// aim and delay as given.
    std::optional<SwingAimHelp> swingAimHelp{};
    /// A game that works out the strike a tap would make (`biped::swingStrikePlan`) wants the body's
    /// frame computed while the swing is out (`SwingPoseInput::wantFrame`).
    bool strikeFrameWanted = false;
    /// What stands and holds is wanted as well (`Frame::support`), for a character that is posed further.
    bool supportWanted = false;
    /// Slide with the back to the wall, keeping the right arm free for a carried bat.
    bool bracedSlide = false;
    /// The pose she was drawn in last, for a character that is drawn otherwise in the air than the generators
    /// have her and changes its pose by other means: she lands on the feet she is drawn on, and out of the
    /// air and on a wall a generator begins with its own pose. Without one it begins with the pose before it:
    /// the rest of a turn over, the trunk, the pelvis. With one she also stands wherever she can and goes
    /// over stairs as on the level (`footing.cpp`). Borrowed for the update.
    const biped::Solved* drawn = nullptr;
    /// How long a roll out of a fall takes, and she is up again in half as long; 0: as `Tuning::roll` has it.
    double rollSeconds = 0;
    /// A point the head follows while a generator that can swing is running (world, depth 0 for the
    /// walk line); none lets the head go.
    std::optional<math::Vec3> lookTarget{};
};

/// @brief Everything one `update` reads.
struct Input {
    const platformer::Body& body;   ///< The character's body, stepped.
    const StepBlend& blend;         ///< The fixed-step loop's memory (see above).
    const platformer::Model& model; ///< The body's parameters (and the climb's rhythm).
    collision::SolidQuery solid;    ///< The level; the ground and surface probes are built from it.
    double dtSeconds = 0;           ///< Simulated seconds since the last frame (0 holds the filters).
    int move = 0;                   ///< The direction the intent asks for (sign): a climb's exit reads it.
    /// Cells per unit of the level's bitmap: the climb's smoothed surface averages its columns (2 for
    /// the prototype's 2 cm cells).
    int solidCellsPerUnit = 2;
    Overlay overlay{};
    bool walk = false; ///< A change of pace while still moving, distinct from braking to a stop.
};

/// @brief What the strike's centre of percussion did at a contact.
struct SwingContact {
    math::Vec3 at{};        ///< Where the centre of percussion was at the contact's instant (world, depth).
    math::Vec3 direction{}; ///< The way a hit goes (the swing plane's aim in the world).
    double speed = 0;       ///< The centre's speed over the frame, m/s.
    double charge = 0;
    bool twoHanded = false;
    double fraction = 0; ///< Where in the frame it happened, 0..1.
};

/// @brief The striker's barrel as drawn over the last two strike frames: a segment (`start` -> `tip`)
/// at each, in world coordinates with the depth in z. Sweep a shape between them (e.g.
/// `prkos::strike::firstContact`); a game tests it only while `active`.
struct StrikerSweep {
    bool valid = false;  ///< Two strike frames exist and the hitting part is on (`swingActive`).
    bool active = false; ///< The strike's hitting part.
    std::array<math::Vec3, 2> previous{}; ///< Barrel start and tip one strike frame ago.
    std::array<math::Vec3, 2> current{};  ///< Barrel start and tip now.
    double speed = 0; ///< The centre of percussion's speed, m/s, as the last strike frame measured it.
};

/// @brief What `update` returns: valid until the next call.
struct Frame {
    biped::Pose pose{};      ///< What is drawn: generator, style, swing and look.
    biped::Solved solved{};  ///< `pose` solved with the overlay's cheat.
    Move move = Move::Idle;  ///< The generator that posed it.
    double yawDeg = 0;       ///< The yaw the character is drawn at (0 faces +x, -180 faces -x).
    double yawTargetDeg = 0; ///< The yaw she is turning to: 0 or -180.
    /// How far a roll is, while `move` is one.
    struct Roll {
        double share = 0; ///< 0..1.
        double secondsLeft = 0;
        bool downSlope = false; ///< Off a slope and on down it, not out of a fall.
    };
    std::optional<Roll> roll{};
    /// What stands on the ground or holds on to something: only with `Overlay::supportWanted`.
    struct Support {
        std::array<bool, 2> feetStand{}; ///< By side: the foot stays where it is on the ground.
        /// An arm on the wall or on steep ground, as the generator has it before the style: the springs take
        /// the hand off its place.
        struct Arm {
            std::array<rig::BoneState, 3> bones{}; ///< Upper arm, forearm and hand.
            bool stands =
                false; ///< The hand stays where it is; else it is on its way, or goes along the wall.
        };
        std::array<std::optional<Arm>, 2> arms{}; ///< By side.
    };
    Support support{};
    double exertion = 0;                        ///< 0 rested ... 1 after a sprint (the idle's breathing).
    biped::SwingEvents swingEvents{};           ///< The swing's events of this frame (strike, contact, end).
    std::optional<SwingContact> swingContact{}; ///< Set on the frame a contact happened.
    StrikerSweep sweep{};
    /// Set on the frame a fall ended in a landing (the legs absorb it, or `rolled`).
    struct Landed {
        biped::Landing landing{};
        bool rolled = false;
    };
    std::optional<Landed> landed{};
    /// Set on the frame a climb began: the phase of the limbs the body's rhythm goes on from, as
    /// `Body::climbPhase` and `StepBlend::previousClimbPhase` have it.
    struct ClimbPhase {
        double now = 0, previous = 0;
    };
    std::optional<ClimbPhase> climbBegins{};
    bool tookOff = false;     ///< A jump or fall began this frame (the generator is now `Air`).
    bool moveChanged = false; ///< `move` differs from the last frame's.
    /// The generator's pose was further from the box than a body can be (or not a number): the generators
    /// were started afresh. Never on ground they are made for; a tool may count these.
    bool restarted = false;
};

/// @brief The tunings a character is animated by: borrowed (a tool edits them live), must outlive it.
struct Tunings {
    const biped::Tuning& motion;
    const biped::SwingTuning& swing;
    const biped::StyleTuning& style;
    const biped::LookTuning& look;
};

/// @brief Let the body's climbing rhythm go on from the pose of the animator in charge of it, after its
/// `update`. Nothing happens but on a frame a climb began.
void takeClimbPhase(const Frame& frame, platformer::Body& body, StepBlend& blend);

/// @brief Which cues of a body an animator has followed: their counts.
struct SeenCues {
    int aerials = 0;     ///< `Body::aerialCount`.
    int slopeLeaves = 0; ///< `Body::slopeLeaveCount`.
};

/// @brief The animation driver of one character. Move-only; the borrowed references must outlive it.
class BipedAnimator {
public:
    /// @param body The character's rig (borrowed). It must hold the bat in the right hand for the swing.
    BipedAnimator(const biped::Body& body, Tunings tunings);

    /// @brief One drawn frame: choose and run the generator, hand over, lay the style, the swing and
    /// the look on top.
    const Frame& update(const Input& input);

    /// @brief The walk's cycle at a speed along the ground (m/s), as the gait gives it: what
    /// `platformer::step` and `climbCycle` ask while climbing. Borrow it with a lambda.
    platformer::WalkCycle walkCycle(double metresPerSecond) const;

    /// @return The current generator.
    Move move() const;

    /// @return The cues it has followed.
    SeenCues seenCues() const;
    /// @brief These are over already: for an animator that comes to a body under way.
    void skipCues(SeenCues seen);

    /// @return The distance-driven foot and its support point for a gait overlay.
    /// Null outside the gait. Borrowed until the next update.
    const biped::GaitFoot* gaitFoot(biped::Side side) const;

    /// @return The swing's state as the last `update` left it: its phase, weight, strike plan and the body's
    /// frame (`SwingState::bodyFrame`), for a game that plans or tests the strike itself
    /// (`biped::swingPlanBat`).
    const biped::SwingState& swingState() const;

    BipedAnimator(BipedAnimator&&) noexcept;
    BipedAnimator& operator=(BipedAnimator&&) = delete;
    BipedAnimator(const BipedAnimator&) = delete;
    BipedAnimator& operator=(const BipedAnimator&) = delete;
    ~BipedAnimator();

private:
    const biped::Body& body_;
    Tunings tunings_;
    Frame frame_{};
    std::unique_ptr<detail::State> state_;
};

} // namespace prkos::animator
