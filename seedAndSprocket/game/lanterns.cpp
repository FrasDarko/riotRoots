#include "game/lanterns.hpp"

#include "prkos/platform/sdl.hpp"
#include "stage/eyeLights.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket {
namespace {
/// The hung lanterns start this far behind the start (to the left), metres.
constexpr double behindStartM = 10.5;
/// Their reach and strength (prkos::paint::Lamp), and their colours in turn: a candle's, an oil lamp's.
constexpr float hungReachM = 4.5f, hungStrength = 1.5f;
constexpr std::array<std::array<float, 3>, 2> hungColours{{{1, .78f, .52f}, {1, .64f, .38f}}};
// The fog's grid is too coarse for a source this small and strong, so the beam in the air is drawn: a fan of
// rays, each as far as the level lets it, fading along its way and towards both edges.
void drawEyeBeam(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                 const prkos::paint::Lamp& lamp, const arena::LevelArena& level) {
    constexpr int rays = 48;
    constexpr std::array rings{0., .4, .9, 1.7, 2.8, 4.2, 6., 8.5, 11.};
    constexpr double stepM = .08, haze = .16, fadeM = 4.5;
    const double flat = std::hypot(lamp.direction[0], lamp.direction[1]);
    const double middle = std::atan2(lamp.direction[1], lamp.direction[0]);
    std::array<SDL_Vertex, (rays + 1) * rings.size()> vertices;
    std::array<int, rays*(rings.size() - 1) * 6> triangles;
    int vertex = 0, index = 0;
    for (int i = 0; i <= rays; ++i) {
        const double across = 2. * i / rays - 1; // -1 and 1: the edges
        const double angle = middle + across * lamp.apertureRad / 2;
        const prkos::WorldPoint way{std::cos(angle), std::sin(angle)};
        const auto at = [&](double d) {
            return prkos::WorldPoint{lamp.position.x + way.x * d, lamp.position.y + way.y * d};
        };
        double free = 0;
        while (free < rings.back() && !level.solidAt(at(free + stepM))) {
            free += stepM;
        }
        const double edge = (1 - across * across) * (1 - across * across);
        for (std::size_t k = 0; k < rings.size(); ++k) {
            const double d = std::min(rings[k], free);
            const auto p = camera.project(at(d), viewport);
            const double alpha = haze * flat * edge * std::exp(-d / fadeM) * (1 - d / rings.back());
            const auto& c = lamp.colour;
            vertices[vertex] = {{float(p.x), float(p.y)}, {c[0], c[1], c[2], float(alpha)}, {}};
            if (i > 0 && k > 0) {
                const int before = vertex - int(rings.size());
                for (int corner : {before - 1, vertex - 1, vertex, before - 1, vertex, before}) {
                    triangles[index++] = corner;
                }
            }
            ++vertex;
        }
    }
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD), "Blend the beam");
    prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()),
                                                 triangles.data(), int(triangles.size())),
                              "Draw the beam");
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "End the beam");
}

} // namespace

void Lanterns::drawBeam(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                        const std::vector<prkos::paint::Lamp>& lamps, const arena::LevelArena& level) {
    for (const auto& lamp : lamps) {
        if (lamp.carrier >= 0) {
            drawEyeBeam(renderer, camera, viewport, lamp, level);
        }
    }
}

Lanterns::Lanterns(const arena::LevelArena& level, prkos::WorldPoint startM) {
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
                        .id = std::uint64_t(i) + 3,
                        .seen = true});
    }
}

void Lanterns::gather(const play::Session& session, int carrier, const stage::Cast& cast,
                      prkos::WorldPoint originM, double rise, std::vector<prkos::paint::Lamp>& out,
                      bool solo) {
    out.clear();
    if (solo && !hung.empty()) {
        out.push_back(*std::ranges::max_element(hung, {}, &prkos::paint::Lamp::strength));
        return;
    }
    const int shown = cast.batterInstance(carrier);
    if (shown >= 0 && session.batter(carrier).frame) {
        const auto& batter = session.batter(carrier);
        const auto lights = stage::eyeLights(cast.eyeOffsetsCm(), batter.drawnPose(), originM,
                                             batter.depth.drawn(batter.blend.alpha), rise, shown);
        out.insert(out.end(), lights.begin(), lights.end());
    }
    for (std::size_t i = 0; i < hung.size(); i += stride) {
        out.push_back(hung[i]);
    }
}
} // namespace seedAndSprocket
