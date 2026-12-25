#include "game/dayCycle.hpp"

#include "game/glow.hpp"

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
/// The moon's light, as a share of the sun's, and the ambient light at night, as a share of the day's.
constexpr float moonLight = .3f, nightAmbient = .35f;
/// The share of the moonlight that comes round to the front when the moon stands behind the level.
constexpr float moonFront = .5f;
/// The sun's light low over the horizon and high up, the moon's, the ambient light at night and at dawn
/// and dusk (linear; only their hues count).
constexpr Colour lowSun{1, .6f, .34f}, highSun{1, .96f, .9f}, moon{.62f, .76f, 1};
constexpr Colour nightSky{.5f, .64f, 1}, twilightSky{.78f, .82f, 1};
/// The sky behind the level by day, at dawn and dusk and at night, 0..1 as shown.
constexpr Colour dayBackdrop{.38f, .55f, .71f}, twilightBackdrop{.75f, .45f, .33f},
    nightBackdrop{.03f, .05f, .1f};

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

/// Where the sun and the moon stand and how much of the day it is.
struct Hour {
    double sunDeg, moonDeg; ///< From the zenith, positive to the left.
    double sunUp, moonUp;   ///< Above the horizon, degrees.
    double day;             ///< 0 at night, 1 by day.
    double twilight;        ///< 1 at the middle of dawn or dusk, 0 by day and at night.
};
Hour hourAt(double phase) {
    Hour h{};
    h.sunDeg = wrapped(90 - 360 * phase); // rises on the left
    h.moonDeg = wrapped(h.sunDeg + 180);
    h.sunUp = elevation(h.sunDeg);
    h.moonUp = elevation(h.moonDeg);
    h.day = smooth(twilightFromDeg, twilightToDeg, h.sunUp);
    h.twilight = 4 * h.day * (1 - h.day);
    return h;
}
} // namespace

DayCycle::DayCycle(double periodSeconds, double startPhase, bool rearMoon)
    : period(periodSeconds), phase_(startPhase - std::floor(startPhase)), moonBehind(rearMoon) {}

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
    // the sun by day, the moon by night: each lights the level while it stands above the horizon
    const bool byDay = h.sunUp >= h.moonUp;
    sky.towards = prkos::paint::sunlight({.sunDeg = byDay ? h.sunDeg : h.moonDeg});
    if (byDay) {
        sky.direct = float(smooth(0, fadeDeg, h.sunUp));
        sky.directColour = mix(lowSun, highSun, smooth(5, 40, h.sunUp));
    } else {
        sky.direct = moonLight * float(smooth(0, fadeDeg, h.moonUp));
        sky.directColour = moon;
        if (moonBehind) {
            sky.towards[2] = -1.2f;
            sky.direct *= 2.4f;
            sky.front = moonFront;
        }
    }
    sky.ambient = float(nightAmbient + (1 - nightAmbient) * h.day);
    sky.ambientColour = mix(mix(nightSky, {1, 1, 1}, h.day), twilightSky, .6 * h.twilight);
    return sky;
}

void DayCycle::drawSky(SDL_Renderer* renderer, const prkos::Viewport& viewport) const {
    const Hour h = hourAt(phase_);
    const double moonHaze = moonBehind ? smooth(0, fadeDeg, h.moonUp) : 0.;
    const Colour backdrop = mix(mix(nightBackdrop, dayBackdrop, h.day), twilightBackdrop, .7 * h.twilight);
    prkos::platform::checkSdl(SDL_SetRenderDrawColorFloat(renderer, backdrop[0], backdrop[1], backdrop[2], 1),
                              "Colour the sky");
    prkos::platform::checkSdl(SDL_RenderClear(renderer), "Clear the sky");
    // A cool sky above the warm haze. The band disappears smoothly outside twilight.
    if (h.twilight > 0 || moonHaze > 0) {
        const float width = float(viewport.pixelWidth), height = float(viewport.pixelHeight);
        const auto band = [&](float y, Colour c, Colour cold) {
            const auto v = mix(mix(backdrop, cold, moonHaze), c, h.twilight);
            return SDL_Vertex{{0, y * height}, {v[0], v[1], v[2], 1}, {}};
        };
        std::array<SDL_Vertex, 8> sky{};
        sky[0] = band(0, {.24f, .32f, .54f}, {.035f, .07f, .145f});
        sky[2] = band(.32f, {.58f, .55f, .71f}, {.125f, .23f, .405f});
        sky[4] = band(.64f, {1, .72f, .54f}, {.30f, .455f, .6f});
        sky[6] = band(1, {.54f, .39f, .51f}, {.015f, .028f, .055f});
        for (std::size_t i = 1; i < sky.size(); i += 2) {
            sky[i] = sky[i - 1];
            sky[i].position.x = width;
        }
        constexpr int indices[]{0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4, 4, 5, 6, 5, 7, 6};
        prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, sky.data(), int(sky.size()), indices,
                                                     int(std::size(indices))),
                                  "Draw twilight");
    }
    // The sun and the moon go round a wide ring about the middle of the view, the horizon a little below
    // it, each where its light comes from (prkos::paint::sunlight: x right, y down), sinking out of sight
    // just under the horizon.
    const float w = float(viewport.pixelWidth), height = float(viewport.pixelHeight);
    const SDL_FPoint middle{w / 2, height * .62f};
    const auto at = [&](double deg) {
        const double a = deg * std::numbers::pi / 180;
        return SDL_FPoint{middle.x - float(std::sin(a)) * w * .42f,
                          middle.y - float(std::cos(a)) * height * .52f};
    };
    const float size = height * .045f;
    const float moonShown = float(smooth(-4, 2, h.moonUp)), sunShown = float(smooth(-4, 2, h.sunUp));
    if (moonShown > 0) {
        const SDL_FPoint p = at(h.moonDeg);
        if (moonHaze > 0) {
            drawDisc(renderer, p, size * 12, {.52f, .76f, 1, .32f * float(moonHaze)}, {.52f, .76f, 1, 0},
                     SDL_BLENDMODE_ADD);
        }
        drawDisc(renderer, p, size * 3, {.5f, .6f, .8f, .25f * moonShown}, {.5f, .6f, .8f, 0},
                 SDL_BLENDMODE_ADD);
        drawDisc(renderer, p, size * .8f, {.93f, .95f, 1, moonShown}, {.82f, .86f, .93f, moonShown},
                 SDL_BLENDMODE_BLEND);
    }
    if (sunShown > 0) {
        const SDL_FPoint p = at(h.sunDeg);
        const Colour c = mix({1, .55f, .25f}, {1, .97f, .85f}, smooth(2, 30, h.sunUp));
        drawDisc(renderer, p, size * 5, {c[0], c[1] * .9f, c[2] * .7f, .45f * sunShown},
                 {c[0], c[1], c[2], 0}, SDL_BLENDMODE_ADD);
        drawDisc(renderer, p, size, {1, 1, .97f, sunShown}, {c[0], c[1], c[2], sunShown},
                 SDL_BLENDMODE_BLEND);
    }
}
} // namespace seedAndSprocket
