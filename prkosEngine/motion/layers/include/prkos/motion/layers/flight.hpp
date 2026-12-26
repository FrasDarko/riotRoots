/// @file
/// @brief How long she stays in the air: until she stands on something or slides down a wall.
/// @details It is found by stepping a copy of the body with the engine's own movement, asked for what is
/// asked now, so it is no second idea of the physics. The way ahead is kept: while the body follows it, a
/// step costs one step of the copy or none; only when something else is asked of the body, or it does
/// something else, the copy starts again from it. A flight longer than `horizonSeconds` counts as that long.
///
/// @code
///   layers::Flight flight;
///   flight.step(body, intent, level, model, walkCycle);        // after every fixed step
///   if (flight.seconds() < .3) { ... }                         // 0 on the ground and on a wall
/// @endcode
#pragma once
#include "prkos/motion/platformer/step.hpp"

#include <optional>
#include <vector>

namespace prkos::layers {

class Flight {
public:
    static constexpr double horizonSeconds = 2;

    void step(const platformer::Body& body, const platformer::Intent& intent, const platformer::Level& level,
              const platformer::Model& model, platformer::WalkCycleQuery walkCycle);
    /// @return Seconds until she touches something; 0 while she does.
    double seconds() const {
        return static_cast<double>(way_.size() - next_) * platformer::fixedStepSeconds;
    }
    /// @return Seconds until she stands on something; 0 while she does or slides down a wall, nothing when it
    /// is a wall or nothing that comes.
    std::optional<double> landsIn() const {
        return next_ == way_.size() || ahead_.onGround ? std::optional(seconds()) : std::nullopt;
    }
    void reset();

private:
    platformer::Body ahead_{};    ///< The copy, at the end of the way.
    platformer::Intent asked_{};  ///< What it is asked for.
    std::vector<math::Vec2> way_; ///< Where it was after each step.
    std::size_t next_ = 0;        ///< Of these, the first still to come.
};

} // namespace prkos::layers
