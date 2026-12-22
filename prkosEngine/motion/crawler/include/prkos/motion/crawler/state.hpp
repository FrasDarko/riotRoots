/// @file
/// @brief What a crawler remembers between steps: its body's motion, its feet, its clock.
/// @details A `State` is a plain value with no pointers. Copy it to predict ahead on the copy; keep it
/// to rewind. A default-constructed state is a machine not yet put anywhere: `place` says where, and
/// the next `step` (crawler.hpp) puts its feet on the level there. The fields are public for tools and
/// tests that want to look; only `step` writes them.
///
/// @code
///   prkos::crawler::State state;
///   prkos::crawler::place(state, 130, 78, 0);        // body centre, world units; upright
///   prkos::crawler::State ahead = state;             // a copy steps on its own
/// @endcode
#pragma once
#include "prkos/math/spring.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/crawler/pose.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <random>

namespace prkos::crawler {

/// @brief One foot between steps.
struct FootState {
    FootMode mode = FootMode::Stance;
    math::Vec2 contact;       ///< Where it stands on the level's profile, as drawn.
    math::Vec3 position;      ///< The foot in the world: the contact at the leg's depth, or on its way.
    math::Vec2 surfaceNormal; ///< The normal of the surface it stands on.
    math::Vec2 ankleNormal;   ///< The normal its ankle is held along: eased toward the surface's.
    double swingProgress = 0; ///< 0 to 1 through a swing.
    double lastLiftSeconds = -1;
    double grip = 1;          ///< The claws' spread.
    double supportWeight = 1; ///< Its share in the body's fit: fades in and out with its footing.

    // In the air.
    math::Vec3 airFromModel; ///< Where it was let go, in the body's frame (cm).
    double airSeconds = 0;
    bool probing = false; ///< It may step as soon as footing is in reach.
    bool dragged = false; ///< Let go at its leg's limit: pulled along by the leg.

    // The support the body is fitted onto: the last place it stood or swung over.
    bool hasSupport = false;
    math::Vec2 supportPoint;
    math::Vec2 supportNormal;

    // A swing.
    math::Vec3 swingFrom;
    math::Vec3 swingTo;
    math::Vec2 normalFrom;
    math::Vec2 normalTo;
    double swingSeconds = 0;    ///< This swing's whole time.
    std::optional<double> lift; ///< How high it is lifted, units; unset until the swing's first step.
    double liftRate = 0;
    std::optional<double> turnRad; ///< The angle its lift turns by from the surface left to the one reached.
    double sweep = 0;              ///< The swing's length over its nearest pass by the hip.
    double swingLengthCm = 0;
    math::Vec3 aimFiltered; ///< The target, through the first of two filters.
    math::Vec2 aimNormalFiltered;
    /// The target frozen at the end of re-aiming and the surface point it settles onto by the touchdown.
    struct Snap {
        double progress = 0;
        math::Vec3 from;
        math::Vec2 normalFrom;
        math::Vec3 to;
        math::Vec2 normalTo;
    };
    std::optional<Snap> snap;

    /// A running swing in the moving ground frame. Offsets and speeds along the tangent.
    struct Stride {
        double from = 0;
        double liftSpeed = 0;
        double to = 0;
        double landSpeed = 0;
        double rate = 1;
    };
    std::optional<Stride> stride;

    std::optional<double> pendingPhase;     ///< The clock when its turn to lift came, while it waits.
    std::optional<double> touchdownSeconds; ///< When it last came down from a swing.
    double touchdownSpeed = 0;              ///< The body's speed then, u/s.
    double touchdownSpan = 0;               ///< How long the body's dip after it lasts, s.
    std::optional<math::Vec3> drawnModel;   ///< Where the leg last put the foot, in the body's frame (cm).
};

/// @brief The directions the case was pushed out of the level along in the last step.
struct Contacts {
    /// More than a step produces while walking (four) and in any fall that is not through the level;
    /// further ones are not kept.
    static constexpr std::size_t capacity = 32;
    std::array<math::Vec2, capacity> directions;
    std::size_t count = 0;
};

/// @brief The eyes' springs and clock. A copied machine repeats the same glances.
struct GazeState {
    struct Eye {
        math::Spring lean, yaw, pitch, shoulder, elbow, extension, pupil;
        double look = 0;
        double elevation = 0;
    };
    std::array<Eye, 2> eyes;
    math::Spring turn;
    std::minstd_rand random;
    double glanceIn = 0;
    double tapIn = 0;
};

/// @brief A crawler between steps. Lengths are world units, speeds units per second.
struct State {
    bool placed = false;    ///< False until the first step after `place` has put the feet down.
    math::Vec2 startCentre; ///< Where `place` put it.
    double startRollRad = 0;

    // The body.
    math::Vec2 centre;        ///< The case's centre as its feet's fit and the drive put it (no springs).
    math::Vec2 fitVelocity;   ///< The spring that takes the centre onto the fit.
    math::Vec2 driveVelocity; ///< The velocity the steering drives it at.
    math::Vec2 fallVelocity;  ///< Its velocity in flight.
    /// Gather the legs under the moving case, then push against the same footholds.
    struct Jump {
        static constexpr double gatherSeconds = 0.10;
        static constexpr double crouchSeconds = 0.065;
        double seconds = -gatherSeconds; ///< Relative to the start of ballistic travel.
        double speed = 0;                ///< Initial upward speed.
        double run = 0;                  ///< Horizontal speed at the press.
        std::array<std::optional<math::Vec2>, legCount> footholds;
    };
    std::optional<Jump> jump;
    math::Spring height;    ///< Offset along the body's up: the sag and the crouch.
    math::Spring roll;      ///< The body's roll in the picture plane, rad.
    double rollTarget = 0;  ///< The roll its feet's fit asks for.
    math::Spring swayAlong; ///< The crawl's shift along the body.
    math::Spring swayDepth; ///< And in depth.
    math::Spring inertia;   ///< The shift against the steering's acceleration.
    math::Spring facing;    ///< Degrees: 0 toward the +x end, -180 toward the other.
    GazeState gaze;
    double direction = 1; ///< +1 going toward the +x end, -1 toward the other. Kept across `place`.
    bool air = false;
    double offSupportSeconds = 0; ///< How long too few feet have held.
    double noGripSeconds = 0;     ///< Time left in which the feet hold nothing, after letting go.

    // The steering.
    math::Vec2 steer; ///< The steering of the last step.
    std::optional<int>
        latch;           ///< +1 / -1: along the body's surface that way; 0: as pointed; unset: not taken yet.
    double keySpeed = 0; ///< The steering's own speed, started and stopped at the drive's rates.
    double keyAcceleration = 0; ///< Its rate along the body, filtered: the nod and the shift follow it.
    bool letGoHeld = false;

    // The clock.
    double timeSeconds = 0;
    double phase = 0;        ///< The gait's clock, cycles.
    double terrainSpeed = 0; ///< Speed permitted by upcoming bends and obstacles.
    bool striding = false;   ///< The previous step had continuous ground for a running stride.
    bool running = false;    ///< The clock ran in the last step.
    double gearTurns = 0;
    double gearRate = 0;
    std::optional<math::Vec3> lastPosition; ///< The drawn centre of the last step.

    // Carried from one step to the next.
    Contacts contacts;
    bool resting = false; ///< The case lay on a floor in the last step.
    bool blocked = false; ///< Pushed by the steering and not going: the feet look for holds that way.
    bool clipped = false; ///< The legs' reach took more than half of the last move.
    std::optional<math::Vec2> wantDirection; ///< Unit direction of the drive while it pushes.
    math::Vec2 wantedVelocity;
    double stallSeconds = 0; ///< How long it has been pushed without going.
    double raiseSpeed = 0;   ///< The rate the case is raised over an edge at.
    double bob = 0;          ///< The touchdowns' dip.
    double bobRollRad = 0;   ///< And their roll.
    double postureBlend = 1; ///< 1 where the way goes on straight, 0 where it bends.
    double anticipation = 0; ///< The crouch before a rise, cm at size 1.

    std::array<FootState, legCount> feet;

    bool hasPose = false;
    Pose pose; ///< The last step's result.
};

/// @brief Put the machine with its body's centre at (x, y), rolled by `rollRad`. The next `step` puts
/// its feet on the level nearest to their neutral places; where there is none in reach it falls.
/// @note Only the motion is started anew. The direction it faces, whether "let go" is held and the
/// last pose stay as they were.
inline void place(State& state, double x, double y, double rollRad = 0) {
    state.placed = false;
    state.startCentre = {x, y};
    state.startRollRad = rollRad;
}

} // namespace prkos::crawler
