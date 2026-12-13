#include "terrainCanvas.hpp"
namespace foundry {
void drawScaleProxy(SDL_Renderer* renderer, const riot::Camera& camera, const riot::Viewport& view,
                    riot::WorldPoint contact) {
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
void projectTerrain(const riot::legacyTerrain::Mesh& mesh, const riot::Camera& camera, const riot::Viewport& view,
                    bool diagnostics, std::vector<SDL_Vertex>& vertices, riot::legacyTerrain::Depth depth) {
    const double scale = camera.pixelsPerMeter(view);
    const auto top = camera.unproject({0, 0}, view),
               bottom = camera.unproject({double(view.pixelWidth), double(view.pixelHeight)}, view);
    const auto bounds = mesh.bounds;
    if (bounds.left > bottom.x || bounds.right < top.x || bounds.top > bottom.y || bounds.bottom < top.y) {
        return;
    }
    // Subtract the view origin before narrowing to float so distant land keeps local precision.
    // Submit only actual rock and recessed faces in the clean silhouette. Open lenses show the canvas.
    using riot::legacyTerrain::Layer;
    auto emit = [&](const riot::legacyTerrain::Strip& strip, SDL_FColor color) {
        auto vertex = [&](riot::WorldPoint p) {
            return SDL_Vertex{{float((p.x - top.x) * scale), float((p.y - top.y) * scale)}, color, {}};
        };
        const auto a = vertex(strip.a), c = vertex(strip.c);
        vertices.insert(vertices.end(), {a, vertex(strip.b), c, a, c, vertex(strip.d)});
    };
    for (const auto& strip : mesh.strips) {
        if (strip.layer == Layer::Through && !diagnostics) {
            continue;
        }
        SDL_FColor color{.73f, .69f, .62f, 1};
        if (strip.layer == Layer::Recess) {
            color = {.38f, .36f, .33f, 1};
        }
        if (diagnostics && strip.layer == Layer::Through) {
            color = {.16f, .22f, .24f, 1};
        }
        if (diagnostics && strip.layer == Layer::Support) {
            color = {.38f, .62f, .60f, 1};
        }
        emit(strip, color);
    }
    if (depth != riot::legacyTerrain::Depth::None && !mesh.surface.empty()) {
        auto previous = riot::legacyTerrain::treatedDepth(mesh.surface.front(), depth);
        for (auto station : std::span(mesh.surface).subspan(1)) {
            const auto next = riot::legacyTerrain::treatedDepth(station, depth);
            const auto a = previous.contact, b = next.contact;
            emit({{a.x, a.y - previous.rearM}, {b.x, b.y - next.rearM}, b, a, Layer::Rock},
                 diagnostics ? SDL_FColor{.43f, .51f, .77f, 1} : SDL_FColor{.62f, .59f, .54f, 1});
            emit({a, b, {b.x, b.y + next.frontM}, {a.x, a.y + previous.frontM}, Layer::Rock},
                 diagnostics ? SDL_FColor{.81f, .45f, .52f, 1} : SDL_FColor{.84f, .79f, .68f, 1});
            previous = next;
        }
    }
}
void projectRock(std::span<const std::array<riot::WorldPoint, 3>> triangles, const riot::Camera& camera,
                 const riot::Viewport& view, std::vector<SDL_Vertex>& vertices) {
    for (const auto& triangle : triangles) {
        for (auto point : triangle) {
            auto p = camera.project(point, view);
            vertices.push_back({{float(p.x), float(p.y)}, {.73f, .69f, .62f, 1}, {}});
        }
    }
}
} // namespace foundry
