#include "prkos/procgen/vegetation/field.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace prkos::vegetation;
void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}
template <class F> void rejects(F run) {
    try {
        run();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Invalid input accepted");
}
void flatGround() {
    auto field = plantField({}, meadow(true));
    check(field.cells.size() == 13 && field.sections.size() == 401 * 4, "Flat section count including soil");
    check(field.sourceCount == 10000 && field.roots.size() == 11000, "Blades and tufts");
    unsigned first = 0;
    for (int x = 0; x < 13; ++x) {
        const auto& patches = field.cells.at({x, 0});
        check(patches.size() == 1, "Duplicate cell owner");
        const auto& p = patches[0];
        check(p.begin == x * 8 && p.end == std::min(100, x * 8 + 8) && p.grass.first == first,
              "Surface seam");
        if (x) {
            check(field.indices[first - 11] == field.indices[first] &&
                      field.indices[first - 10] == field.indices[first + 6] &&
                      field.indices[first - 4] == field.indices[first + 5] + 1,
                  "Neighbouring strips must share vertices");
            int cols = field.atlasSide / maskSide;
            for (int y = 0; y < maskSide; ++y) {
                auto index = [&](int page, int u) {
                    return (page / cols * maskSide + y) * field.atlasSide + page % cols * maskSide + u;
                };
                check(field.moss[index(x - 1, 127)] == field.moss[index(x, 0)], "Moss seam");
            }
        }
        first += p.grass.count;
        check(p.blades.count == p.tufts.count * 10, "Tuft density");
    }
    check(first == 1600 * 3 && field.indices.size() == first + 800 * 3, "Grass topology");
    for (size_t j = 0; j < field.sections.size(); j += 4) {
        auto r = field.sections[j].root;
        check(r.arc == j / 16. && r.x == r.arc && r.dy == -1, "Continuous arc");
        for (double row : {0., .5, 1.}) {
            auto p = grassPoint(r, row, 1, 1);
            check(std::abs(prkos::math::length(p - Vec2{r.x, r.y}) - r.height * row) < 1e-6, "Stretch");
            check(grassPoint(r, row, 0, 1) == Vec2{r.x, r.y}, "Growth zero");
            check(p == grassPoint(r, row, 1, .55), "Limit");
        }
    }
    View v;
    v.width = 400;
    v.scale = 100;
    auto visible = select(field, v);
    check(visible.visited < 4 && visible.sources < 3000, "Culling");
    v.soil = false;
    v.frame.growth = 0;
    check(select(field, v).patches[1].empty(), "Dormant draw");
    v.frame.growth = 1;
    auto mode = [&](double pixels) {
        v.scale = pixels / field.grassHeight;
        select(field, v);
        return v.previous[1];
    };
    check(mode(81) == Grass::Tufts && mode(90) == Grass::Blades && mode(73) == Grass::Blades &&
              mode(71) == Grass::Tufts,
          "Close LOD hysteresis");
    check(mode(13) == Grass::Strip && mode(16) == Grass::Strip && mode(17) == Grass::Tufts,
          "Far LOD hysteresis");
    auto root = field.roots[4000];
    v.frame.wind = 0;
    v.contacts[0] = {{root.x, 0}, 1, .45, Plane::Back};
    check(bendAt(root, Plane::Ground, v, .5) == 0 && bendAt(root, Plane::Back, v, .5) == .45,
          "Depth contact");
    v.contacts[3] = {{root.x, 0}, 1, -.25};
    check(bendAt(root, Plane::Ground, v, .5) == -.25, "Fourth contact in still air");
    v.frame.wind = .8;
    auto bend = bendAt(root, Plane::Ground, v, .5);
    v.centre.x = -500;
    v.scale = 100;
    select(field, v);
    check(bendAt(root, Plane::Ground, v, .5) == bend && select(field, v).visited == 0,
          "Camera-dependent wind");
}
void supports() {
    std::vector<Surface> surfaces{{1, 2, Plane::Ground, {{{-2, 0}}, {{-.5, -.4}}, {{-.2, 0}}}},
                                  {1, 3, Plane::Ground, {{{1, 0}, .04}, {{2, 0}, .04}}}};
    auto field = plantField({}, surfaces);
    bool slope = false;
    for (auto& r : field.roots) {
        check(r.x < 0, "No plants across a gap or under a low ceiling");
        if (r.dx < 0 && r.dy < -.9) {
            slope = true;
        }
    }
    check(slope, "Surface normal");
    auto& p = field.cells.at({0, 0}).front();
    check(!p.blades.count && !p.grass.count && p.soil.count, "Moss-only support");
    auto same = field.roots;
    std::reverse(surfaces.begin(), surfaces.end());
    check(plantField({}, surfaces).roots == same, "Order-dependent roots");
    surfaces.push_back(surfaces.front());
    rejects([&] { plantField({}, surfaces); });
    surfaces.pop_back();
    surfaces[0].knots.back().position.x = 0;
    rejects([&] { plantField({}, surfaces); });
}
void roundTrip(const std::filesystem::path& path) {
    std::array<Species, 1> species{};
    auto library = makeLibrary(species);
    exportLibrary(library, path);
    auto imported = loadLibrary(path);
    auto& model = imported.flowers.at(0);
    check(model.form.meshId == library.flowers[0].form.meshId &&
              model.form.branches == library.flowers[0].form.branches,
          "Lost flower identity");
    check(model.near.size() == library.flowers[0].near.size() && model.near.size() > model.far.size(),
          "Flower LOD");
    auto surfaces = meadow();
    auto a = plantField(library, surfaces);
    auto b = plantField(imported, surfaces);
    check(a.roots == b.roots && a.indices == b.indices && a.moss == b.moss, "Round trip changed field");
    View view;
    view.width = 128;
    view.height = 128;
    view.centre = {8.9, 0};
    auto visible = select(a, view);
    check(std::any_of(visible.patches[1].begin(), visible.patches[1].end(),
                      [](auto* p) { return p->column == 0; }),
          "Root outside frame");
    view.layers = false;
    visible = select(a, view);
    check(visible.patches[0].empty() && visible.patches[2].empty() && !visible.patches[1].empty(),
          "Plane selection");
    std::ofstream(path) << R"({"format":"prkos.vegetation","version":2})";
    rejects([&] { loadLibrary(path); });
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 2, "Expected output path");
        flatGround();
        supports();
        roundTrip(argv[1]);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
