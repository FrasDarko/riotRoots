// Exercise the same walk, masks, assemblies and field buffers used in play and in Foundry.
#include "prkos/level/levelBuildings.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace prkos;
namespace veg = vegetation;
void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
int stretch(double s) {
    return (s >= 7) + (s >= 15) + (s >= 21);
}
void composition(const paint::VegetationScene& scene) {
    const auto& field = scene.field;
    check(scene.view.meadow && scene.patches.size() == 1, "Missing meadow bed");
    const auto& bed = scene.patches.front().patch;
    check(bed.meadow.zones.size() == 4 && scene.assemblies.size() == 5, "Wrong recipe");
    check(!field.bands.empty() && field.sourceCount == 0, "Missing bands or duplicate field grass");
    for (auto band : field.bands) {
        double arc = bed.surface.arcAt(.5 * (band.x0 + band.x1));
        check(arc < 17.1 || arc >= 18.5, "Distant flowers filled the open path");
    }
    for (double s : {7., 8., 15., 16., 21., 24.}) {
        auto a = bed.meadow.sample(s - .00001, .68);
        auto b = bed.meadow.sample(s + .00001, .68);
        check(std::abs(a.height - b.height) < .001 && std::abs(a.density - b.density) < .001 &&
                  std::abs(a.bloom - b.bloom) < .001 && std::abs(a.warmth - b.warmth) < .001,
              "Abrupt transition at a recipe or page boundary");
    }
    std::array<std::array<int, 5>, 4> count{};
    struct Bloom {
        veg::Vec2 centre;
        double radius;
    };
    std::vector<Bloom> heads;
    size_t front = 0;
    for (auto& [cell, patches] : field.cells) {
        for (auto& patch : patches) {
            for (size_t j = 0; j < patch.flowers.size(); ++j) {
                auto& form = scene.library.flowers[j].form;
                auto range = patch.flowers[j];
                for (size_t i = range.first; i < range.first + range.count; ++i) {
                    auto& r = field.roots.at(i);
                    ++count[stretch(r.arc)][j];
                    double w = bed.depth(r.arc);
                    auto walk = bed.surface.project(r.arc, w * .5, w);
                    double z = .5 * (1 - (r.y - walk.y) / bed.surface.halfSpan);
                    check(std::abs(walk.x - r.x) < .0001 && bed.allowed(r.arc, z * w), "Detached flower");
                    check(bed.mask.coverage(int(r.arc * bed.mask.resolution),
                                            int(z * w * bed.mask.resolution)) > 0,
                          "Root outside painted area");
                    check((patch.plane == veg::Plane::Ground) == (z < .5), "Wrong side of actor");
                    if (z < .5) {
                        ++front;
                        check(r.height * (form.axis.back().y + form.flowerRadius) <= .55001,
                              "Tall foreground");
                    }
                    Bloom head{{r.x + r.height * form.axis.back().x, r.y - r.height * form.axis.back().y},
                               r.height * form.flowerRadius};
                    for (auto& other : heads) {
                        check(math::length(head.centre - other.centre) >= .859 * (head.radius + other.radius),
                              "Crowding in side projection");
                    }
                    heads.push_back(head);
                }
            }
        }
    }
    for (auto& row : count) {
        for (auto n : row) {
            std::cout << n << ' ';
        }
        std::cout << '\n';
    }
    std::cout << heads.size() << " flowers, " << front << " foreground\n";
    check(heads.size() == field.flowerCount && front && front < heads.size(), "Missing depth layer");
    check(count[0][0] > count[0][1] && count[1][1] > count[1][0] && count[3][2] > count[3][0],
          "Missing dominant species");
    check(count[2][0] + count[2][1] < count[1][1], "Clearing too dense");
    std::array<double, 4> grass{};
    std::array<int, 4> samples{};
    for (const auto& [page, slice] : bed.slices) {
        for (const auto& mesh : slice.strips.front()) {
            for (auto& v : mesh.vertices) {
                int i = stretch(v.s);
                grass[i] += v.height;
                ++samples[i];
                check(v.s < 17.1 || v.s >= 18.5, "Grass inside exclusion");
            }
        }
    }
    check(samples[0] && samples[3] && grass[0] / samples[0] < grass[3] / samples[3], "Flat grass profile");
    check(samples[2] < samples[1], "Clearing retains dense crowns");
}
void verify(const std::filesystem::path& assets) {
    auto path = assets / "levels/examples/nursery_meadow_lab.json";
    auto doc = LevelDocument::load(path);
    auto terrain =
        generateTerrain(*doc.terrain, TerrainDetail::Full, nullptr, doc.perspective, doc.contentBounds());
    BuiltGround ground(terrain->ground, castBuildings(doc, terrain));
    auto bake = [&](const LevelVegetation& settings) {
        return paint::prepareVegetation(settings, doc.terrain->seed, ground, assets, path);
    };
    auto scene = bake(doc.vegetation);
    composition(scene);
    auto& p = scene.patches.front().patch;
    auto& field = scene.field;
    auto original = field.roots;
    for (double width : {3., 8., 16., 30., 600., 3.}) {
        scene.view.scale = 1280 / width;
        scene.view.centre = {12, 0};
        auto visible = veg::select(field, scene.view);
        check(visible.visited && original == field.roots, "Camera changed roots");
        if (width == 600) {
            check(scene.view.coverage[0] && scene.view.coverage[1], "Distant coverage missing");
        }
    }
    auto again = bake(LevelDocument::parse(doc.serialize()).vegetation);
    check(original == again.field.roots && p.mask.hash() == again.patches[0].patch.mask.hash(),
          "Replay drift");
    for (const auto& [page, slice] : p.slices) {
        auto& copy = again.patches[0].patch.slices.at(page);
        check(slice.pixels == copy.pixels, "Ground cover changed after reload");
        for (size_t lod = 0; lod < slice.strips.size(); ++lod) {
            for (size_t side = 0; side < 2; ++side) {
                check(slice.strips[lod][side].vertices == copy.strips[lod][side].vertices,
                      "Grass changed after reload");
            }
        }
    }
    auto settings = doc.vegetation;
    ++settings.seed;
    auto changed = bake(settings);
    check(original != changed.field.roots && p.mask.hash() == changed.patches[0].patch.mask.hash(),
          "Seed must affect plants and preserve strokes");
    settings = doc.vegetation;
    settings.clearings.push_back({9, 12, -5, 5});
    auto cleared = bake(settings);
    for (auto r : cleared.field.roots) {
        check(r.x < 9 || r.x > 12, "Level clearing ignored");
    }
    for (auto r : original) {
        if (r.x > 20) {
            check(std::ranges::find(cleared.field.roots, r) != cleared.field.roots.end(),
                  "Distant edit drift");
        }
    }
    veg::Surface low;
    for (auto k : p.surface.line) {
        low.knots.push_back({{k.x, k.y}, .03});
    }
    for (auto& row : veg::composeMeadow(p, low, scene.library)) {
        check(row.sites.empty(), "Flowers grew through ceiling");
    }
    auto blank = p;
    blank.meadow.density = 0;
    blank.rebuild();
    for (const auto& [page, slice] : blank.slices) {
        for (auto& lod : slice.strips) {
            check(lod[0].indices.empty() && lod[1].indices.empty(), "Zero density left grass");
        }
    }
    auto open = low;
    for (auto& knot : open.knots) {
        knot.clearance = 20;
    }
    for (auto& row : veg::composeMeadow(blank, open, scene.library)) {
        check(row.sites.empty(), "Zero density left flowers");
    }
    settings = doc.vegetation;
    settings.library = "nursery.garden.json";
    auto plain = bake(settings);
    check(!plain.view.meadow && plain.patches.front().patch.meadow.zones.empty() &&
              plain.patches.front().patch.mask.hash() == p.mask.hash(),
          "Legacy planting changed");
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "Pass asset directory");
    verify(argv[1]);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
