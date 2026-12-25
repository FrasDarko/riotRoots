/// @file
/// @brief A day passing over the level: a sun and a moon going round the sky, the light they and the sky give
/// the level (prkos::paint::SkyLight), and the sky drawn behind it.
/// @details One period is a whole day. In its first half the sun rises on the left, crosses the sky and sets
/// on the right; in the second half the moon, opposite it, does the same. Whichever stands above the horizon
/// lights the level: its light fades in as it rises and out as it sets, so that the light's change of
/// direction at the horizon is not seen, and the moon's is weaker and cool. The ambient light follows the
/// sun: full by day, cool at dawn and dusk, low and blue at night. Behind the level the sky takes the colour
/// of the hour and shows the sun and the moon round the middle of the view, in the direction their light
/// comes from.
///
/// @code
///   DayCycle day(60, .1);              // a day a minute, starting in the morning
///   day.advance(frameSeconds);         // as play advances
///   look.sky = day.light();            // prkos::paint::Appearance
///   day.drawSky(renderer, viewport);   // before the level is drawn over it
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/render/painterlyRenderer.hpp"

struct SDL_Renderer;

namespace seedAndSprocket {
/// @brief The hour of a day that lasts a given time, and its light.
class DayCycle {
public:
    /// @param periodSeconds Seconds per day, or zero to hold the chosen light.
    /// @param startPhase The hour play starts at, as a share of the day: 0 sunrise, .25 noon, .5 sunset,
    /// .75 midnight.
    /// @param rearMoon Let moonlight enter from behind the level through rear windows.
    DayCycle(double periodSeconds, double startPhase, bool rearMoon = false);

    /// @brief Let `seconds` of the day pass.
    void advance(double seconds);
    /// @return The hour as a share of the day, from 0 (sunrise) up to 1.
    double phase() const {
        return phase_;
    }
    /// @return The light of the sky at this hour.
    prkos::paint::SkyLight light() const;
    /// @brief Fill the target with the sky's colour and draw the sun and the moon on it.
    void drawSky(SDL_Renderer* renderer, const prkos::Viewport& viewport) const;

private:
    double period;
    double phase_;
    bool moonBehind;
};
} // namespace seedAndSprocket
