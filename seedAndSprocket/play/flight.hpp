/// @file
/// @brief How a thing that a bat sent off flies (strikes.hpp has the hit, enemies/ moves what flies).
/// @details Straight and without gravity: pressed together by the bat for a moment, then off at its speed,
/// back from each wall, floor and ceiling as from a mirror, and at an end where it has no bounce left. Hit
/// again in flight it has all its bounces and its time anew, and is faster each time, up to a limit. A
/// standing one that it runs into flies off as well (`Meeting`).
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
#include <cstdint>
#include <span>

namespace seedAndSprocket::play {

/// @brief What becomes of a thing in flight and a standing one that it runs into.
enum class Meeting : std::uint8_t {
    Nothing, ///< It flies through.
    PassOn,  ///< The standing one flies off the same way with the bounces left; the first goes on, slower.
    /// The way two equal balls part: the struck one along the line between them, the first at a right angle
    /// to it, both as fast as the first came. The struck one has all its bounces.
    Momentum,
};

/// @brief The numbers a flight goes by, units and seconds.
struct FlightRules {
    double squashSeconds = 0; ///< Before it leaves the bat; it alone waits.
    double launchSpeed = 0;
    double keeps = 1;       ///< Share of its speed after a bounce.
    int bounces = 0;        ///< It ends at the next contact after these.
    double mostSeconds = 0; ///< From the last hit, whatever it meets.
    double again = 1;       ///< A hit in flight sends it off so many times as fast as it comes,
    double mostSpeed = 0;   ///< up to this.
    Meeting meeting = Meeting::PassOn;
    double onward = 1; ///< PassOn: share of its speed that is left to the first.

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
    int bounces = 15;
    double mostSeconds = 15; ///< Long enough for nearly all of its bounces in a large hall.
    double again = 1.12;     ///< Hit again in flight: x the speed it has.
    double mostSpeed = 3.5;  ///< The fastest that makes it, x her running speed.
    bool meets = true;       ///< It sends off a standing one that it runs into.
    bool byMomentum = false; ///< As `Meeting::Momentum` says.
    double onward = .9;      ///< Its own speed after that, x before (`Meeting::PassOn`).

    FlightRules rules(const prkos::platformer::Params& her) const {
        return {squashSeconds,
                formerSpeed ? formerMetresPerSecond * unitsPerMetre : speed * her.runSpeed,
                keeps,
                bounces,
                mostSeconds,
                again,
                mostSpeed * her.runSpeed,
                !meets       ? Meeting::Nothing
                : byMomentum ? Meeting::Momentum
                             : Meeting::PassOn,
                onward};
    }
    bool operator==(const FlightTuning&) const = default;
};
std::span<const Slider<FlightTuning>> flightSliders();
std::span<const Toggle<FlightTuning>> flightToggles();

} // namespace seedAndSprocket::play
