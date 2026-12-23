// Regenerate the two development maps with the current final terrain walks.
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/runtime/grassSurface.hpp"
#include <iostream>
using namespace prkos;
namespace {
void make(const std::filesystem::path& output, bool full) {
    auto doc = LevelDocument::parse(R"({"version":3,"units":"m","terrain":{"seed":41027,"groundY":3,
        "curves":[{"id":"lab-walk","points":[{"x":0,"y":0},{"x":5,"y":-0.45},{"x":8,"y":-0.08},{"x":12,"y":0},
        {"x":36,"y":0},{"x":40,"y":-1.2},{"x":42,"y":-1.2},{"x":48,"y":0},{"x":120,"y":0}],
        "parameters":{"tiers":0,"holes":0,"arches":0,"legs":0}}],
        "parameters":{"arches":0,"legs":0,"holeDensity":0,"undercut":0.3,"slabLen":225},"look":{"version":2,"palette":"ochre"}},
        "buildingsV1":{"platforms":[{"id":"west","points":[{"x":60,"y":-3.5},{"x":64,"y":-3.5}]},
        {"id":"east","points":[{"x":68,"y":-3.5},{"x":72,"y":-3.5}]}]},
        "vegetationV1":{"inGame":true,"grass":false,"moss":false,"flowers":false}})");
    if (full) {
        doc.terrain->groundY = 0;
        doc.terrain->curves.front().points = {{-6, -1}, {-3, -1}};
        doc.terrain->curves.push_back({u"right", {{123, -1}, {126, -1}}});
        doc.buildingPlatforms.clear();
    }
    auto terrain = generateTerrain(*doc.terrain);
    auto buildings = castBuildings(doc, terrain);
    BuiltGround ground(terrain->ground, buildings);
    for (auto& path : paint::grassWalks(ground)) {
        std::cout << idText(path.id) << " " << path.points.front().x << " to " << path.points.back().x
                  << " y " << path.points.front().y << " to " << path.points.back().y << '\n';
    }
    auto& beds = doc.vegetation.patches;
    grass::Patch patch;
    auto bed = [&](std::string id, double l, double r, std::string style = "meadow", double depth = 1.5,
                   bool slab = false) {
        patch = {};
        auto& b = patch.bed;
        b.id = id;
        b.left = l;
        b.right = r;
        b.style = style + ".grass.json";
        b.depth = depth;
        for (auto& path : paint::grassWalks(ground)) {
            if (path.points.front().x <= l + .2 && path.points.back().x >= r - .2 &&
                (path.points.front().y < -3) == slab && path.points.front().y < 1) {
                b.walk = idText(path.id);
                patch.surface = paint::grassSurface(path, l, r);
                return;
            }
        }
        throw std::runtime_error("Missing surface " + id);
    };
    auto finish = [&] {
        patch.rebuild();
        std::cout << patch.bed.id << " pages " << patch.mask.pages.size() << " bare "
                  << 100 * patch.bare(0, patch.surface.line.back().arc) << "% hash " << patch.mask.hash()
                  << "\n";
        beds.push_back(patch.bed);
    };
    auto arc = [&](double x) { return patch.surface.arcAt(x); };
    auto dab = [&](double x, double d, double l, double w, double angle = 0, unsigned seed = 7123,
                   double noise = 0, bool erase = false) -> grass::Stroke& {
        auto& list = patch.bed.strokes;
        auto& a = list.emplace_back(
            grass::stamp(unsigned(list.size() + 1), {l, w, angle, noise, 4, seed}, arc(x), d));
        a.erase = erase;
        return a;
    };
    auto rect = [&](double x0, double x1, double front, double back, bool erase = false) {
        auto& a = dab(x0, front, 1, 1);
        a.polygon = true;
        a.erase = erase;
        a.path = {{arc(x0), front}, {arc(x1), front}, {arc(x1), back}, {arc(x0), back}};
    };
    if (full) {
        bed("hundred", 10, 110);
        rect(10, 110, 0, 1.5);
        finish();
    } else {
        bed("first", 0, 12);
        patch.bed.flowers = true;
        dab(1.9, .52, 2.7, .85 * 1.1, 6, 101, .22);
        dab(3.6, .8, 2.8, 1.1 * 1.1, -7, 102, .22);
        dab(4.9, .57, 1.8, .9 * 1.1, 12, 103, .22);
        dab(6.2, 1.18, 1.2, .45 * 1.1, 0, 104, .22);
        dab(7.8, .58, 2.4, 1.02 * 1.1, -6, 105, .22);
        dab(9.5, .82, 2.9, 1.08 * 1.1, 9, 106, .22);
        dab(11.1, .39, 1.4, .56 * 1.1, 4, 107, .22);
        finish();
        bed("bridge", 12, 24);
        dab(15, .75, 3, 1);
        dab(19, .75, 3, 1);
        finish();
        bed("rings", 24, 36, "meadow", 3);
        patch.bed.widths = {{0, 1.5}, {1, 3}, {11, 3}, {12, 1.5}};
        for (double x : {27., 32.}) {
            dab(x, 1.5, 4, 2.6);
            dab(x, 1.5, 2, 1.2, 0, 5, 0, true);
        }
        rect(26.65, 27.35, 0, 1.5, true);
        rect(34.15, 34.52, .2, 2.8);
        finish();
        bed("slope", 36, 48);
        dab(36.6, .75, 1.2, .95, 0, 142, .17).path.push_back({arc(47.4), .75, 1.1, 5});
        finish();
        for (int i = 0; i < 3; ++i) {
            double x = 48 + 4 * i;
            bed("study-" + std::to_string(i), x, x + 4, i == 0 ? "moss" : i == 1 ? "meadow" : "wild");
            dab(x + 2, .75, 3.2, 1.12, 3, 170, .19).path.front().s = 2;
            finish();
        }
        for (double x : {60., 68.}) {
            bed(x == 60 ? "west" : "east", x, x + 4, "meadow", 1.5, true);
            rect(x, x + 4, 0, 1.5);
            finish();
        }
        bed("passage", 60, 72);
        patch.bed.gaps = {{0, 12, .45, 1.05}, {5, 7, 0, 1.5}};
        rect(60, 72, 0, 1.5);
        finish();
        bed("seam", 72, 88);
        dab(72.5, .75, .9, .82, 0, 701, .15).path.push_back({arc(87.5), .75});
        for (int i = 0; i < 5; ++i) {
            dab(74 + i * 2.7, i % 2 ? .42 : 1.04, 1.5, .85, 0, 710 + i, .25);
        }
        for (double x : {77., 84.}) {
            dab(x, .75, 1, .48, 0, 2, 0, true);
        }
        finish();
        bed("dense", 88, 112, "meadow", 3);
        patch.bed.widths = {{0, 1.5}, {1, 3}, {23, 3}, {24, 1.5}};
        rect(88, 112, 0, 3);
        finish();
        bed("finish", 112, 120, "moss");
        dab(113, .76, 1.5, 1.13, 0, 800, .2).path.push_back({arc(119), .76});
        finish();
    }
    doc.save(output / (full ? "nursery_grass_lab_100m.json" : "nursery_grass_lab.json"));
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    try {
        make(argv[1], false);
        make(argv[1], true);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
