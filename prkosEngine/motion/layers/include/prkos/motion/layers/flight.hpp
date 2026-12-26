/// @file
/// @brief How long she stays in the air, until she stands on something or slides down a wall, and which
/// walls her box comes beside before that.
/// @details It is found by stepping a copy of the body with the engine's own movement, asked for what is
/// asked now, so it is no second idea of the physics. The way ahead is kept: while the body follows it, a
/// step costs one step of the copy or none; only when something else is asked of the body, or it does
/// something else, the copy starts again from it. A flight longer than `horizonSeconds` counts as that long.
///
/// @code
///   layers::Flight flight;
///   flight.step(body, intent, level, model, walkCycle);        // after every fixed step
///   if (flight.seconds() < .3) { ... }                         // 0 on the ground and on a wall
///   if (flight.slidesOn() == 1) { ... *flight.meets(1) ... }   // seconds until the wall to the right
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
    /// @return Seconds until anything touches her, a wall that she only comes beside as well.
    double clearSeconds() const;
    /// @param side 1 the right, -1 the left. @return Seconds until a wall on that side first touches her box,
    /// if one does before she stands.
    std::optional<double> meets(int side) const;
    /// @return The side of the wall she slides down in the end; 0 when she comes to none.
    int slidesOn() const {
        return next_ < way_.size() && ahead_.wallSliding ? ahead_.wall : 0;
    }
    void reset();

private:
    struct Place {
        math::Vec2 at;
        int wall = 0; ///< The side a wall touches her box on.
    };
    double secondsTo(std::size_t place) const {
        return static_cast<double>(place + 1 - next_) * platformer::fixedStepSeconds;
    }

    platformer::Body ahead_{};   ///< The copy, at the end of the way.
    platformer::Intent asked_{}; ///< What it is asked for.
    std::vector<Place> way_;     ///< Where it was after each step.
    std::size_t next_ = 0;       ///< Of these, the first still to come.
};

} // namespace prkos::layers
