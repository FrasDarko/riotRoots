#include "game/lanterns.hpp"

#include "game/glow.hpp"

#include "prkos/motion/biped/body.hpp"

#include <algorithm>

namespace seedAndSprocket {
namespace {
/// The hung lanterns start this far behind the start (to the left), metres.
constexpr double behindStartM = 10.5;
/// Their reach and strength (prkos::paint::Lamp), and their colours in turn: a candle's, an oil lamp's.
constexpr float hungReachM = 4.5f, hungStrength = 1.5f;
constexpr std::array<std::array<float, 3>, 2> hungColours{{{1, .78f, .52f}, {1, .64f, .38f}}};
/// The carried lantern's, and how far below the middle of her hand it hangs, metres.
constexpr float carriedReachM = 4.5f, carriedStrength = .7f;
constexpr std::array<float, 3> carriedColour{1, .82f, .6f};
constexpr double belowHandM = .12;
} // namespace

Lanterns::Lanterns(const arena::LevelArena& level, prkos::WorldPoint startM,
                   std::span<const prkos::LevelLamp> authored) {
    if (!authored.empty()) {
        for (const auto& lamp : authored) {
            // Reserve independent ID ranges for authored, carried, preview and effect sources.
            std::uint64_t id = 0;
            for (const auto ch : lamp.id) {
                id = id * 131 + std::uint64_t(ch);
            }
            hung.push_back({.position = lamp.position,
                            .reachM = float(lamp.reachM),
                            .strength = float(lamp.strength),
                            .colour = lamp.colour,
                            .id = (id & 0x0fffffffffffffffull) | 0x1000000000000000ull,
                            .radiusM = lamp.radiusM});
        }
        return;
    }
    const double from = level.toUnits(startM).y - 3 * play::unitsPerMetre;
    for (int i = 0; i < count; ++i) {
        const double x = startM.x - behindStartM + spacingM * i;
        const prkos::math::Vec2 units = level.toUnits({x, startM.y});
        const auto ground = level.dropOnto(units.x, from);
        if (!ground) {
            continue;
        }
        const prkos::WorldPoint foot = level.toMetres({units.x, *ground});
        hung.push_back({.position = {foot.x, foot.y - heightM},
                        .reachM = hungReachM,
                        .strength = hungStrength,
                        .colour = hungColours[std::size_t(i) % hungColours.size()],
                        .id = std::uint64_t(i) + 2});
    }
}

void Lanterns::gather(const play::Session& session, int carrier, const stage::Cast& cast,
                      prkos::WorldPoint originM, double rise, prkos::WorldPoint centreM,
                      std::vector<prkos::paint::Lamp>& out) {
    out.clear();
    const int shown = cast.batterInstance(carrier);
    if (shown >= 0 && session.batter(carrier).frame) {
        // the middle of her left hand, in the session's units, drawn rise x its depth higher
        const auto& batter = session.batter(carrier);
        const auto& hand = batter.drawnPose().bones[prkos::biped::HandL];
        const prkos::math::Vec3 middle = (hand.start + hand.end) * .5;
        const double depthM = middle.z / play::unitsPerMetre + batter.depth.drawn(batter.blend.alpha);
        out.push_back({.position = {originM.x + middle.x / play::unitsPerMetre,
                                    originM.y + middle.y / play::unitsPerMetre - rise * depthM + belowHandM},
                       .reachM = carriedReachM,
                       .strength = carriedStrength,
                       .colour = carriedColour,
                       .carrier = shown,
                       .id = 1});
    }
    const std::size_t first = out.size();
    out.insert(out.end(), hung.begin(), hung.end());
    const auto distance = [&](const prkos::paint::Lamp& lamp) {
        const bool kept = std::ranges::find(lit, lamp.position) != lit.end();
        return std::hypot(lamp.position.x - centreM.x, lamp.position.y - centreM.y) - (kept ? keptM : 0);
    };
    std::ranges::sort(out.begin() + std::ptrdiff_t(first), out.end(), {}, distance);
    lit.clear();
    for (std::size_t i = first; i < std::min(out.size(), prkos::paint::maxLamps); ++i) {
        lit.push_back(out[i].position);
    }
}

void Lanterns::drawGlows(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                         const std::vector<prkos::paint::Lamp>& lamps, bool scattered) {
    // as many as light the frame: the renderer takes the first of them that reach the view, which are these
    // where the hung ones lie as far apart as they do
    const float ppm = float(camera.pixelsPerMeter(viewport));
    const auto lo = camera.unproject({0, 0}, viewport);
    const auto hi = camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    std::size_t drawn = 0;
    for (const prkos::paint::Lamp& lamp : lamps) {
        if (lamp.strength <= 0 || lamp.position.x < lo.x - lamp.reachM ||
            lamp.position.x > hi.x + lamp.reachM || lamp.position.y < lo.y - lamp.reachM ||
            lamp.position.y > hi.y + lamp.reachM) {
            continue;
        }
        if (drawn++ == prkos::paint::maxLamps) {
            break;
        }
        if (lamp.id >> 63) {
            continue; // An effect already has its own visible emitter.
        }
        const prkos::PixelPoint p = camera.project(lamp.position, viewport);
        const SDL_FPoint at{float(p.x), float(p.y)};
        const auto& c = lamp.colour;
        if (!scattered)
            drawDisc(renderer, at, .45f * ppm, {c[0], c[1], c[2], .35f}, {c[0], c[1], c[2], 0},
                     SDL_BLENDMODE_ADD);
        drawDisc(renderer, at, .06f * ppm, {1, 1, .95f, 1}, {c[0], c[1], c[2], .8f}, SDL_BLENDMODE_BLEND);
    }
}
} // namespace seedAndSprocket
