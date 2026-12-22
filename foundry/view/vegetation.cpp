#include "view/vegetation.hpp"
#include "graphics/graphics.hpp"
#include <algorithm>
#include <cmath>

namespace foundry {
void drawPlantOverlay(SDL_Renderer* renderer, prkos::paint::VegetationScene& scene) {
    namespace veg = prkos::vegetation;
    auto& view = scene.view;
    auto& field = scene.field;
    auto visible = veg::select(field, view);
    std::vector<SDL_Vertex> vertices;
    auto vertex = [&](veg::Vec2 p, SDL_FColor colour) {
        auto screen = (p - view.centre) * view.scale;
        vertices.push_back(
            {{float(view.width * .5 + screen.x), float(view.height * .5 + screen.y)}, colour, {}});
    };
    for (auto* patch : visible.patches[int(veg::Plane::Ground)]) {
        auto each = [&](veg::Range range, auto emit) {
            for (unsigned k = 0; k < range.count; ++k) {
                auto& s = field.sections[field.indices[range.first + k]];
                emit(s, s.root);
            }
        };
        if (view.moss) {
            each(patch->soil, [&](auto& s, auto& root) {
                const int page = int(s.firstPage) + int(root.arc / veg::cellMetres);
                int cols = field.atlasSide / veg::maskSide;
                int x =
                    page % cols * veg::maskSide + int(std::fmod(root.arc, 8.f) * (veg::maskSide - 1) / 8.f);
                int y = page / cols * veg::maskSide;
                float amount = y < field.atlasSide ? field.moss[y * field.atlasSide + x] / 255.f : 0;
                vertex({root.x, root.y + (s.row < 0 ? s.depth * amount : 0)},
                       {.36f, .51f, .18f, .72f * amount});
            });
        }
        if (view.flowers && view.coverage[size_t(patch->plane)]) {
            // Match the field shader without deforming every flower on a software canvas.
            const double height = std::max(1.65 / view.scale, field.grassHeight * 1.8);
            for (unsigned k = 0; k < patch->cover.count; ++k) {
                const auto& band = field.bands[patch->cover.first + k];
                const auto& c = band.pigment;
                veg::Vec2 a{band.x0, band.y0}, b{band.x1, band.y1}, up{0, -height};
                for (auto p : {a, b, b + up, b + up, a + up, a}) {
                    vertex(p, {c[0], c[1], c[2], 1});
                }
            }
        } else if (view.flowers) {
            for (size_t m = 0; m < patch->flowers.size(); ++m) {
                auto& model = scene.library.flowers[m];
                auto range = patch->flowers[m];
                for (unsigned j = 0; j < range.count; ++j) {
                    auto& r = field.roots[range.first + j];
                    double angle =
                        veg::bendAt(r, patch->plane, view, std::max(model.form.left, model.form.right));
                    auto pose = veg::animate(model.form, {1, view.frame.seconds, 0, angle});
                    for (auto& v : model.far) {
                        auto d = veg::deform(v, pose) * r.height;
                        vertex({r.x + d.x, r.y - d.y}, {v.colour[0], v.colour[1], v.colour[2], 1});
                    }
                }
            }
        }
        if (view.grassEnabled) {
            each(patch->grass, [&](auto& s, auto& root) {
                double bend = veg::bendAt(root, patch->plane, view, field.flexibility);
                auto p = veg::grassPoint(root, s.row, 1, bend);
                vertex(p, {.18f + .36f * s.row, .34f + .38f * s.row, .16f, 1});
            });
        }
    }
    if (!vertices.empty()) {
        checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), nullptr, 0),
                 "Draw plant overlay");
    }
}
} // namespace foundry
