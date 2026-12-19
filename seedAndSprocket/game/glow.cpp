#include "game/glow.hpp"

#include <array>
#include <cmath>
#include <numbers>

namespace seedAndSprocket {
void drawDisc(SDL_Renderer* renderer, SDL_FPoint centre, float radius, SDL_FColor middle, SDL_FColor rim,
              SDL_BlendMode blend) {
    constexpr int sides = 40;
    std::array<SDL_Vertex, sides + 1> vertices{};
    std::array<int, 3 * sides> triangles{};
    vertices[0] = {centre, middle, {}};
    for (int i = 0; i < sides; ++i) {
        const double a = 2 * std::numbers::pi * i / sides;
        vertices[std::size_t(i) + 1] = {
            {centre.x + radius * float(std::cos(a)), centre.y + radius * float(std::sin(a))}, rim, {}};
        triangles[std::size_t(3 * i)] = 0;
        triangles[std::size_t(3 * i + 1)] = i + 1;
        triangles[std::size_t(3 * i + 2)] = (i + 1) % sides + 1;
    }
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, blend), "Blend a disc");
    prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()),
                                                 triangles.data(), int(triangles.size())),
                              "Draw a disc");
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "Blend no more");
}
} // namespace seedAndSprocket
