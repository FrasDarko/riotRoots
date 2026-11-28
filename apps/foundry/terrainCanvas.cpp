#include "terrainCanvas.hpp"
namespace foundry {
void projectTerrain(const riot::terrain::Mesh& mesh, const riot::Camera& camera, const riot::Viewport& view,
                    bool diagnostics, std::vector<SDL_Vertex>& vertices) {
    const double scale = camera.pixelsPerMeter(view);
    const auto top = camera.unproject({0, 0}, view),
               bottom = camera.unproject({double(view.pixelWidth), double(view.pixelHeight)}, view);
    const auto b = mesh.bounds;
    if (b.left > bottom.x || b.right < top.x || b.top > bottom.y || b.bottom < top.y) {
        return;
    }
    // Subtract the view origin before narrowing to float so distant land keeps local precision.
    // Submit only actual rock and recessed faces in the clean silhouette. Open lenses show the canvas.
    using riot::terrain::Layer;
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
        auto vertex = [&](riot::WorldPoint p) {
            return SDL_Vertex{{float((p.x - top.x) * scale), float((p.y - top.y) * scale)}, color, {}};
        };
        const auto a = vertex(strip.a), c = vertex(strip.c);
        vertices.insert(vertices.end(), {a, vertex(strip.b), c, a, c, vertex(strip.d)});
    }
}
} // namespace foundry
