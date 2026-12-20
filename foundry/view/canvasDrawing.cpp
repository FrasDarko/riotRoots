#include "canvasDrawing.hpp"
#include <algorithm>
#include <cmath>
namespace foundry {
void color(SDL_Renderer* renderer, SDL_Color value) {
    checkSdl(SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a), "Set the canvas color");
}
void fillSilhouette(SDL_Renderer* renderer, const std::vector<prkos::Ring>& rings,
                    const prkos::Camera& camera, const prkos::Viewport& view) {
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
                         "Fill a silhouette");
            }
        }
    }
}
} // namespace foundry
