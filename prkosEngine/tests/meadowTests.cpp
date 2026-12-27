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
void distribution() {
    grass::Patch p;
    p.surface.line = {{0, 0}, {40, 0}};
    p.bed.gaps.push_back({3, 4, 0, 2});
    for (int i = 0; i < 3; ++i) {
        p.style = grass::preset(i);
        p.bed.region = p.style.profile->defaults;
        p.rasterize();
        auto& m = *p.bed.region;
        std::cout << p.style.id << " target " << m.target() << " actual " << p.tallFraction() << '\n';
        check(std::abs(p.tallFraction() - m.target()) < .05, "Coverage outside tolerance");
        check(!p.cover.bits(55, 4), "Reserved gap filled");
    }
    p.mesh();
    std::array<size_t, 6> layers{};
    for (auto& [key, slice] : p.slices) {
        layers[0] += slice.base.indices.size();
        for (auto& mesh : slice.strips[1])
            for (auto& v : mesh.vertices) {
                ++layers[v.height == 0                     ? 2
                         : v.u >= 10                       ? 5
                         : v.u >= 8                        ? 4
                         : v.depth < .04 && v.height < .13 ? 1
                                                           : 3];
                check(!(v.s > 3.001 && v.s < 3.999), "Layer extends into exclusion");
                if (v.u >= 8 && v.u < 10)
                    check(v.depth >= .70f, "Rosette in front of player");
            }
    }
    for (auto count : layers)
        check(count != 0, "Layer is empty");
    int threshold = p.bed.region->threshold;
    auto far = p.mask.pages.at({4, 0}).bits;
    auto stamp = grass::stamp(1, {}, 7.98, .8);
    stamp.erase = true;
    p.append(stamp);
    stamp.erase = false;
    ++stamp.id;
    p.append(stamp);
    check(p.bed.region->threshold == threshold && p.mask.pages.at({4, 0}).bits == far, "Remote grass moved");
    check(!p.mask.bits(128, 12) && !p.cover.bits(128, 12), "Manual exclusion lost");
    auto hash = p.mask.hash();
    p.rasterize();
    check(p.mask.hash() == hash, "Local replay mismatch");
    p.bed.region->outline = {{0, 0}, {1, 0}, {1, 1}};
    p.bed.region->landings = {.5};
    p.rasterize();
    check(!p.cover.bits(30, 8) && p.cover.bits(12, 2) && p.landing(.5) == 0, "Polygon or landing");
}
void sharedProfiles(const std::filesystem::path& directory) {
    grass::AtlasCache cache;
    std::shared_ptr<const grass::Atlas> original, output;
    auto first = grass::load(directory / "pitoma.grass.json", cache, original);
    check(first.profile && original && original->size() == grass::atlasBytes, "Missing shared atlas");
    for (auto name : {"bujna.grass.json", "divlja.grass.json"}) {
        auto style = grass::load(directory / name, cache, output);
        check(style.profile && style.id != first.id && original == output && cache.size() == 1,
              "Shared bytes must preserve distinct profiles");
    }
    cache.begin()->second = std::make_shared<grass::Atlas>(grass::atlasBytes, 0);
    bool rejected = false;
    try {
        grass::load(directory / "bujna.grass.json", cache, output);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    check(rejected && output == original, "A cached atlas still needs a matching checksum");
}
// The palette is a choice of one bed: it survives the level file, reaches that bed's patch alone and leaves
// its geometry as it was.
void palettes(const std::filesystem::path& assets) {
    const auto spring = grass::loadPalette(assets / "vegetation/spring-meadow.palette.json");
    check(spring == grass::Palette{0x38583d, 0x71964b, 0xbed66d, .70, .55, .08}, "Spring Meadow changed");
    bool rejected = false;
    try {
        grass::loadPalette(assets / "vegetation/meadow.garden.json");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    check(rejected, "Another file taken for a palette");

    auto path = assets / "levels/demos/three-rooms.json";
    auto doc = LevelDocument::load(path);
    check(LevelDocument::parse(doc.serialize()).vegetation == doc.vegetation, "Palette did not survive load");
    for (auto name : {"../spring-meadow.palette.json", "meadow.grass.json"}) {
        auto wrong = doc;
        wrong.vegetation.patches.front().palette = name;
        rejected = false;
        try {
            LevelDocument::parse(wrong.serialize());
        } catch (const std::exception&) {
            rejected = true;
        }
        check(rejected, "Palette outside the assets accepted");
    }
    auto terrain =
        generateTerrain(*doc.terrain, TerrainDetail::Full, nullptr, doc.perspective, doc.contentBounds());
    BuiltGround ground(terrain->ground, castBuildings(doc, terrain));
    auto bake = [&] {
        return paint::prepareVegetation(doc.vegetation, doc.terrain->seed, ground, assets, path);
    };
    const auto painted = bake();
    for (const auto& object : painted.patches) {
        check(object.patch.palette.has_value() == (object.patch.bed.id == "before-the-hall"),
              "Palette on the wrong bed");
    }
    doc.vegetation.patches.front().palette.clear();
    const auto plain = bake();
    check(painted.patches.size() == plain.patches.size() && !plain.patches.front().patch.palette,
          "Palette without a bed");
    for (const auto& [page, slice] : painted.patches.front().patch.slices) {
        const auto& other = plain.patches.front().patch.slices.at(page);
        check(slice.pixels == other.pixels, "A palette changed the ground");
        for (size_t lod = 0; lod < slice.strips.size(); ++lod) {
            for (size_t side = 0; side < 2; ++side) {
                check(slice.strips[lod][side].vertices == other.strips[lod][side].vertices,
                      "A palette changed the clumps");
            }
        }
    }
    // Half covered texels count half: the mean is over what is leaf.
    grass::Atlas atlas(grass::atlasBytes, 0);
    atlas[0] = 200, atlas[1] = 100, atlas[2] = 200;
    atlas[4] = 100, atlas[5] = 20;
    check(std::abs(grass::meanLight(atlas, 6) - (100 * 1.08 + 20 * .78) / 300) < 1e-12, "Mean light");
}
void verify(const std::filesystem::path& assets) {
    sharedProfiles(assets / "vegetation");
    palettes(assets);
    distribution();
    auto path = assets / "levels/examples/nursery_meadow_lab.json";
    auto doc = LevelDocument::load(path);
    auto migrated = doc;
    auto& region = migrated.vegetation.patches.front().region.emplace();
    region.threshold = 81;
    region.landings = {1., 8.};
    region.outline = {{{0, 0}}, {{2, 1}}, {{4, 0}}};
    check(LevelDocument::parse(migrated.serialize()).vegetation.patches.front().region == region,
          "Meadow region did not survive load");
    check(!LevelDocument::parse(doc.serialize()).vegetation.patches.front().region, "Unexpected migration");
    region.front = region.back = 0;
    check(region.frontWeight() == .35 && region.target() == .75, "Distribution defaults");
    region.tall = 1.01;
    check(!grass::valid(region), "Invalid coverage");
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
