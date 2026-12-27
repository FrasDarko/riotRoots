/// @file
/// @brief A day passing over the level: a sun going round the sky, the light it and the sky give the level
/// (prkos::paint::SkyLight), and the hour for the backdrop behind it (prkos::aether::BackdropView).
/// @details One period is a whole day. In its first half the sun rises on the left, crosses the sky and sets
/// on the right; in the second half the light of the night sky, opposite it, does the same, with nothing to
/// be seen where it comes from. Whichever stands above the horizon lights the level: its light fades in as it
/// rises and out as it sets, so that the light's change of direction at the horizon is not seen, and the
/// night's is weaker and cool. The ambient light follows the sun: full by day, cool at dawn and dusk, low and
/// blue at night.
///
/// @code
///   DayCycle day(60, .1);              // a day a minute, starting in the morning
///   day.advance(frameSeconds);         // as play advances
///   look.sky = day.light();            // prkos::paint::Appearance
///   auto view = day.backdrop();        // and the camera, for prkos::render::BackdropRenderer
/// @endcode
#pragma once
#include "prkos/aether/backdrop.hpp"
#include "prkos/render/painterlyRenderer.hpp"

namespace seedAndSprocket {
/// @brief The hour of a day that lasts a given time, and its light.
class DayCycle {
public:
    /// @param periodSeconds Seconds per day, or zero to hold the chosen light.
    /// @param startPhase The hour play starts at, as a share of the day: 0 sunrise, .25 noon, .5 sunset,
    /// .75 midnight.
    /// @param rearNight Let the light of the night enter from behind the level through rear windows.
    DayCycle(double periodSeconds, double startPhase, bool rearNight = false);

    /// @brief Let `seconds` of the day pass.
    void advance(double seconds);
    /// @return The hour as a share of the day, from 0 (sunrise) up to 1.
    double phase() const {
        return phase_;
    }
    /// @return The light of the sky at this hour.
    prkos::paint::SkyLight light() const;
    /// @return The hour as a backdrop needs it: how much of the day it is, where the light comes from and
    /// where the sun stands. The camera and the time are the caller's to add.
    prkos::aether::BackdropView backdrop() const;

private:
    double period;
    double phase_;
    bool nightBehind;
};
} // namespace seedAndSprocket
