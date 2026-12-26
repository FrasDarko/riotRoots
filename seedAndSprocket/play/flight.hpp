/// @file
/// @brief How a thing that a bat sent off flies (strikes.hpp has the hit, enemies/ moves what flies).
/// @details Straight and without gravity: pressed together by the bat for a moment, then off at its speed,
/// back from each wall, floor and ceiling as from a mirror, and at an end where it has no bounce left. Hit
/// again in flight it has all its bounces and its time anew, and is faster each time, up to a limit.
/// Speeds are given in her running speeds, so that a change of her speed keeps the play as it is.
///
/// `FlightTuning` is what a tool edits, `FlightRules` the same numbers in the library's units.
///
/// @code
///   const FlightRules flight = session.tuning().flight.rules(session.tuning().batter.model.params);
///   thing.velocity = direction * flight.speedOff(0);   // units/s, after flight.squashSeconds
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/sliders.hpp"
#include "prkos/motion/platformer/params.hpp"

#include <algorithm>
#include <span>

namespace seedAndSprocket::play {

/// @brief The numbers a flight goes by, units and seconds.
struct FlightRules {
    double squashSeconds = 0; ///< Before it leaves the bat; it alone waits.
    double launchSpeed = 0;
    double keeps = 1;       ///< Share of its speed after a bounce.
    int bounces = 0;        ///< It ends at the next contact after these.
    double mostSeconds = 0; ///< From the last hit, whatever it meets.
    double again = 1;       ///< A hit in flight sends it off so many times as fast as it comes,
    double mostSpeed = 0;   ///< up to this.

    /// @param now Its speed if it is in flight; 0: it stood. @return Its speed off the bat.
    double speedOff(double now) const {
        return now > 0 ? std::max(launchSpeed, std::min(mostSpeed, std::max(now, launchSpeed) * again))
                       : launchSpeed;
    }
};

/// @brief The flight of a struck thing.
struct FlightTuning {
    double squashSeconds = .045;
    double speed = 2.2; ///< Off the bat, x her running speed.
    /// The speed it had before, to compare: `formerMetresPerSecond` instead of `speed`.
    bool formerSpeed = false;
    static constexpr double formerMetresPerSecond = 45;
    double keeps = .95;
    int bounces = 6;
    double mostSeconds = 6;
    double again = 1.12;    ///< Hit again in flight: x the speed it has.
    double mostSpeed = 3.5; ///< The fastest that makes it, x her running speed.

    FlightRules rules(const prkos::platformer::Params& her) const {
        return {squashSeconds, formerSpeed ? formerMetresPerSecond * unitsPerMetre : speed * her.runSpeed,
                keeps, bounces, mostSeconds, again, mostSpeed * her.runSpeed};
    }
    bool operator==(const FlightTuning&) const = default;
};
std::span<const Slider<FlightTuning>> flightSliders();
std::span<const Toggle<FlightTuning>> flightToggles();

} // namespace seedAndSprocket::play
