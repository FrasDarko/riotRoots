/// @file
/// @brief A round projectile in a level: its flight, bounces, rolling and rest, its path ahead, the
/// throw that reaches a point and its speed off a striker.
/// @details A ball flies under its own gravity and bounces off the level. At a contact the surface's
/// normal comes from the chord between two probes (`collision::surfaceAlong`, a bitmap's steps
/// averaged); the speed into the surface times the restitution comes out of it, the speed along it
/// loses a share. Slower out of the surface than `rollBelowSpeed` the ball rolls along it, slowing, and
/// stops below `stopBelowSpeed`. It also turns, for the drawing only (the flight does not feel the
/// spin): rolling as it rolls, a bounce's grip on the surface taking it half the way to that [D].
///
/// "Ball" is any round thing thrown or struck; the game's first one is a seed pod. Units are game units
/// (1 unit = 4 cm), y downwards, seconds; the level is any `collision::SolidQuery`.
///
/// @code
///   using namespace prkos::ballistics;
///   BallParams params;                                        // a baseball; set radius, gravity, bounce
///   Ball ball = makeBall(from, pitchVelocity(from, to, /*seconds=*/1.0, params.gravity));
///   BallPath ahead = predictPath(ball, 8, 1.0 / 120, level, params, /*maxBounces=*/2);   // to draw
///   std::vector<Bounce> bounces;                              // kept by the caller, reused every step
///   bounces.clear();
///   step(ball, 1.0 / 120, level, params, &bounces);
///   double off = exitSpeed(/*striker=*/400, /*ball=*/150, params.strikeEfficiency);
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <optional>
#include <vector>

namespace prkos::ballistics {

/// @brief What a ball is like. The defaults are a baseball on hard ground.
struct BallParams {
    /// Units: a baseball's 7.4 cm across [M].
    double radius = 0.925;
    /// Units/s^2: 9.81 m/s^2.
    double gravity = 245;
    /// The share of the speed into a surface that comes out of it (a baseball on hard ground about
    /// 0.5 [D]).
    double restitution = 0.55;
    /// The share of the speed along a surface lost at a bounce.
    double surfaceLoss = 0.15;
    /// Units/s: slower out of a surface than this, the ball rolls along it.
    double rollBelowSpeed = 12;
    /// Units/s^2: the rolling's slowing (1.6 m/s^2).
    double rollDeceleration = 40;
    /// Units/s: rolling slower than this, it stops.
    double stopBelowSpeed = 3;
    /// Units: the most one sub-step moves the ball.
    double maxSubstep = 0.4;
    /// The collision efficiency q off a wooden bat (Nathan 2003 [S]); see `exitSpeed`.
    double strikeEfficiency = 0.2;
};

/// @brief A ball between two steps. Plain data: copy it to look ahead.
struct Ball {
    /// Its centre.
    math::Vec2 position;
    math::Vec2 velocity;
    /// Time stepped since it was made, s.
    double ageSeconds = 0;
    /// On a surface, rolling along it.
    bool rolling = false;
    /// Stopped: stepping does nothing more.
    bool atRest = false;
    /// Bounces so far (rolling contacts do not count).
    int bounces = 0;
    /// How far it has turned, for drawing; clockwise on the screen is positive.
    double rotationRad = 0;
    /// Its turning rate; a thrown ball may be given one.
    double spinRadPerSecond = 0;
};

/// @brief A bounce off the level.
struct Bounce {
    math::Vec2 point; ///< Where the ball's edge met the level.
    double speedInto; ///< The speed into the surface, units/s.
};

/// @return A ball at `position` moving at `velocity`.
Ball makeBall(math::Vec2 position, math::Vec2 velocity);

/// @brief Advance a ball by `dt` seconds, in sub-steps that move it at most `BallParams::maxSubstep`.
/// @param bounces If given, this step's bounces are appended (the caller clears it; reuse one vector to
/// avoid allocating).
/// @note A ball at rest, and a `dt` that is not positive, change nothing.
void step(Ball& ball, double dt, collision::SolidQuery solid, const BallParams& params,
          std::vector<Bounce>* bounces = nullptr);

/// @brief Where a ball would go.
struct BallPath {
    /// A bounce on the path.
    struct PathBounce {
        math::Vec2 point;
        int pointIndex; ///< The index in `points` of the first point after the bounce.
    };
    std::vector<math::Vec2> points; ///< The ball's place now and after every step.
    std::vector<PathBounce> bounces;
    std::optional<math::Vec2> rest; ///< Where it came to rest, if it did within the path.
};
/// @brief Step a copy of the ball `seconds` ahead in steps of `dt`, until it rests or has bounced
/// `maxBounces` times (the step in which that happens is finished). Allocates: for prediction and
/// drawing, not for every ball every frame.
BallPath predictPath(const Ball& ball, double seconds, double dt, collision::SolidQuery solid,
                     const BallParams& params, std::optional<int> maxBounces = std::nullopt);

/// @return The velocity of a throw from `from` that is at `to` after `seconds` under `gravity`, with no
/// level in between.
constexpr math::Vec2 pitchVelocity(math::Vec2 from, math::Vec2 to, double seconds, double gravity) {
    return {(to.x - from.x) / seconds, (to.y - from.y - 0.5 * gravity * seconds * seconds) / seconds};
}

/// @return A ball's speed off a striker: (1 + q) times the striker's speed plus q times the ball's own
/// toward it, q the collision efficiency (Nathan 2003).
constexpr double exitSpeed(double strikerSpeed, double ballSpeed, double efficiency) {
    return (1 + efficiency) * strikerSpeed + efficiency * ballSpeed;
}

} // namespace prkos::ballistics
