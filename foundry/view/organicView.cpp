#include "organicView.hpp"
#include <algorithm>
#include <cmath>
namespace foundry {
using prkos::organic::Ring;
void color(SDL_Renderer* renderer, SDL_Color value) {
    checkSdl(SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a), "Set lab color");
}
void label(SDL_Renderer* renderer, float x, float y, const char* text) {
    checkSdl(SDL_RenderDebugText(renderer, x, y, text), "Draw lab label");
}
void fillSilhouette(SDL_Renderer* renderer, const std::vector<Ring>& rings, const prkos::Camera& camera,
                    const prkos::Viewport& view) {
    // Sample at pixel centers (row + 0.5). Include the upper endpoint and exclude the lower one
    // in drawable coordinates so a shared vertex contributes once when the contour crosses the row.
    std::vector<std::vector<double>> rows(view.pixelHeight);
    for (const auto& ring : rings) {
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = camera.project(ring[i], view),
                       b = camera.project(ring[(i + 1) % ring.size()], view);
            const int first =
                int(std::clamp(std::ceil(std::min(a.y, b.y) - .5), 0., double(view.pixelHeight)));
            const int end = int(std::clamp(std::ceil(std::max(a.y, b.y) - .5), 0., double(view.pixelHeight)));
            for (int row = first; row < end; ++row) {
                rows[row].push_back(a.x + (b.x - a.x) * (row + .5 - a.y) / (b.y - a.y));
            }
        }
    }
    // Pair all rings together by parity, so internal openings reveal the canvas.
    for (int row = 0; row < view.pixelHeight; ++row) {
        auto& edges = rows[row];
        std::sort(edges.begin(), edges.end());
        for (size_t i = 1; i < edges.size(); i += 2) {
            const double left = std::max(0., std::ceil(edges[i - 1] - .5)),
                         right = std::min(double(view.pixelWidth - 1), std::ceil(edges[i] - .5) - 1);
            if (left <= right) {
                checkSdl(SDL_RenderLine(renderer, float(left), float(row), float(right), float(row)),
                         "Fill organic silhouette");
            }
        }
    }
}
void drawScaleProxy(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                    prkos::WorldPoint contact) {
    const auto foot = camera.project(contact, view);
    const float ppm = float(camera.pixelsPerMeter(view));
    auto part = [&](float x, float up, float width, float height) {
        const SDL_FRect rect{float(foot.x) + x * ppm, float(foot.y) - up * ppm, width * ppm, height * ppm};
        SDL_RenderFillRect(renderer, &rect);
    };
    SDL_SetRenderDrawColor(renderer, 76, 109, 119, 255);
    part(-.09f, 1.75f, .18f, .23f);
    part(-.16f, 1.52f, .32f, .70f);
    part(-.13f, .82f, .10f, .82f);
    part(.03f, .82f, .10f, .82f);
}
const char* reasonText(std::string_view reason) {
    if (reason == "no-anchor") {
        return "Platform has no reachable bearing";
    }
    if (reason == "span") {
        return "Available bearings cannot span this deck";
    }
    if (reason == "reserved-deck") {
        return "Deck intersects reserved space";
    }
    if (reason == "reserved-support") {
        return "Support intersects reserved space";
    }
    if (reason == "shallow") {
        return "Insufficient height for a support";
    }
    if (reason == "missing-anchor") {
        return "Required bearing was not used";
    }
    if (reason == "ground-obstruction") {
        return "Platform support would enter solid ground";
    }
    if (reason == "organic-budget") {
        return "Assembly exceeds 4.2 item budget";
    }
    if (reason == "organic-range") {
        return "Rounded profile exceeds 4.2 limits";
    }
    return "Unresolved support";
}
} // namespace foundry
