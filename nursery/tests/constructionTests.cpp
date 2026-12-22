#include "prkos/procgen/construction/library.hpp"
#include "studio/navigation.hpp"
#include <cmath>
#include <iostream>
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
void run(const std::filesystem::path& assets, const std::filesystem::path& output) {
    Library lib;
    const auto mats = loadMaterials(assets / "materials/surfaces.json");
    auto recipe = loadRecipe(assets / "vegetation/leaf.construction.json", lib, mats);
    auto original = lib.prepare(recipe, mats);
    auto reverse = recipe;
    reverse.order = {Modifier::Bend, Modifier::Twist, Modifier::Depth};
    auto reversed = lib.prepare(reverse, mats);
    check(original.full.vertices.back().position != reversed.full.vertices.back().position,
          "Stack order had no effect");
    reverse.order.clear();
    check(decodeRecipe(encodeRecipe(reverse)) == reverse, "Empty stack round trip");
    reverse.order = {static_cast<Modifier>(42)};
    reject([&] { lib.prepare(reverse, mats); });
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
