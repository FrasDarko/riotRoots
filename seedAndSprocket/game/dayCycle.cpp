#include "game/dayCycle.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket {
namespace {
using Colour = std::array<float, 3>;

/// A body of the sky's light fades in over its first so many degrees above the horizon.
constexpr double fadeDeg = 12;
/// Dawn and dusk: the sky's light grows from the sun this far below the horizon to this far above it.
constexpr double twilightFromDeg = -10, twilightToDeg = 12;
/// Moonlight as a share of the level's sunlight. (The ambient light at night is SkyLight::night.)
constexpr float nightLight = .3f;
/// The share of it that comes round to the front when it stands behind the level.
constexpr float nightFront = .5f;
/// The sun's light low over the horizon and high up, the night sky's, the ambient light at dawn
/// and dusk (linear; only their hues count).
constexpr Colour lowSun{1, .6f, .34f}, highSun{1, .96f, .9f}, nightHue{.62f, .76f, 1};
constexpr Colour twilightSky{.78f, .82f, 1};

double smooth(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
Colour mix(const Colour& a, const Colour& b, double t) {
    return {float(a[0] + (b[0] - a[0]) * t), float(a[1] + (b[1] - a[1]) * t),
            float(a[2] + (b[2] - a[2]) * t)};
}
/// An angle from the zenith in degrees (Perspective::sunDeg: positive to the left), from -180 up to 180.
double wrapped(double deg) {
    const double turned = std::fmod(deg + 180, 360);
    return (turned < 0 ? turned + 360 : turned) - 180;
}
/// How high above the horizon a body stands at `deg` from the zenith, degrees (negative below it).
double elevation(double deg) {
    return 90 - std::abs(deg);
}

/// Where the sun and moon stand and how much of the day it is.
struct Hour {
    double sunDeg, nightDeg; ///< From the zenith, positive to the left.
    double sunUp;            ///< Sun above the horizon in degrees, opposite the moon.
    double day;              ///< 0 at night, 1 by day.
    double twilight;         ///< 1 at the middle of dawn or dusk, 0 by day and at night.

    double lightDeg() const {
        return sunUp >= 0 ? sunDeg : nightDeg;
    }
};
Hour hourAt(double phase) {
    Hour h{};
    h.sunDeg = wrapped(90 - 360 * phase); // rises on the left
    h.nightDeg = wrapped(h.sunDeg + 180);
    h.sunUp = elevation(h.sunDeg);
    h.day = smooth(twilightFromDeg, twilightToDeg, h.sunUp);
    h.twilight = 4 * h.day * (1 - h.day);
    return h;
}
} // namespace

DayCycle::DayCycle(double periodSeconds, double startPhase, bool lanternHall)
    : period(periodSeconds), phase_(startPhase - std::floor(startPhase)), hallLighting(lanternHall) {}

void DayCycle::advance(double seconds) {
    if (period <= 0) {
        return;
    }
    phase_ = std::fmod(phase_ + seconds / period, 1.0);
    phase_ = phase_ < 0 ? phase_ + 1 : phase_;
}

prkos::paint::SkyLight DayCycle::light() const {
    const Hour h = hourAt(phase_);
    prkos::paint::SkyLight sky;
    // Both paths run behind the rooms. Foreshorten their sideways motion so the low light
    // reaches the floor through both the rear windows and the roof of a tall hall.
    sky.towards = prkos::paint::sunlight({.sunDeg = h.lightDeg()});
    const bool hallMoon = hallLighting && h.sunUp < 0;
    if (hallMoon) {
        sky.towards[2] = -1.2f;
    } else {
        sky.towards[0] *= .33f;
        sky.towards[2] = -.13f;
    }
    const float strength = float(smooth(0, fadeDeg, std::abs(h.sunUp)));
    if (h.sunUp >= 0) {
        sky.front = .34f;
        sky.direct = .74f * strength;
        sky.directColour = mix(lowSun, highSun, smooth(5, 40, h.sunUp));
    } else {
        sky.front = nightFront;
        sky.direct = nightLight * strength * (hallMoon ? 2.4f : 1.f);
        sky.directColour = nightHue;
    }
    sky.ambient = float(sky.night + (1 - sky.night) * h.day);
    sky.ambientColour = mix(mix(sky.nightColour, {1, 1, 1}, h.day), twilightSky, .6 * h.twilight);
    return sky;
}

prkos::aether::BackdropView DayCycle::backdrop() const {
    const Hour h = hourAt(phase_);
    prkos::aether::BackdropView view;
    view.day = h.day;
    view.twilight = h.twilight;
    // Use the same angle for the disc, the mountains and the shadows. Let the setting disc
    // fade before the other one appears on the opposite side.
    const double a = h.lightDeg() * std::numbers::pi / 180;
    view.lightFrom = -std::sin(a);
    view.sunX = .5 + view.lightFrom * .42;
    view.sunY = .62 - std::cos(a) * .52;
    view.sunShown = smooth(0, 5, std::abs(h.sunUp));
    view.moon = h.sunUp < 0;
    const Colour c = view.moon ? nightHue : mix({1, .55f, .25f}, {1, .97f, .85f}, smooth(2, 30, h.sunUp));
    view.sunColour = {c[0], c[1], c[2]};
    return view;
}
} // namespace seedAndSprocket
