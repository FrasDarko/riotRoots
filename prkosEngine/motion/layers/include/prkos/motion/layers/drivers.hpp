/// @file
/// @brief What moves the layers, stepped with the body: how long she still flies, the way to the next wall,
/// the turn over, the way she faces, the time since a wall.
/// @details The drivers go in the body's own fixed steps, after each of them, and only read it. A picture is
/// drawn between two steps: `at` gives what the composer needs for that moment.
///
/// @code
///   layers::Drivers drivers;
///   const platformer::Body before = body;
///   platformer::step(body, dt, intent, level, model, walkCycle);
///   drivers.step(animation, {before, body, intent, level, model, walkCycle, animatorsLastFrame});
///   // every drawn frame, `share` of the way from the step before to the last one:
///   composer.compose(drivers.at(animation, {.frame = frame, .body = body, .model = model,
///                                           .generated = frame.solved, .box = drawnPlace,
///                                           .share = share, .seconds = frameSeconds}));
/// @endcode
#pragma once
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/composer.hpp"
#include "prkos/motion/layers/facing.hpp"
#include "prkos/motion/layers/flight.hpp"
#include "prkos/motion/layers/leap.hpp"
#include "prkos/motion/layers/spin.hpp"

namespace prkos::layers {

/// @brief One fixed step of the body, already made.
struct DriverStep {
    const platformer::Body& before;
    const platformer::Body& body;
    const platformer::Intent& intent; ///< As the step was given it.
    const platformer::Level& level;
    const platformer::Model& model;
    platformer::WalkCycleQuery walkCycle;
    const animator::Frame* frame; ///< The generators' last one; null before the first.
    bool over = false;            ///< She hops over somebody.
    bool strikes = false;         ///< She strikes: she faces the way she does it.
    double seconds = platformer::fixedStepSeconds;
};

/// @brief The moment a picture is drawn at.
struct DrawnMoment {
    const animator::Frame& frame; ///< The generators'.
    const platformer::Body& body;
    const platformer::Model& model;
    const biped::Solved& generated; ///< Their pose without the swing.
    std::optional<biped::GroundQuery> ground{};
    std::optional<Strike> strike{};
    math::Vec2 box{};
    double share = 1; ///< 0 the step before the last, 1 the last one.
    double seconds = 0;
    bool over = false;
    /// Her feet go where `generated` has them, whatever the frame says of them: she steps aside in depth.
    bool stepsAside = false;
    /// How far the generators have turned her toward the viewer by themselves.
    double generatedAsideDeg = animator::Overlay{}.cheat.pelvis;
};

/// @return The speed a throw to the jump's height takes, game units a second: what `Moment::risePerJump` is a
/// share of. (The jump's own curve starts with a kick far above it.)
double jumpSpeed(const platformer::Model& model);

/// @return What left the ground, or began anew in the air, in a step.
TakeOff takeOffOf(const DriverStep& step);

class Drivers {
public:
    void step(const Animation& animation, const DriverStep& step);
    /// @brief She is put somewhere else, or the layers are turned on: upright, at rest, facing as she does.
    void reset(const platformer::Body& body);
    Moment at(const Animation& animation, const DrawnMoment& moment);

    const Spin& spin() const {
        return spin_;
    }
    const Flight& flight() const {
        return flight_;
    }
    const Leap& leap() const {
        return leap_;
    }

private:
    std::optional<LeapInput::Onto> ontoWall(const platformer::Body& body, int from) const;

    Flight flight_;
    Spin spin_;
    Leap leap_;
    Facing facing_, aside_;
    double sincePushOff_ = 1e9;
    State state_ = State::Idle;
};

} // namespace prkos::layers
