#include "game/launchArrow.hpp"

#include "prkos/platform/sdl.hpp"

#include <array>
#include <cmath>

namespace seedAndSprocket {
namespace {
/// Metres: from the enemy's centre to the tail, the shaft, the head, and half their widths.
constexpr double gapM = .28, shaftM = 1.15, headM = .62, shaftHalfM = .13, headHalfM = .42;
/// How far the outline stands out, and how far the arrow beats along its way.
constexpr double outlineM = .045, beatM = .06;
} // namespace

void drawLaunchArrow(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                     prkos::WorldPoint from, prkos::math::Vec2 direction, double seconds) {
    const double start = gapM + beatM * (1 + std::sin(seconds * 7));
    // `grow` metres wider all round.
    const auto arrow = [&](double grow, SDL_FColor tail, SDL_FColor tip) {
        const double tailAt = start - grow, neck = start + shaftM, end = neck + headM;
        const auto at = [&](double along, double across, SDL_FColor colour) {
            const auto p = camera.project({from.x + direction.x * along - direction.y * across,
                                           from.y + direction.y * along + direction.x * across},
                                          viewport);
            return SDL_Vertex{{float(p.x), float(p.y)}, colour, {}};
        };
        const double half = shaftHalfM + grow, wide = headHalfM + 1.7 * grow;
        const std::array<SDL_Vertex, 7> corners{at(tailAt, -half, tail),     at(tailAt, half, tail),
                                                at(neck, half, tip),         at(neck, -half, tip),
                                                at(neck - grow, -wide, tip), at(neck - grow, wide, tip),
                                                at(end + 1.7 * grow, 0, tip)};
        constexpr std::array<int, 9> triangles{0, 1, 2, 0, 2, 3, 4, 5, 6};
        prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, corners.data(), int(corners.size()),
                                                     triangles.data(), int(triangles.size())),
                                  "Draw the launch arrow");
    };
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Blend the arrow");
    arrow(outlineM, {.16f, .07f, .02f, .55f}, {.16f, .07f, .02f, .9f});
    arrow(0, {1, .62f, .16f, .55f}, {1, .88f, .4f, 1});
}
} // namespace seedAndSprocket
