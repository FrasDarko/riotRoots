#include "prkos/procgen/construction/library.hpp"
#include "studio/navigation.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <numbers>
#include <stdexcept>

namespace {
using namespace prkos::construction;
void check(bool valid, const char* why) {
    if (!valid) {
        throw std::runtime_error(why);
    }
}
template <class F> void reject(F attempt) {
    try {
        attempt();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Bad input accepted");
}
void navigation() {
    nursery::Navigation camera;
    camera.centre = {1.2, -.8};
    for (double steps : {1., -2., 5., 500., -500.}) {
        auto x = camera.centre.x + 155 / (300. * camera.zoom);
        auto y = camera.centre.y - 57 / (300. * camera.zoom);
        camera.move(800, 600, 300, {555, 243}, steps, {}, .1, 512);
        check(std::abs(x - camera.centre.x - 155 / (300. * camera.zoom)) < 1e-5 &&
                  std::abs(y - camera.centre.y + 57 / (300. * camera.zoom)) < 1e-5,
              "Wheel moved the anchor");
    }
}
void lobes(const Library& lib, std::span<const Material> materials) {
    Recipe leaf;
    leaf.length = 1;
    leaf.radius = .2;
    leaf.widths = {1, 1, 1};
    leaf.order = {Modifier::Lobes, Modifier::Depth};
    leaf.lobes = {4, .8f, .22f};
    check(decodeRecipe(encodeRecipe(leaf)) == leaf, "Lobe parameters lost");
    const auto shape = lib.prepare(leaf, materials, {}, 32);
    check(shape.full.triangleCount() > shape.reduced.triangleCount(), "Lobed leaf detail");
    // Measure both sides at a single cross section, independent of vertex splitting.
    auto radii = [](const auto& model) {
        std::array<double, 2> result{};
        const double t = (1 - std::cos(std::numbers::pi * 36 / 80)) * .5;
        for (const auto& v : model.vertices) {
            double x = v.position[0];
            if (std::abs(v.position[1] - t) < .00001) {
                result[x > 0] = std::max(result[x > 0], std::abs(x));
            }
        }
        return result;
    };
    const auto section = radii(shape.full);
    check(section[0] > 0 && section[1] > 0 && std::abs(section[0] - section[1]) > .015, "Missing stagger");
    leaf.lobes.offset *= -1;
    const auto opposite = radii(lib.prepare(leaf, materials, {}, 32).full);
    check(std::abs(opposite[0] - section[1]) < 1e-6 && std::abs(opposite[1] - section[0]) < 1e-6,
          "Stagger must swap sides");
    leaf.lobes.depth = 0;
    const auto plain = lib.prepare(leaf, materials, {}, 32);
    check(plain.full.triangleCount() < shape.full.triangleCount(), "Zero depth added geometry");
    for (auto geometry : {"profile", "loft", "ellipsoid"}) {
        leaf.geometry = geometry;
        leaf.lobes = {8, .9f, .5f};
        const auto surface = lib.prepare(leaf, materials, {}, 32);
        for (const auto& v : surface.full.vertices) {
            check(std::isfinite(v.position[0]) && std::isfinite(v.normal[0]), "Invalid lobe surface");
        }
    }
    leaf.lobes.count = 9;
    reject([&] { lib.validate(leaf, materials); });
    leaf.lobes = {2, .98f, 0};
    reject([&] { lib.validate(leaf, materials); });
    leaf.lobes = {2, .5f, -.51f};
    reject([&] { lib.validate(leaf, materials); });
}
void anatomy(const Library& lib, std::span<const Material> materials) {
    Recipe leaf;
    leaf.order = {Modifier::Lobes, Modifier::Depth, Modifier::Twist, Modifier::Bend};
    leaf.anatomy = {Venation::Pinnate, 5, .55f, .42f, .12f};
    leaf.stack = {{Channel::Pigment, Mask::Veins, Blend::Screen, .72f, .9f},
                  {Channel::Height, Mask::Veins, Blend::Replace, .48f, .88f},
                  {Channel::Roughness, Mask::Noise, Blend::Multiply, .75f, .5f, {.4f, 0, 0}},
                  {Channel::Thickness, Mask::Edge, Blend::Replace, 1, .4f, {0, 0, 0}}};
    check(decodeRecipe(encodeRecipe(leaf)) == leaf, "Lost anatomy or layers");
    check(mapSize(78) == 128 && mapSize(160) == 256 && mapSize(320) == 512 && mapSize(1200) == 1024,
          "Map tiers");
    auto key = mapRecipe(leaf);
    auto small = bake(key, materials, {}, 128);
    auto large = bake(key, materials, {}, 512);
    check(small.images.size() == 1 && large.images.size() == 3 && large.images[0].width == 256 &&
              large.materials.front().normalImage == 1 && large.materials.front().metallicRoughnessImage == 2,
          "Map packing");
    auto fine = key;
    fine.stack.push_back({Channel::Occlusion, Mask::Base, Blend::Replace, 1, .6f, {.6f, 0, 0}});
    fine.stack.push_back({Channel::Height, Mask::Fibres, Blend::Replace, .3f, .6f, {.6f, 0, 0}});
    fine.stack.push_back({Channel::Pigment, Mask::Folds, Blend::Multiply, .1f, .6f, {.6f, 0, 0}});
    auto micro = bake(fine, materials, {}, 512);
    check(micro.images.size() == large.images.size() && micro.images[2].encoded[3] < 160 &&
              micro.images[2].encoded.back() == 255 && micro.images[1].encoded != large.images[1].encoded,
          "Packed contact and fibre detail");
    check(bake(fine, materials, {}, 128).images.size() == 1 && decodeRecipe(encodeRecipe(fine)) == fine,
          "Surface detail LOD");
    const auto& normal = large.images[1].encoded;
    const auto& property = large.images[2].encoded;
    check(property[0] < 10 && property[128 * 4] > 240, "Thickness mask");
    bool relief = false;
    for (size_t i = 0; i < normal.size(); i += 4) {
        double x = normal[i] / 127.5 - 1, y = normal[i + 1] / 127.5 - 1, z = normal[i + 2] / 127.5 - 1;
        check(z > 0 && std::abs(x * x + y * y + z * z - 1) < .017, "Non-unit normal");
        relief |= std::abs(x) > .05;
    }
    check(relief, "Missing relief");
    auto a = lib.prepare(leaf, materials, {}, 32, false);
    leaf.twist = -72;
    leaf.bend = -.3;
    leaf.layers.opacity = .6f;
    auto b = lib.prepare(leaf, materials, {}, 32, false);
    check(a.full.images.empty() && a.reduced.images.empty() && mapRecipe(leaf) == key,
          "Pose or opacity split the cache");
    check(a.full.indices.size() == b.full.indices.size(), "Anatomy changed topology");
    for (size_t i = 0; i < a.full.indices.size(); ++i) {
        check(a.full.vertices[a.full.indices[i]].uv == b.full.vertices[b.full.indices[i]].uv, "UV drift");
    }
    leaf.lobes.offset *= -1;
    check(mapRecipe(leaf) != key &&
              bake(leaf, materials, {}, 512).images[0].encoded != large.images[0].encoded,
          "Branch endpoints ignored stagger");
    leaf.anatomy.type = Venation::Parallel;
    auto parallel = bake(leaf, materials, {}, 512);
    check(parallel.images.front().width == 128 &&
              parallel.images[1].encoded == bake(mapRecipe(leaf), materials, {}, 512).images[1].encoded,
          "Parallel blades must share relief");
    leaf.stack = {{Channel::Pigment, Mask::All, Blend::Replace, 1, 1, {1, 0, 0}},
                  {Channel::Pigment, Mask::All, Blend::Multiply, 1, 1, {0, 1, 0}}};
    check(bake(leaf, materials, {}, 256).images[0].encoded[0] == 0, "Multiply");
    std::ranges::reverse(leaf.stack);
    auto colour = bake(leaf, materials, {}, 256);
    check(colour.images.size() == 1 && colour.images[0].encoded[0] == 255, "Layer order");
    reject([&] { bake(leaf, materials, {}, 4096); });
    leaf.stack[0].reach = 0;
    reject([&] { encodeRecipe(leaf); });
    leaf.stack.clear();
    leaf.anatomy.branches = 0;
    reject([&] { lib.validate(leaf, materials); });
}
void run(const std::filesystem::path& assets, const std::filesystem::path& output) {
    Library lib;
    const auto mats = loadMaterials(assets / "materials/surfaces.json");
    lobes(lib, mats);
    anatomy(lib, mats);
    auto recipe = loadRecipe(assets / "vegetation/leaf.construction.json", lib, mats);
    auto original = lib.prepare(recipe, mats);
    auto painted = recipe;
    painted.layers.spot = .98f;
    painted.layers.reach = .46f;
    painted.layers.veins = .28f;
    painted.layers.opacity = .85f;
    check(decodeRecipe(encodeRecipe(painted)) == painted, "Layer round trip");
    auto marked = lib.prepare(painted, mats, {}, 40);
    const auto& pixels = marked.full.images[0].encoded;
    check(pixels == marked.reduced.images[0].encoded && pixels != original.full.images[0].encoded,
          "Pigment layers changed with resolution or had no effect");
    check(pixels[64 * 4] < original.full.images[0].encoded[64 * 4], "Missing basal spot");
    painted.layers.spot = 0;
    check(lib.prepare(painted, mats, {}, 16).full.images[0].encoded != original.full.images[0].encoded,
          "Missing veins");
    painted.layers.reach = 0;
    reject([&] { lib.validate(painted, mats); });
    check(marked.full.materials[0].baseColour[3] == .85f, "Opacity lost");
    auto folded = recipe;
    folded.ruffle = {.57f, .44f, -.27f, 51};
    folded.order.push_back(Modifier::Ruffle);
    check(decodeRecipe(encodeRecipe(folded)) == folded, "Ruffle round trip");
    const auto shape = lib.prepare(folded, mats, {}, 40);
    const auto plain = lib.prepare(recipe, mats, {}, 40);
    check(shape.full.triangleCount() == plain.full.triangleCount(), "Ruffle increased mesh size");
    bool moved = false;
    for (const auto& v : shape.full.vertices) {
        const auto& p = v.position;
        if (p[1] == 0) {
            check(p[0] == 0 && p[2] == 0, "Detached root");
        }
        check(std::isfinite(p[0]) && std::isfinite(p[2]), "Invalid displacement");
    }
    for (size_t i = 0; i < std::min(shape.full.vertices.size(), plain.full.vertices.size()); ++i) {
        moved |= shape.full.vertices[i].position != plain.full.vertices[i].position;
    }
    check(moved, "Ruffle has no effect");
    folded.ruffle.folds = 2;
    reject([&] { lib.validate(folded, mats); });
    auto reverse = recipe;
    reverse.order = {Modifier::Bend, Modifier::Twist, Modifier::Depth};
    auto reversed = lib.prepare(reverse, mats);
    check(original.full.vertices.back().position != reversed.full.vertices.back().position,
          "Stack order had no effect");
    reverse.order.clear();
    check(decodeRecipe(encodeRecipe(reverse)) == reverse, "Empty stack round trip");
    reverse.order = {static_cast<Modifier>(42)};
    reject([&] { lib.prepare(reverse, mats); });
    Recipe swept = recipe;
    swept.geometry = "splineSurface";
    swept.spline.axis = {{{}, {Vec3{0, .4, 0}}}, {{.1, .5, .1}}, {{0, 1, .2}}};
    swept.spline.sections = {
        {0, Profile::Flat}, {.4, Profile::VFold, .75, 1, .1, .2, 21, .02, .1, .1}, {1, Profile::Convex}};
    auto cubic = hermite(swept.spline.axis);
    check(cubic.size() == 2 && cubic.front().derivative(0).y == .4 &&
              length(cubic.front().derivative(1) - cubic.back().derivative(0)) < 1e-8,
          "Axis tangents");
    auto side = transport({1, 0, 0}, {0, 1, 0}, {1, 0, 0});
    check(std::abs(side.y + 1) < 1e-8, "Transport");
    auto solid = splineSurface(swept, 1600, .25), sheet = splineSurface(swept, 180, 1);
    check(solid.closed && !sheet.closed && solid.mesh.points.size() == solid.uv.size() &&
              sheet.mesh.points.size() < solid.mesh.points.size(),
          "Thickness LOD");
    std::map<std::pair<unsigned, unsigned>, int> edges;
    for (auto face : solid.mesh.triangles) {
        for (int j = 0; j < 3; ++j) {
            auto a = face[j], b = face[(j + 1) % 3];
            check(a != b, "Collapsed triangle");
            edges[std::minmax(a, b)] += a < b ? 1 : -1;
        }
    }
    for (auto& edge : edges) {
        check(edge.second == 0, "Open or reversed rim");
    }
    check(decodeRecipe(encodeRecipe(swept)) == swept, "Spline round trip");
    swept.spline.sections[1].at = 0;
    reject([&] { lib.validate(swept, mats); });
    lib.registerShape("round", [](const Recipe& r, int n) {
        return sphere({0, r.radius, 0}, r.radius, {0, 1, 0}, n, n, rigid(0));
    });
    reject([&] { lib.registerShape("round", lib.entries()[0].build); });
    for (const auto& e : lib.entries()) {
        recipe.geometry = e.id;
        saveRecipe(recipe, output, lib, mats);
        auto saved = loadRecipe(output, lib, mats);
        check(recipe == saved, "Recipe round trip");
        auto mesh = lib.prepare(saved, mats, {1, 1, {128}});
        check(mesh.full.triangleCount() > mesh.reduced.triangleCount() && !mesh.projected.empty(), "LOD");
        check(mesh.full.materials[0].name == recipe.material && mesh.full.images[0].rgba8, "Material");
        for (auto& v : mesh.full.vertices) {
            check(std::isfinite(v.position[0]) && std::isfinite(v.normal[1]) && v.uv[1] >= 0 && v.uv[1] <= 1,
                  "Vertex");
        }
    }
    recipe.geometry = "missing";
    reject([&] { lib.prepare(recipe, mats); });
    recipe.geometry = "profile";
    recipe.depth = -1;
    reject([&] { lib.prepare(recipe, mats); });
    recipe.depth = .5;
    recipe.material = "missing";
    reject([&] { lib.prepare(recipe, mats); });
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected assets and scratch file");
        navigation();
        run(argv[1], argv[2]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
