#include "view/meadow.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <imgui.h>

namespace nursery {
namespace {
using veg::Vec2;
void sky(ImDrawList& list, ImVec2 a, ImVec2 b) {
    auto top = IM_COL32(69, 142, 163, 255), bottom = IM_COL32(252, 231, 173, 255);
    list.AddRectFilledMultiColor(a, b, top, top, bottom, bottom);
    float h = b.y - a.y;
    ImVec2 sun{a.x + (b.x - a.x) * .74f, a.y + .19f * h};
    for (int i = 14; i > 0; --i) {
        list.AddCircleFilled(sun, h * (.05f + i * .014f), IM_COL32(255, 232, 160, 8), 64);
    }
    list.AddCircleFilled(sun, .054f * h, IM_COL32(255, 246, 196, 255), 64);
}
struct Plot {
    ImDrawList& list;
    const veg::View& view;
    veg::Projection projection;
    ImVec2 mid;
    ImVec2 at(Vec2 p) const {
        auto q = (p - projection.centre) * projection.scale;
        return {mid.x + float(q.x), mid.y + float(q.y)};
    }
    void software(const veg::Field& field, const veg::Library& library, const veg::Patch& patch) {
        auto plane = patch.plane;
        auto& frame = view.frame;
        if (view.soil) {
            for (unsigned k = 0; k < patch.soil.count; k += 6) {
                auto vertex = [&](int j) {
                    return field.sections[field.indices[patch.soil.first + k + j]].root;
                };
                auto a = vertex(0), b = vertex(1);
                auto l = at({a.x, a.y}), r = at({b.x, b.y});
                float bottom = mid.y + view.height * .5f;
                list.AddQuadFilled(l, r, {r.x, bottom}, {l.x, bottom},
                                   plane == veg::Plane::Back     ? IM_COL32(68, 116, 107, 255)
                                   : plane == veg::Plane::Ground ? IM_COL32(78, 61, 51, 255)
                                                                 : IM_COL32(28, 44, 45, 255));
                if (view.moss) {
                    auto edge = [&](unsigned index, ImVec2 p) {
                        auto& v = field.sections[index];
                        auto& root = v.root;
                        int page = int(v.firstPage) + int(root.arc / veg::cellMetres);
                        int columns = field.atlasSide / veg::maskSide;
                        int x = (page % columns) * veg::maskSide +
                                int(std::fmod(root.arc, 8.f) / 8 * (veg::maskSide - 1));
                        int y = page / columns * veg::maskSide;
                        if (y < field.atlasSide) {
                            p.y += float(.26 * projection.scale * veg::growthAt(root, frame.growth) *
                                         field.moss[y * field.atlasSide + x] / 255.);
                        }
                        return p;
                    };
                    auto j = patch.soil.first + k;
                    list.AddQuadFilled(l, r, edge(field.indices[j + 1], r), edge(field.indices[j], l),
                                       IM_COL32(113, 153, 69, 255));
                }
            }
        }
        if (frame.growth <= patch.activation) {
            return;
        }
        if (view.flowers && view.coverage[int(plane)]) {
            for (unsigned j = 0; j < patch.cover.count; ++j) {
                const auto& band = field.bands[patch.cover.first + j];
                const auto c = band.pigment;
                auto l = at({band.x0, band.y0}), r = at({band.x1, band.y1});
                float h = float(std::max(1.65, projection.scale * field.grassHeight * 1.8)) *
                          float(veg::growthAt(veg::Root{.activation = band.activation}, frame.growth));
                list.AddQuadFilled(l, r, {r.x, r.y - h}, {l.x, l.y - h}, ImColor(c[0], c[1], c[2]));
            }
        } else if (view.flowers) {
            for (size_t m = 0; m < patch.flowers.size(); ++m) {
                auto& model = library.flowers[m];
                auto range = patch.flowers[m];
                for (unsigned j = 0; j < range.count; ++j) {
                    auto& r = field.roots[range.first + j];
                    auto pose = veg::animate(model.form, {veg::growthAt(r, frame.growth), frame.seconds, 0,
                                                          veg::bendAt(r, plane, view, .4)});
                    const auto& mesh = view.detailed[int(plane)][m] ? model.near : model.far;
                    auto p = [&](size_t k) {
                        auto v = veg::deform(mesh[k], pose);
                        return at({r.x + v.x * r.height, r.y - v.y * r.height});
                    };
                    for (size_t k = 0; k < mesh.size(); k += 3) {
                        auto c = mesh[k].colour;
                        list.AddTriangleFilled(p(k), p(k + 1), p(k + 2), ImColor(c[0], c[1], c[2]));
                    }
                }
            }
        }
        if (!view.grassEnabled) {
            return;
        }
        auto point = [&](const veg::Root& r, double row) {
            return at(veg::grassPoint(r, row, frame.growth, veg::bendAt(r, plane, view, field.flexibility)));
        };
        auto mode = view.grass == veg::Grass::Automatic ? view.previous[int(plane)] : view.grass;
        if (mode == veg::Grass::Strip) {
            for (unsigned k = 0; k < patch.grass.count; k += 3) {
                auto v = [&](int j) {
                    auto& s = field.sections[field.indices[patch.grass.first + k + j]];
                    return point(s.root, s.row);
                };
                list.AddTriangleFilled(v(0), v(1), v(2), IM_COL32(107, 162, 70, 255));
            }
        } else {
            auto range = mode == veg::Grass::Blades ? patch.blades : patch.tufts;
            for (unsigned j = 0; j < range.count; ++j) {
                auto root = field.roots[range.first + j];
                int blades = mode == veg::Grass::Blades ? 1 : 10;
                for (int n = 0; n < blades; ++n) {
                    auto r = root;
                    r.x += (n - (blades - 1) * .5f) * .01f;
                    float variation = std::fmod((r.arc + n) * 129.87f, 1.f);
                    r.height *= .55f + variation * .45f;
                    auto a = point(r, 0), b = point(r, 1);
                    float w = float(projection.scale * .014 * veg::growthAt(root, frame.growth));
                    b.x +=
                        float((variation - .5) * .11 * projection.scale * veg::growthAt(root, frame.growth));
                    list.AddTriangleFilled(
                        {a.x - w, a.y}, {a.x + w, a.y}, b,
                        IM_COL32(69 + int(variation * 105), 121 + int(variation * 56), 62, 255));
                }
            }
        }
    }
};
} // namespace
void Meadow::open(const std::filesystem::path& path) {
    library = veg::loadLibrary(path);
    imported = true;
    revision = 0;
}
bool Meadow::prepare(const Studio& studio, bool wait) {
    auto ready = [&] {
        return wait || building.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    };
    if (!revision || (!imported && revision != studio.revision) || wasLong != longField || wasFlat != flat) {
        // Discard a superseded result before starting another job. Only the video thread uploads data.
        if (building.valid()) {
            if (!ready()) {
                return false;
            }
            building.get();
        }
        building =
            std::async(std::launch::async, [models = imported ? library : veg::Library{}, load = !imported,
                                            current = studio.species, folder = examples, ground = flat,
                                            large = longField, space = room, water = moisture]() mutable {
                if (load) {
                    auto aster = veg::load(folder / "aster.plant.json");
                    std::vector<veg::Species> plants{current};
                    if (aster.id != current.id) {
                        plants.push_back(aster);
                    }
                    models = veg::makeLibrary(plants);
                }
                auto planted = veg::plantField(models, large ? veg::longMeadow(space, water)
                                                             : veg::meadow(ground, space, water));
                return Prepared{std::move(models), std::move(planted)};
            });
        revision = studio.revision;
        wasFlat = flat;
        wasLong = longField;
    }
    if (building.valid()) {
        if (!ready()) {
            return false;
        }
        revision = 0;
        auto readyField = building.get();
        library = std::move(readyField.models);
        field = std::move(readyField.field);
        if (renderer) {
            renderer->upload(library, field);
        }
        revision = studio.revision;
    }
    return true;
}
void Meadow::draw(Studio& studio, float width, float height) {

    view.width = std::max(1, int(width));
    view.height = std::max(1, int(height));
    view.scale = width / 8 * camera.zoom;
    view.frame = studio.frame;
    auto& list = *ImGui::GetWindowDrawList();
    auto a = ImGui::GetCursorScreenPos();
    ImVec2 b{a.x + width, a.y + height}, mid{a.x + width * .5f, a.y + height * .5f};
    if (!camera.placed) {
        view.centre.y = -height * .06 / view.scale;
    }

    ImGui::InvisibleButton("Field", {width, height});
    auto& io = ImGui::GetIO();
    bool hovered = ImGui::IsItemHovered();
    const auto delta = ImGui::IsItemActive() ? io.MouseDelta : ImVec2{};
    camera.centre = {view.centre.x, view.centre.y};
    camera.move(view.width, view.height, width / 8, {io.MousePos.x - a.x, io.MousePos.y - a.y},
                hovered ? io.MouseWheel : 0, {delta.x, delta.y}, .002, 128);
    view.centre = {camera.centre.x, camera.centre.y};
    view.scale = width / 8 * camera.zoom;
    bool touch = hovered && ImGui::IsMouseDown(ImGuiMouseButton_Right);
    auto centre = view.centre;
    view.contacts[0] = {{centre.x, 0}, 1.6, view.frame.contact};
    view.contacts[1] = touch ? veg::Contact{{centre.x + (io.MousePos.x - mid.x) / view.scale,
                                             centre.y + (io.MousePos.y - mid.y) / view.scale},
                                            1.1,
                                            .85}
                             : veg::Contact{};
    list.PushClipRect(a, b, true);
    sky(list, a, b);
    if (renderer) {
        auto* image = renderer->draw(field, view);
        list.AddImage(ImTextureID(image), a, b);
        auto stats = renderer->stats();
        visited = stats.visited;
        sources = stats.sources;
        draws = stats.draws;
        triangles = stats.triangles;
        bytes = stats.staticBytes;
    } else {
        auto visible = veg::select(field, view);
        visited = visible.visited;
        sources = visible.sources;
        auto flags = list.Flags;
        list.Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (int i = 0; i < 3; ++i) {
            Plot plot{list, view, veg::project(view, veg::Plane(i)), mid};
            for (auto* patch : visible.patches[i]) {
                plot.software(field, library, *patch);
            }
        }
        list.Flags = flags;
    }
    if (grid) {
        for (int x = 0; x <= (longField ? 3000 : 100); x += 8) {
            float screen = mid.x + float((x - view.centre.x) * view.scale);
            list.AddLine({screen, a.y}, {screen, b.y}, IM_COL32(240, 255, 215, 101));
        }
    }
    if (touch) {
        list.AddCircle(io.MousePos, float(1.1 * view.scale), IM_COL32(245, 255, 228, 190), 64, 1.5f);
    }
    char line[128];
    std::snprintf(line, sizeof(line), "  %s    /    %.1f m    /    %.2f px/m    /    %s  ",
                  longField ? "3 km test"
                  : flat    ? "100 m test"
                            : "Meadow",
                  view.centre.x, view.scale,
                  !view.flowers || !field.flowerCount                ? "Grass"
                  : view.coverage[1]                                 ? "Coverage"
                  : !view.detailed[1].empty() && view.detailed[1][0] ? "Full"
                                                                     : "Reduced");
    auto label = ImGui::CalcTextSize(line);
    list.AddRectFilled({a.x + 14, a.y + 14}, {a.x + 14 + label.x, a.y + 26 + label.y},
                       IM_COL32(17, 34, 32, 211), 5);
    list.AddText({a.x + 14, a.y + 20}, IM_COL32(231, 245, 226, 255), line);
    list.PopClipRect();
}
} // namespace nursery
