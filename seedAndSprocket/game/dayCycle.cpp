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
/// The light of the night sky, as a share of the sun's. (The ambient light at night is SkyLight::night.)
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

/// Where the sun and the light of the night stand and how much of the day it is.
struct Hour {
    double sunDeg, nightDeg; ///< From the zenith, positive to the left.
    double sunUp, nightUp;   ///< Above the horizon, degrees.
    double day;              ///< 0 at night, 1 by day.
    double twilight;         ///< 1 at the middle of dawn or dusk, 0 by day and at night.
};
Hour hourAt(double phase) {
    Hour h{};
    h.sunDeg = wrapped(90 - 360 * phase); // rises on the left
    h.nightDeg = wrapped(h.sunDeg + 180);
    h.sunUp = elevation(h.sunDeg);
    h.nightUp = elevation(h.nightDeg);
    h.day = smooth(twilightFromDeg, twilightToDeg, h.sunUp);
    h.twilight = 4 * h.day * (1 - h.day);
    return h;
}
} // namespace

DayCycle::DayCycle(double periodSeconds, double startPhase, bool rearNight)
    : period(periodSeconds), phase_(startPhase - std::floor(startPhase)), nightBehind(rearNight) {}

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
    // the sun by day, the night sky opposite it by night: each lights the level while it stands above the
    // horizon
    const bool byDay = h.sunUp >= h.nightUp;
    sky.towards = prkos::paint::sunlight({.sunDeg = byDay ? h.sunDeg : h.nightDeg});
    if (byDay) {
        sky.direct = float(smooth(0, fadeDeg, h.sunUp));
        sky.directColour = mix(lowSun, highSun, smooth(5, 40, h.sunUp));
    } else {
        sky.direct = nightLight * float(smooth(0, fadeDeg, h.nightUp));
        sky.directColour = nightHue;
        if (nightBehind) {
            sky.towards[2] = -1.2f;
            sky.direct *= 2.4f;
            sky.front = nightFront;
        }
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
    // Mountains and clouds are lit from the side the level is lit from; high light falls on both sides.
    view.lightFrom = -std::sin((h.sunUp >= h.nightUp ? h.sunDeg : h.nightDeg) * std::numbers::pi / 180);
    // The sun goes round a wide ring about the middle of the view, where its light comes from
    // (prkos::paint::sunlight: x right, y down).
    const double a = h.sunDeg * std::numbers::pi / 180;
    view.sunX = .5 - std::sin(a) * .42;
    view.sunY = .62 - std::cos(a) * .52;
    view.sunShown = smooth(-8, 0, h.sunUp);
    const Colour c = mix({1, .55f, .25f}, {1, .97f, .85f}, smooth(2, 30, h.sunUp));
    view.sunColour = {c[0], c[1], c[2]};
    return view;
}
} // namespace seedAndSprocket
