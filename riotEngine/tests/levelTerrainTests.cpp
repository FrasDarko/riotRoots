// Checks the bridge between the level (metres) and the terrain generator (world
// units): the brief, its validation, the conversion of units, the ground survey
// handed to level generation, reuse of unchanged solids, previews, and
// generation on several threads.
//
//     level_terrain_tests
#include "riot/level/levelDocument.hpp"
#include "riot/level/levelTerrain.hpp"

#include "riot/procgen/terrain/build.hpp"

#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
int failures = 0;
void check(bool condition, const std::string& what) {
    if (!condition) {
        std::printf("FAIL  %s\n", what.c_str());
        failures++;
    }
}
bool throws(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

/// The reference curve of the terrain prototype on the 0.25 m grid (whole
/// units, so the conversion is exact).
riot::TerrainBrief referenceBrief() {
    riot::TerrainBrief brief;
    brief.seed = 37;
    brief.area = {.left = 0, .right = 75, .top = 0, .bottom = 25};
    brief.groundY = 19.75;
    brief.curves = {
        {u"walk", {{0, 15.5},    {3.75, 14.25}, {8.25, 13.5},  {12, 12.5},     {14.25, 11.25}, {18, 9.75},
                   {20.75, 8.5}, {25.5, 8.5},   {26.75, 9.5},  {33.25, 9.75},  {39.5, 10},     {43.75, 10},
                   {44.25, 13},  {48.75, 13},   {49.25, 8.75}, {53.25, 7.75},  {57.5, 6.75},   {61.75, 7},
                   {66.25, 7.5}, {69.25, 8},    {69.75, 16},   {73.25, 16.25}, {75, 16.5}}}};
    return brief;
}

void briefChecks() {
    riot::TerrainBrief brief = referenceBrief();
    check(brief.parameter("arches") == riot::terrain::layout::DEFAULTS.arches,
          "unset parameters read the default");
    brief.setParameter("arches", 3);
    check(brief.parameters.at("arches") == 3, "setParameter stores a changed value");
    brief.setParameter("arches", riot::terrain::layout::DEFAULTS.arches);
    check(!brief.parameters.contains("arches"), "setParameter removes a value equal to the default");
    check(throws([&] { brief.setParameter("seed", 4); }),
          "the seed is not a parameter (it has its own field)");
    check(throws([&] { (void)brief.parameter("nonsense"); }), "an unknown parameter name is rejected");

    const auto invalid = [](const std::function<void(riot::TerrainBrief&)>& change) {
        riot::TerrainBrief b = referenceBrief();
        change(b);
        return throws([&] { b.validate(); });
    };
    check(!invalid([](riot::TerrainBrief&) {}), "the reference brief is valid");
    check(invalid([](riot::TerrainBrief& b) { b.area.right = 2; }), "a tiny area is rejected");
    check(invalid([](riot::TerrainBrief& b) { b.groundY = 30; }),
          "a ground line outside the area is rejected");
    check(invalid([](riot::TerrainBrief& b) { b.parameters["holeSize"] = 9; }),
          "a value outside its range is rejected");
    check(invalid([](riot::TerrainBrief& b) { b.parameters["nonsense"] = 1; }),
          "an unknown parameter is rejected");
    check(invalid([](riot::TerrainBrief& b) { std::swap(b.curves[0].points[1], b.curves[0].points[2]); }),
          "a curve running backwards is rejected");
    check(invalid([](riot::TerrainBrief& b) { b.curves.push_back(b.curves[0]); }),
          "duplicate curve ids are rejected");
    check(invalid([](riot::TerrainBrief& b) { b.curves[0].points[3].y = NAN; }),
          "non-finite points are rejected");
}

void generationChecks() {
    const riot::TerrainBrief brief = referenceBrief();
    const auto T = riot::generateTerrain(brief);
    std::printf("full terrain: layout %.1f ms, description and scene %.1f ms, "
                "ground survey %.1f ms\n",
                T->layoutMs, T->buildMs, T->surveyMs);

    // the same as calling the generator directly in units
    riot::terrain::layout::Params params;
    params.seed = 37;
    params.width = 1800;
    params.height = 600;
    params.ground = 474;
    std::vector<riot::terrain::layout::Curve> curves(1);
    for (const riot::WorldPoint p : brief.curves[0].points) {
        curves[0].push_back({p.x * 24, p.y * 24});
    }
    const auto direct = riot::terrain::build(riot::terrain::layout::generate(curves, params));
    check(riot::terrain::toJson(direct) == riot::terrain::toJson(T->description),
          "a brief on the 0.25 m grid gives exactly the generator's terrain");

    // units and metres
    const riot::WorldPoint m = T->toMetres(480, 240);
    check(m.x == 20 && m.y == 10, "480, 240 units are 20, 10 metres");
    const riot::terrain::Point u = T->toUnits({20, 10});
    check(u.x == 480 && u.y == 240, "and back");
    const riot::terrain::Collider collider(direct);
    int agree = 0, total = 0;
    for (double y = 0.1; y < 25; y += 0.37) {
        for (double x = 0.1; x < 75; x += 0.53) {
            total++;
            agree += T->solid({x, y}) == collider.solid(x * 24, y * 24);
        }
    }
    check(agree == total, "solid() in metres is the collider in units (" + std::to_string(agree) + " of " +
                              std::to_string(total) + ")");
    check(!T->solid({-1, 22}) && !T->solid({80, 22}), "nothing is solid outside the area");
    check(T->solid({30, 24}), "below the ground line is solid");

    // the ground survey
    const riot::GroundSurvey& ground = T->ground;
    check(!ground.solids.empty() && !ground.walks.empty(), "the survey has solids and walks");
    size_t inside = 0, insideTotal = 0;
    for (const auto& [id, region] : ground.solids) {
        check(region->exterior.size() >= 3, "every solid has an outline");
        for (const riot::WorldPoint p : region->exterior) { // (the tracer may overshoot a border by a few mm)
            check(p.x >= -0.01 && p.x <= 75.01 && p.y >= -0.01 && p.y <= 25.01,
                  "solids lie in the area (" + std::to_string(p.x) + ", " + std::to_string(p.y) + ")");
        }
    }
    for (double y = 0.2; y < 25; y += 0.5) {
        for (double x = 0.2; x < 75; x += 0.5) {
            bool inRegion = false;
            for (const auto& [id, region] : ground.solids) {
                inRegion = inRegion || region->contains({x, y});
            }
            insideTotal++;
            inside += inRegion == T->solid({x, y});
        }
    }
    check(inside >= insideTotal * 99 / 100, "the solid regions cover the collision (" +
                                                std::to_string(inside) + " of " +
                                                std::to_string(insideTotal) + " samples agree)");
    size_t standing = 0, points = 0;
    for (const riot::Path& walk : ground.walks) {
        for (size_t i = 1; i < walk.points.size(); i++) {
            check(walk.points[i].x > walk.points[i - 1].x, "walks run strictly from left to right");
        }
        for (const riot::WorldPoint p : walk.points) {
            points++;
            standing += T->solid({p.x, p.y + 0.15}) && !T->solid({p.x, p.y - 0.5});
        }
    }
    check(standing >= points * 9 / 10, "walks lie on top of the rock (" + std::to_string(standing) + " of " +
                                           std::to_string(points) + " points)");
    std::printf("ground survey: %zu solids, %zu walks\n", ground.solids.size(), ground.walks.size());

    // reuse
    const auto again = riot::generateTerrain(brief, riot::TerrainDetail::Full, T.get());
    bool reused = again->ground.solids.size() == ground.solids.size();
    for (const auto& [id, region] : again->ground.solids) {
        reused = reused && ground.solids.contains(id) && ground.solids.at(id) == region;
    }
    check(reused, "regenerating an unchanged brief keeps every solid object");
    riot::TerrainBrief changed = brief;
    changed.seed = 38;
    const auto other = riot::generateTerrain(changed, riot::TerrainDetail::Full, T.get());
    check(riot::terrain::toJson(other->description) != riot::terrain::toJson(T->description),
          "another seed gives another terrain");

    // preview
    const auto preview = riot::generateTerrain(brief, riot::TerrainDetail::Preview);
    check(preview->detail == riot::TerrainDetail::Preview && preview->ground.solids.empty() &&
              preview->ground.walks.empty() && !preview->description.collision.rings.empty(),
          "a preview has outlines but no ground survey");
    std::printf("preview: layout %.1f ms, description and scene %.1f ms\n", preview->layoutMs,
                preview->buildMs);

    // threads
    std::string a, b;
    std::thread first([&] { a = riot::terrain::toJson(riot::generateTerrain(brief)->description); });
    std::thread second([&] { b = riot::terrain::toJson(riot::generateTerrain(brief)->description); });
    first.join();
    second.join();
    check(a == b && a == riot::terrain::toJson(T->description), "two threads give the same terrain");

    // no curves: flat ground
    riot::TerrainBrief flat = brief;
    flat.curves.clear();
    const auto plain = riot::generateTerrain(flat);
    check(plain->solid({30, 24}) && !plain->solid({30, 10}), "without curves the terrain is flat ground");

    // the level's view: the rock is built and lit for it; its walkable plates keep their band on
    // screen, so they reach deeper into the picture when the world is seen from lower down
    const riot::Perspective low{.rise = .25, .sunDeg = -40};
    const auto seen = riot::generateTerrain(brief, riot::TerrainDetail::Full, nullptr, low);
    check(seen->view == low && seen->description.projection.py == .25 && seen->scene.proj.py == .25,
          "the terrain is built for the level's view");
    check(seen->scene.light[0] > 0, "and lit by its sun (from the right)");
    double deepest = 0, usual = 0;
    for (const auto& plate : seen->description.parts.plates) {
        if (plate.kind == riot::terrain::PlateKind::Cap) {
            deepest = std::max(deepest, plate.depth);
        }
    }
    for (const auto& plate : T->description.parts.plates) {
        if (plate.kind == riot::terrain::PlateKind::Cap) {
            usual = std::max(usual, plate.depth);
        }
    }
    check(usual > 0 && std::abs(deepest / usual - .4 / .25) < .01,
          "a walkable plate is as deep as its band at the view's rise");
    check(throws([&] {
              (void)riot::generateTerrain(brief, riot::TerrainDetail::Preview, nullptr, {.rise = 2});
          }),
          "a view outside its limits is refused");
}
/// The terrain block of a level file: written, read back, validated.
void documentChecks() {
    const std::string bare = R"({"version": 3, "units": "m", "paths": [],
        "generation": {"structure": "4.2", "space": "3.2", "assets": "slikarski-c-1", "seed": 5}})";
    riot::LevelDocument doc = riot::LevelDocument::parse(bare);
    check(!doc.terrain, "a level without a terrain block has no terrain");
    check(doc.serialize().find("\"terrain\"") == std::string::npos, "and writes none");

    doc.terrain = referenceBrief();
    doc.terrain->setParameter("arches", 3);
    const riot::LevelDocument reread = riot::LevelDocument::parse(doc.serialize());
    check(reread.terrain == doc.terrain, "the terrain block survives writing and reading");
    check(reread.serialize() == doc.serialize(), "and writes the same text again");

    doc.terrain->curves[0].points[2].x = -5; // runs backwards
    check(throws([&] { (void)doc.serialize(); }), "an invalid terrain is not written");
    doc.terrain = referenceBrief();
    doc.terrain->curves[0].id = u"twin";
    doc.terrain->curves.push_back(doc.terrain->curves[0]);
    check(throws([&] { doc.validate(); }), "duplicate curve ids are rejected by the document");
    doc.terrain.reset();
    check(riot::LevelDocument::parse(doc.serialize()).terrain == std::nullopt,
          "removing the terrain removes the block");

    // the view block: written only when it differs from the default, read back exactly
    check(doc.serialize().find("\"view\"") == std::string::npos, "the default view is not written");
    doc.perspective = {.rise = .55, .sunDeg = -30};
    check(riot::LevelDocument::parse(doc.serialize()).perspective == doc.perspective,
          "the view survives writing and reading");
    std::string steep = bare;
    steep.insert(steep.rfind('}'), R"(, "view": {"rise": 3})");
    check(throws([&] { (void)riot::LevelDocument::parse(steep); }), "a view outside its limits is refused");
}
} // namespace

int main() {
    try {
        briefChecks();
        documentChecks();
        generationChecks();
    } catch (const std::exception& error) {
        std::printf("FAIL  unexpected exception: %s\n", error.what());
        return 1;
    }
    std::printf(failures == 0 ? "level terrain: all checks passed\n" : "level terrain: %d checks failed\n",
                failures);
    return failures == 0 ? 0 : 1;
}
