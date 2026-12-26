/// @file
/// @brief How a thing that a bat sent off flies (strikes.hpp has the hit, enemies/ the flight itself).
/// @details Speeds are given in her running speeds, so that a change of her speed keeps the play as it is.
///
/// @code
///   const FlightTuning& flight = session.tuning().flight;
///   const double speed = flight.launchSpeed(session.tuning().batter.model.params);   // units/s
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/sliders.hpp"
#include "prkos/motion/platformer/params.hpp"

#include <span>

namespace seedAndSprocket::play {

/// @brief The flight of a struck thing.
struct FlightTuning {
    double speed = 2.2; ///< Off the bat, x her running speed.
    /// The speed it had before, to compare: `formerMetresPerSecond` instead of `speed`.
    bool formerSpeed = true;
    static constexpr double formerMetresPerSecond = 45;

    /// @return Off the bat, units/s.
    double launchSpeed(const prkos::platformer::Params& her) const {
        return formerSpeed ? formerMetresPerSecond * unitsPerMetre : speed * her.runSpeed;
    }
    bool operator==(const FlightTuning&) const = default;
};
std::span<const Slider<FlightTuning>> flightSliders();
std::span<const Toggle<FlightTuning>> flightToggles();

} // namespace seedAndSprocket::play
