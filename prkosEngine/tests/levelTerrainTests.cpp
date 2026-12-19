// Checks the bridge between the level (metres) and the terrain generator (world
// units): the brief, its validation, the conversion of units, the ground survey
// handed to level generation, reuse of unchanged solids, previews,
// generation on several threads, the pieces the rock is generated in, and the
// rock laid over rooms dug into it.
//
//     level_terrain_tests
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/level/earthworks.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/core.hpp"

#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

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
prkos::TerrainBrief referenceBrief() {
    prkos::TerrainBrief brief;
    brief.seed = 37;
    brief.groundY = 19.75;
    brief.curves = {
        {u"walk", {{0, 15.5},    {3.75, 14.25}, {8.25, 13.5},  {12, 12.5},     {14.25, 11.25}, {18, 9.75},
                   {20.75, 8.5}, {25.5, 8.5},   {26.75, 9.5},  {33.25, 9.75},  {39.5, 10},     {43.75, 10},
                   {44.25, 13},  {48.75, 13},   {49.25, 8.75}, {53.25, 7.75},  {57.5, 6.75},   {61.75, 7},
                   {66.25, 7.5}, {69.25, 8},    {69.75, 16},   {73.25, 16.25}, {75, 16.5}}}};
    return brief;
}

void briefChecks() {
    prkos::TerrainBrief brief = referenceBrief();
    check(brief.parameter("arches") == prkos::terrain::layout::DEFAULTS.arches,
          "unset parameters read the default");
    brief.setParameter("arches", 3);
    check(brief.parameters.at("arches") == 3, "setParameter stores a changed value");
    brief.setParameter("arches", prkos::terrain::layout::DEFAULTS.arches);
    check(!brief.parameters.contains("arches"), "setParameter removes a value equal to the default");
    check(throws([&] { brief.setParameter("seed", 4); }),
          "the seed is not a parameter (it has its own field)");
    check(throws([&] { (void)brief.parameter("nonsense"); }), "an unknown parameter name is rejected");

    // the parameters a curve sets for the rock under it
    check(brief.curveParameter(u"walk", "legs") == brief.parameter("legs") &&
              !brief.setsCurveParameter(u"walk", "legs"),
          "an unset curve parameter reads the terrain's");
    brief.setCurveParameter(u"walk", "legs", brief.parameter("legs"));
    check(brief.setsCurveParameter(u"walk", "legs") && brief.curveParameters.at(u"walk").at("legs") == 1,
          "a curve's own value stays its own, even when it equals the terrain's");
    check(throws([&] { brief.setCurveParameter(u"walk", "capThick", 20); }),
          "a parameter a curve may not set is rejected");
    check(brief.curveParameter(u"walk", "holes") == 1 && throws([&] { (void)brief.parameter("holes"); }),
          "holes, which only a curve has, reads 1 (the terrain's holes) while unset");
    check(brief.curveParameter(u"walk", "tiers") == 1,
          "so do tiers: benches as deep as the terrain draws them");

    const auto invalid = [](const std::function<void(prkos::TerrainBrief&)>& change) {
        prkos::TerrainBrief b = referenceBrief();
        change(b);
        return throws([&] { b.validate(); });
    };
    check(!invalid([](prkos::TerrainBrief&) {}), "the reference brief is valid");
    check(invalid([](prkos::TerrainBrief& b) { b.groundY = INFINITY; }),
          "an endless ground line is rejected");
    check(invalid([](prkos::TerrainBrief& b) { b.curves[0].points[3].y = b.groundY - 121; }),
          "a curve more than 120 m above the ground line is rejected");
    check(!invalid([](prkos::TerrainBrief& b) { b.curves[0].points[3].y = b.groundY - 120; }),
          "a curve 120 m above it is valid");

    // the extent: 5 m beyond the curves, 6 m above them, 5 m below the ground line, in 10 m blocks
    const prkos::TerrainBrief reference = referenceBrief();
    check(prkos::terrainExtent(reference) == prkos::Bounds{-10, 80, 0, 30}, "the extent holds the curves");
    check(prkos::terrainExtent(reference, prkos::Bounds{70, 142, -50, 40}) == prkos::Bounds{-10, 150, 0, 50},
          "and reaches under the level's content, but not above it");
    check(prkos::terrainExtent(reference, prkos::Bounds{2, 70, 3, 20}) == prkos::terrainExtent(reference),
          "content within the extent leaves it unchanged");
    prkos::TerrainBrief empty;
    empty.groundY = 20;
    check(prkos::terrainExtent(empty) == prkos::Bounds{-10, 10, 10, 30},
          "without anything it lies around x = 0");
    // an end 30 m above the ground gets room for the benches of its tiers: 3 x 4 m and 1 m to the edge
    prkos::TerrainBrief tall;
    tall.groundY = 40;
    tall.curves = {{u"mesa", {{10, 10}, {30, 9}, {50, 10}}}};
    check(prkos::terrainExtent(tall) == prkos::Bounds{-10, 70, 0, 50},
          "the extent holds the benches of a tall free end");
    tall.setCurveParameter(u"mesa", "tiers", 0);
    check(prkos::terrainExtent(tall) == prkos::Bounds{0, 60, 0, 50}, "but not with tiers 0, one cliff");
    check(invalid([](prkos::TerrainBrief& b) { b.parameters["holeSize"] = 9; }),
          "a value outside its range is rejected");
    check(invalid([](prkos::TerrainBrief& b) { b.parameters["nonsense"] = 1; }),
          "an unknown parameter is rejected");
    check(invalid([](prkos::TerrainBrief& b) { std::swap(b.curves[0].points[1], b.curves[0].points[2]); }),
          "a curve running backwards is rejected");
    check(invalid([](prkos::TerrainBrief& b) { b.curves.push_back(b.curves[0]); }),
          "duplicate curve ids are rejected");
    check(invalid([](prkos::TerrainBrief& b) { b.curves[0].points[3].y = NAN; }),
          "non-finite points are rejected");
    check(!invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "arches", 0); }),
          "a curve may set its own arches");
    check(invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"gone", "arches", 0); }),
          "parameters of a curve that does not exist are rejected");
    check(invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "legs", 3); }),
          "a curve's value outside its range is rejected");
    check(!invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "holes", 0); }) &&
              invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "holes", 1.5); }),
          "a curve's share of holes lies between 0 and 1");
    check(!invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "tiers", 2); }) &&
              invalid([](prkos::TerrainBrief& b) { b.setCurveParameter(u"walk", "tiers", 2.5); }),
          "a curve's tiers lie between 0 and 2");
    check(invalid([](prkos::TerrainBrief& b) { b.curveParameters[u"walk"]["slabLen"] = 100; }),
          "a curve's parameter that only the terrain has is rejected");
}

void generationChecks() {
    const prkos::TerrainBrief brief = referenceBrief();
    const auto T = prkos::generateTerrain(brief);
    std::printf("full terrain: pieces %.1f ms, joined with scene and collision %.1f ms, "
                "ground survey %.1f ms\n",
                T->piecesMs, T->joinMs, T->surveyMs);

    // the same as calling the generator directly in units, in the prototype's view (rise 0.4); its
    // world is the extent, -10 to 80 m by 0 to 30 m
    check(T->extent == prkos::Bounds{-10, 80, 0, 30}, "the terrain is generated in its extent");
    const auto prototypeView =
        prkos::generateTerrain(brief, prkos::TerrainDetail::Full, nullptr, {.rise = .4});
    prkos::terrain::layout::Params params;
    params.seed = 37;
    params.width = 2160;
    params.height = 720;
    params.ground = 474;
    std::vector<prkos::terrain::layout::Curve> curves(1);
    for (const prkos::WorldPoint p : brief.curves[0].points) {
        curves[0].push_back({(p.x + 10) * 24, p.y * 24});
    }
    const auto direct = prkos::terrain::build(prkos::terrain::layout::generate(curves, params));
    check(prkos::terrain::toJson(direct) == prkos::terrain::toJson(prototypeView->description),
          "a brief on the 0.25 m grid gives exactly the generator's terrain");

    // units and metres
    const prkos::WorldPoint m = T->toMetres(720, 240);
    check(m.x == 20 && m.y == 10, "720, 240 units are 20, 10 metres");
    const prkos::terrain::Point u = T->toUnits({20, 10});
    check(u.x == 720 && u.y == 240, "and back");
    const prkos::terrain::Collider collider(direct);
    int agree = 0, total = 0;
    for (double y = 0.1; y < 25; y += 0.37) {
        for (double x = 0.1; x < 75; x += 0.53) {
            total++;
            agree += T->solid({x, y}) == collider.solid((x + 10) * 24, y * 24);
        }
    }
    check(agree == total, "solid() in metres is the collider in units (" + std::to_string(agree) + " of " +
                              std::to_string(total) + ")");
    check(!T->solid({-11, 22}) && !T->solid({81, 22}), "nothing is solid outside the extent");
    check(T->solid({30, 24}) && T->solid({-5, 22}) && T->solid({78, 22}),
          "below the ground line is solid, beyond the curves too");
    check(throws([&] {
              (void)prkos::generateTerrain(brief, prkos::TerrainDetail::Preview, nullptr, {},
                                           prkos::Bounds{-600, 0, 0, 10});
          }),
          "a terrain wider than 600 m is refused");
    check(throws([&] {
              (void)prkos::generateTerrain(brief, prkos::TerrainDetail::Preview, nullptr, {},
                                           prkos::Bounds{0, 10, 0, 160});
          }),
          "a terrain deeper than 150 m is refused");

    // the ground survey
    const prkos::GroundSurvey& ground = T->ground;
    check(!ground.solids.empty() && !ground.walks.empty(), "the survey has solids and walks");
    size_t inside = 0, insideTotal = 0;
    for (const auto& [id, region] : ground.solids) {
        check(region->exterior.size() >= 3, "every solid has an outline");
        for (const prkos::WorldPoint p :
             region->exterior) { // (the tracer may overshoot a border by a few mm)
            check(p.x >= -10.01 && p.x <= 80.01 && p.y >= -0.01 && p.y <= 30.01,
                  "solids lie in the extent (" + std::to_string(p.x) + ", " + std::to_string(p.y) + ")");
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
    for (const prkos::Path& walk : ground.walks) {
        for (size_t i = 1; i < walk.points.size(); i++) {
            check(walk.points[i].x > walk.points[i - 1].x, "walks run strictly from left to right");
        }
        for (const prkos::WorldPoint p : walk.points) {
            points++;
            standing += T->solid({p.x, p.y + 0.15}) && !T->solid({p.x, p.y - 0.5});
        }
    }
    check(standing >= points * 9 / 10, "walks lie on top of the rock (" + std::to_string(standing) + " of " +
                                           std::to_string(points) + " points)");
    std::printf("ground survey: %zu solids, %zu walks\n", ground.solids.size(), ground.walks.size());

    // reuse
    const auto again = prkos::generateTerrain(brief, prkos::TerrainDetail::Full, T.get());
    bool reused = again->ground.solids.size() == ground.solids.size();
    for (const auto& [id, region] : again->ground.solids) {
        reused = reused && ground.solids.contains(id) && ground.solids.at(id) == region;
    }
    check(reused, "regenerating an unchanged brief keeps every solid object");
    prkos::TerrainBrief changed = brief;
    changed.seed = 38;
    const auto other = prkos::generateTerrain(changed, prkos::TerrainDetail::Full, T.get());
    check(prkos::terrain::toJson(other->description) != prkos::terrain::toJson(T->description),
          "another seed gives another terrain");
    prkos::TerrainBrief massive = brief;
    massive.setCurveParameter(u"walk", "arches", 0);
    massive.setCurveParameter(u"walk", "legs", 0);
    massive.setCurveParameter(u"walk", "undercut", 0);
    const auto solid = prkos::generateTerrain(massive, prkos::TerrainDetail::Full, T.get());
    check(solid->description.source.curveParams.size() == 1 &&
              solid->description.source.curveParams[0].size() == 3,
          "the description carries the values a curve sets");
    // the openings at the foot of the rock (arches, legs, coves): the air in the band above the ground
    const auto airAtFoot = [](const prkos::LevelTerrain& terrain) {
        int air = 0;
        for (double x = 0; x <= 75; x += 0.25) {
            for (double y = 17; y <= 19.5; y += 0.25) {
                air += terrain.solid({x, y}) ? 0 : 1;
            }
        }
        return air;
    };
    const int open = airAtFoot(*T), closed = airAtFoot(*solid);
    std::printf("air at the foot of the rock: %d, with a massive curve %d\n", open, closed);
    check(closed * 2 < open, "a curve's own values reach the rock under it: no arch, legs or coves");

    // preview
    const auto preview = prkos::generateTerrain(brief, prkos::TerrainDetail::Preview);
    check(preview->detail == prkos::TerrainDetail::Preview && preview->ground.solids.empty() &&
              preview->ground.walks.empty() && !preview->description.collision.rings.empty(),
          "a preview has outlines but no ground survey");
    std::printf("preview: pieces %.1f ms, joined with scene and collision %.1f ms\n", preview->piecesMs,
                preview->joinMs);

    // threads
    std::string a, b;
    std::thread first([&] { a = prkos::terrain::toJson(prkos::generateTerrain(brief)->description); });
    std::thread second([&] { b = prkos::terrain::toJson(prkos::generateTerrain(brief)->description); });
    first.join();
    second.join();
    check(a == b && a == prkos::terrain::toJson(T->description), "two threads give the same terrain");

    // no curves: flat ground
    prkos::TerrainBrief flat = brief;
    flat.curves.clear();
    const auto plain = prkos::generateTerrain(flat);
    check(plain->solid({0, 24}) && !plain->solid({0, 15}) && plain->extent == prkos::Bounds{-10, 10, 10, 30},
          "without curves the terrain is flat ground around x = 0");

    // the level's view: the rock is built and lit for it; its walkable plates keep their band on
    // screen, so they reach deeper into the picture when the world is seen from lower down
    const prkos::Perspective low{.rise = .15, .sunDeg = -40};
    const auto seen = prkos::generateTerrain(brief, prkos::TerrainDetail::Full, nullptr, low);
    check(seen->view == low && seen->description.projection.py == .15 && seen->scene.proj.py == .15,
          "the terrain is built for the level's view");
    check(seen->scene.light[0] > 0, "and lit by its sun (from the right)");
    double deepest = 0, usual = 0;
    for (const auto& plate : seen->description.parts.plates) {
        if (plate.kind == prkos::terrain::PlateKind::Cap) {
            deepest = std::max(deepest, plate.depth);
        }
    }
    for (const auto& plate : T->description.parts.plates) {
        if (plate.kind == prkos::terrain::PlateKind::Cap) {
            usual = std::max(usual, plate.depth);
        }
    }
    check(usual > 0 && std::abs(deepest / usual - prkos::Perspective{}.rise / .15) < .01,
          "a walkable plate is as deep as its band at the view's rise");
    check(throws([&] {
              (void)prkos::generateTerrain(brief, prkos::TerrainDetail::Preview, nullptr, {.rise = 2});
          }),
          "a view outside its limits is refused");
}
/// The terrain block of a level file: written, read back, validated.
void documentChecks() {
    const std::string bare = R"({"version": 3, "units": "m", "paths": [],
        "generation": {"structure": "4.2", "space": "3.2", "assets": "slikarski-c-1", "seed": 5}})";
    prkos::LevelDocument doc = prkos::LevelDocument::parse(bare);
    check(!doc.terrain, "a level without a terrain block has no terrain");
    check(doc.serialize().find("\"terrain\"") == std::string::npos, "and writes none");

    doc.terrain = referenceBrief();
    doc.terrain->setParameter("arches", 3);
    const prkos::LevelDocument reread = prkos::LevelDocument::parse(doc.serialize());
    check(reread.terrain == doc.terrain, "the terrain block survives writing and reading");
    check(reread.serialize() == doc.serialize(), "and writes the same text again");
    doc.terrain->setCurveParameter(u"walk", "archSize", 1.2);
    doc.terrain->setCurveParameter(u"walk", "undercut", 0);
    const std::string withCurve = doc.serialize();
    check(prkos::LevelDocument::parse(withCurve).terrain == doc.terrain &&
              withCurve.find("\"archSize\": 1.2") != std::string::npos,
          "a curve's own parameters survive writing and reading");
    doc.terrain->curveParameters.clear();
    check(doc.serialize() == reread.serialize(), "a curve without its own writes none");

    doc.terrain->curves[0].points[2].x = -5; // runs backwards
    check(throws([&] { (void)doc.serialize(); }), "an invalid terrain is not written");
    doc.terrain = referenceBrief();
    doc.terrain->curves[0].id = u"twin";
    doc.terrain->curves.push_back(doc.terrain->curves[0]);
    check(throws([&] { doc.validate(); }), "duplicate curve ids are rejected by the document");
    doc.terrain.reset();
    check(prkos::LevelDocument::parse(doc.serialize()).terrain == std::nullopt,
          "removing the terrain removes the block");

    // the view block: written only when it differs from the default, read back exactly
    check(doc.serialize().find("\"view\"") == std::string::npos, "the default view is not written");
    doc.perspective = {.rise = .55, .sunDeg = -30};
    check(prkos::LevelDocument::parse(doc.serialize()).perspective == doc.perspective,
          "the view survives writing and reading");
    std::string steep = bare;
    steep.insert(steep.rfind('}'), R"(, "view": {"rise": 3})");
    check(throws([&] { (void)prkos::LevelDocument::parse(steep); }), "a view outside its limits is refused");
}
} // namespace

/// Three rooms on one terrain: one raised on props over the ground, one sunk into the top of a
/// bank, one dug into the rock below it.
constexpr std::string_view groundedRooms = R"({"version":3,"units":"m",
  "generation":{"structure":"4.2","space":"3.2","assets":"slikarski-c-1","architecture":"industrija-1.3","seed":37},
  "paths":[],"nextObjectId":4,
  "terrain":{"seed":37,"groundY":19.75,"curves":[
    {"id":"walk-1","points":[{"x":0,"y":16.75},{"x":5,"y":16.5},{"x":10.75,"y":15.75},{"x":16.75,"y":15.75},
      {"x":23.25,"y":16.25},{"x":31.75,"y":16},{"x":40,"y":16.25},{"x":48.25,"y":16},{"x":55.75,"y":15.75},
      {"x":62.5,"y":16.25},{"x":68.75,"y":16.5},{"x":75,"y":16.75}]},
    {"id":"walk-2","points":[{"x":15.75,"y":8.25},{"x":21.75,"y":7.5},{"x":29.25,"y":7},{"x":36.75,"y":7.5},
      {"x":43.25,"y":7.75},{"x":47.5,"y":9},{"x":51.75,"y":12},{"x":55,"y":15.25},{"x":56,"y":16}]}],
    "parameters":{}},
  "environment":{"areas":[
    {"id":"room-raised","purpose":"hall","snap":false,"bounds":{"left":2,"right":10,"top":8.5,"bottom":13.9},"roomEnvelopeV1":{}},
    {"id":"room-sunk","purpose":"hall","snap":false,"bounds":{"left":24,"right":32,"top":3,"bottom":9},"roomEnvelopeV1":{}},
    {"id":"room-dug","purpose":"workshop","snap":false,"bounds":{"left":36,"right":44,"top":10,"bottom":16.2},"roomEnvelopeV1":{}}]}})";

/// @return Whether no plate of `works` covers the open space of a room: its space less the pieces of
/// its shell (a dug room's roof hangs into it), within its outline (that of its rear wall): a tunnel's
/// ceiling follows its own line, not its box.
bool roomsClear(const prkos::LevelTerrain& rock, const prkos::ConstructionIslands& islands,
                const prkos::Earthworks& works) {
    const auto& plates = works.description.parts.plates;
    std::vector<prkos::Bounds> interiors;
    std::vector<const prkos::Ring*> outlines, shells;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& space : site.plan->spaces) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& piece : building.shell) {
                    if (building.owner == space.owner && piece.boundary == "rear") {
                        interiors.push_back(space.fittedBounds);
                        outlines.push_back(&piece.outline);
                    }
                }
            }
        }
        for (const auto& building : site.plan->buildings) {
            for (const auto& piece : building.shell) {
                if (piece.properties.physical) { // (not the rear wall, which lies behind the room)
                    shells.push_back(&piece.outline);
                }
            }
        }
    }
    check(interiors.size() >= 3, "the rooms are built");
    // Sample the open space where it is drawn ...
    bool clear = true;
    for (size_t i = 0; i < interiors.size(); ++i) {
        const auto room = interiors[i];
        for (double x = room.left + .05; x < room.right; x += .2) {
            for (double y = room.top + .05; y < room.bottom; y += .1) {
                if (!prkos::insidePolygon({x, y}, *outlines[i]) ||
                    std::ranges::any_of(shells, [&](const prkos::Ring* shell) {
                        return prkos::insidePolygon({x, y}, *shell);
                    })) {
                    continue;
                }
                const auto at = rock.toUnits({x, y + prkos::walkFrontM});
                clear = clear && std::ranges::none_of(plates, [&](const auto& plate) {
                            return prkos::terrain::core::pointInRings({plate.ring}, at.x, at.y);
                        });
            }
        }
    }
    // ... and no corner of a plate reaches into it.
    for (const auto& plate : plates) {
        for (size_t i = 0; i < plate.ring.size(); i += 2) {
            const auto shown = rock.toMetres(plate.ring[i], plate.ring[i + 1]);
            const prkos::WorldPoint p{shown.x, shown.y - prkos::walkFrontM};
            bool inside = false;
            for (size_t k = 0; k < interiors.size(); ++k) {
                const auto room = interiors[k];
                inside = inside || (p.x > room.left + .02 && p.x < room.right - .02 && p.y > room.top + .02 &&
                                    p.y < room.bottom - .02 && prkos::insidePolygon(p, *outlines[k]));
            }
            clear = clear && (!inside || std::ranges::any_of(shells, [&](const prkos::Ring* shell) {
                        return prkos::insidePolygon(p, *shell);
                    }));
        }
    }
    return clear;
}

void earthworksChecks() {
    using prkos::terrain::PlateKind;
    const auto document = prkos::LevelDocument::parse(groundedRooms);
    const auto rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr, {},
                                             document.contentBounds());
    prkos::ConstructionIslands islands;
    islands.update(document, rock->ground);
    const auto works = prkos::buildEarthworks(*rock, islands);
    const auto& plates = works->description.parts.plates;
    std::printf("earthworks: %zu lips, %zu stones and fillets\n", works->lips, works->boulders);
    check(works->lips >= 6 && works->boulders >= 4, "rooms in rock get lips, and props on rock heaps");
    check(works->scene.prisms.size() == plates.size(), "every plate is drawn");
    check(prkos::terrain::toJson(prkos::buildEarthworks(*rock, islands)->description) ==
              prkos::terrain::toJson(works->description),
          "earthworks are deterministic");

    bool simple = true, clockwise = true, roofCovered = false, floorCovered = false;
    for (const auto& plate : plates) {
        prkos::Ring ring;
        for (size_t i = 0; i < plate.ring.size(); i += 2) {
            ring.push_back(rock->toMetres(plate.ring[i], plate.ring[i + 1]));
        }
        simple = simple && prkos::geometry::simple(ring);
        clockwise = clockwise && prkos::terrain::core::ringArea(plate.ring) > 0;
        // The dug room is covered by rock along its roof and its floor slab, never inside it.
        const bool over = std::ranges::any_of(ring, [](prkos::WorldPoint p) { return p.x > 37 && p.x < 43; });
        const double top = std::ranges::min_element(ring, {}, &prkos::WorldPoint::y)->y;
        roofCovered = roofCovered || (plate.kind != PlateKind::Talus && over && top > 9.2 && top < 10.4);
        floorCovered = floorCovered || (plate.kind != PlateKind::Talus && over && top > 16.2 && top < 16.9);
    }
    check(simple, "every plate outline is simple");
    check(clockwise, "plate outlines run like the terrain's");
    check(roofCovered, "rock lies over the roof of the dug room");
    check(floorCovered, "rock lies over the floor slab of the dug room");
    check(roomsClear(*rock, islands, *works), "no earthwork covers the inside of a room");

    // The frame's terrain embedding sets how far the rock laps over a room's shell, never into it.
    const auto lapped = [&](double embeddingM) {
        auto deeper = document;
        for (auto& region : deeper.regions) {
            region.envelope->frame.embeddingM = embeddingM;
        }
        prkos::ConstructionIslands built;
        built.update(deeper, rock->ground);
        const auto laid = prkos::buildEarthworks(*rock, built);
        check(roomsClear(*rock, built, *laid), "an embedded room's inside stays clear");
        double area = 0;
        for (const auto& plate : laid->description.parts.plates) {
            area += plate.kind == PlateKind::Talus ? 0. : prkos::terrain::core::ringArea(plate.ring);
        }
        return area;
    };
    const double usual = lapped(.35);
    check(lapped(1.2) > usual && lapped(0.) < usual, "a deeper embedding laps more rock over the rooms");

    prkos::ConstructionIslands empty;
    empty.update(prkos::LevelDocument{}, rock->ground);
    check(prkos::buildEarthworks(*rock, empty)->description.parts.plates.empty(), "no rooms, no earthworks");

    // in the look of the rock they lie on, with its palette and colours
    prkos::TerrainBrief styled = *document.terrain;
    styled.look = prkos::TerrainLook::ochre();
    styled.look.params.paletteId = 2;
    styled.look.colours[0] = prkos::terrain::Rgb8{9, 9, 9};
    const auto ochreRock =
        prkos::generateTerrain(styled, prkos::TerrainDetail::Full, nullptr, {}, document.contentBounds());
    prkos::ConstructionIslands onOchre;
    onOchre.update(document, ochreRock->ground);
    const auto ochreWorks = prkos::buildEarthworks(*ochreRock, onOchre);
    check(ochreRock->description.visual.version == prkos::terrain::ochreVisualVersion &&
              ochreWorks->description.visual == ochreRock->description.visual &&
              ochreWorks->scene.visual.params.paletteId == 2 &&
              ochreWorks->scene.colours[0] == prkos::terrain::Rgb8{9, 9, 9} &&
              !ochreWorks->scene.bedding.empty(),
          "earthworks are painted in the look of the rock");
}

/// The rock is generated in pieces: groups of curves whose rock may touch, and
/// the plain ground between them. A piece keeps its rock exactly when
/// anything elsewhere changes, only the pieces that changed are generated
/// again, and the pieces join into one ground.
void pieceChecks() {
    // two mesas 30 m apart: pieces from -10 to 50 m, plain ground to 70 m, and from 70 to 130 m
    prkos::TerrainBrief brief;
    brief.groundY = 30;
    brief.curves = {{u"a", {{0, 20}, {20, 19}, {40, 20}}}, {u"b", {{80, 18}, {100, 17}, {120, 18}}}};
    const auto T = prkos::generateTerrain(brief);
    const auto boxes = [](const prkos::LevelTerrain& terrain) {
        std::vector<prkos::Bounds> list;
        for (const auto& piece : terrain.pieces) {
            list.push_back(piece->box);
        }
        return list;
    };
    check(boxes(*T) == std::vector<prkos::Bounds>{{-10, 50, 10, 40}, {50, 70, 20, 40}, {70, 130, 10, 40}},
          "two groups of rock and the ground between them");
    check(T->pieces[0]->brief.curves.size() == 1 && T->pieces[0]->brief.curves[0].id == u"a" &&
              T->pieces[1]->brief.curves.empty() && T->pieces[2]->brief.curves[0].id == u"b",
          "each piece holds its curves");
    check(T->piecesBuilt == 3, "a terrain without a predecessor generates every piece");

    // one ground: a single solid region from one edge of the extent to the other, and a walk on the
    // ground from one mesa to the other over both seams
    size_t across = 0;
    for (const auto& [id, region] : T->ground.solids) {
        across += region->bounds.left < -9.9 && region->bounds.right > 129.9;
    }
    check(across == 1, "the ground is one solid region across the pieces");
    bool walk = false;
    for (const prkos::Path& path : T->ground.walks) {
        bool onGround = path.points.front().x < 50 && path.points.back().x > 70;
        for (const prkos::WorldPoint p : path.points) {
            onGround = onGround && (p.x < 50 || p.x > 70 || std::abs(p.y - 30) < 0.1);
        }
        walk = walk || onGround;
    }
    check(walk, "the walk on the ground goes over the seams");

    // a curve and a room far to the right: the mesas keep their rock, exactly
    prkos::TerrainBrief more = brief;
    more.curves.push_back({u"c", {{150, 22}, {165, 21}, {180, 22}}});
    const std::optional<prkos::Bounds> room = prkos::Bounds{200, 220, 25, 30};
    const auto fresh = prkos::generateTerrain(more, prkos::TerrainDetail::Full, nullptr, {}, room);
    check(fresh->extent != T->extent && fresh->pieces.size() == 6,
          "the extent grows by two pieces and ground");
    check(prkos::terrain::toJson(fresh->pieces[0]->rock) == prkos::terrain::toJson(T->pieces[0]->rock) &&
              prkos::terrain::toJson(fresh->pieces[2]->rock) == prkos::terrain::toJson(T->pieces[2]->rock),
          "the mesas keep their rock when a curve and a room are added elsewhere");
    const auto grown = prkos::generateTerrain(more, prkos::TerrainDetail::Full, T.get(), {}, room);
    check(grown->pieces[0] == T->pieces[0] && grown->pieces[1] == T->pieces[1] &&
              grown->pieces[2] == T->pieces[2] && grown->piecesBuilt == 3,
          "only the new pieces are generated (" + std::to_string(grown->piecesBuilt) + ")");
    check(prkos::terrain::toJson(grown->description) == prkos::terrain::toJson(fresh->description),
          "taking pieces over gives the terrain generated afresh");

    // a curve's own value: only its piece is generated again; a preview takes the full pieces over
    prkos::TerrainBrief legless = brief;
    legless.setCurveParameter(u"b", "legs", 0);
    const auto changed = prkos::generateTerrain(legless, prkos::TerrainDetail::Full, T.get());
    check(changed->piecesBuilt == 1 && changed->pieces[0] == T->pieces[0] &&
              changed->pieces[2] != T->pieces[2],
          "a curve's own value generates only its piece again");
    const auto preview = prkos::generateTerrain(brief, prkos::TerrainDetail::Preview, changed.get());
    check(preview->piecesBuilt == 1 && preview->pieces[0] == T->pieces[0] &&
              preview->pieces[2]->detail == prkos::TerrainDetail::Preview,
          "a preview takes the full pieces that did not change over");
}

/// The look of the rock (TerrainLook): what a file holds, what is generated from it and what only
/// colours it.
void lookChecks() {
    using prkos::TerrainLook;
    // the identity of a curve for the generator is a hash of its identifier: pinned, as it is part of the
    // rock a level file describes (values from an independent FNV-1a over UTF-16 bytes, low byte first)
    check(prkos::terrainSurfaceId(u"walk-1") == 0xef0a4e50a68aaac0ull &&
              prkos::terrainSurfaceId(u"walk-2") == 0xef148050a693543bull &&
              prkos::terrainSurfaceId(u"") == 0xcbf29ce484222325ull &&
              prkos::terrainSurfaceId(u"curve-\u010d\u0161") == 0xbbf6312e1a9b0867ull,
          "the identity of a curve");

    // defaults, canonical forms
    const TerrainLook legacy, ochre = TerrainLook::ochre();
    check(!legacy.isOchre() && ochre.isOchre() && ochre.params == prkos::terrain::VisualParamsV2{},
          "a look is Legacy until it is made OchreV1, with the defaults of the specification");
    TerrainLook styled = ochre;
    styled.params.paletteId = 2;
    styled.params.peel = 0.9;
    styled.params.macro = 0.1;
    styled.colours[static_cast<size_t>(prkos::terrain::PaletteRole::Oxide)] = prkos::terrain::Rgb8{1, 2, 3};
    check(styled.forBuild() == TerrainLook::ochre().forBuild() &&
              styled.forBuild().colours[4] == std::nullopt,
          "colours and painting leave what is generated from the look as it was");
    styled.params.holeDensity = 0.9;
    check(!(styled.forBuild() == TerrainLook::ochre().forBuild()), "the density does not");
    check(legacy.forBuild() == TerrainLook{}, "the Legacy look has one form");
    check(styled.colour(prkos::terrain::PaletteRole::Oxide) == prkos::terrain::Rgb8{1, 2, 3} &&
              styled.colour(prkos::terrain::PaletteRole::Body) ==
                  prkos::terrain::PALETTES[2].roles[static_cast<size_t>(prkos::terrain::PaletteRole::Body)],
          "a role is the designer's colour or the preset's");

    // validation
    const auto invalid = [](const std::function<void(prkos::TerrainBrief&)>& change) {
        prkos::TerrainBrief b = referenceBrief();
        b.look = TerrainLook::ochre();
        change(b);
        return throws([&] { b.validate(); });
    };
    check(!invalid([](prkos::TerrainBrief&) {}), "a brief with the OchreV1 look is valid");
    for (const prkos::LookControl& control : prkos::terrainLookControls) {
        check(
            invalid([&](prkos::TerrainBrief& b) { b.look.params.*control.field = control.maximum + 0.5; }) &&
                invalid(
                    [&](prkos::TerrainBrief& b) { b.look.params.*control.field = control.minimum - 0.5; }) &&
                !invalid([&](prkos::TerrainBrief& b) { b.look.params.*control.field = control.minimum; }) &&
                !invalid([&](prkos::TerrainBrief& b) { b.look.params.*control.field = control.maximum; }),
            "the range of " + std::string(control.name));
    }
    check(invalid([](prkos::TerrainBrief& b) { b.look.params.paletteId = 4; }), "there are four palettes");
    check(invalid([](prkos::TerrainBrief& b) { b.look.params.visualVersion = 3; }), "there is no version 3");
    check(invalid([](prkos::TerrainBrief& b) { b.look.params.zoneM = NAN; }), "a number must be a number");

    // the file: a Legacy terrain writes no look, a new one writes all of it, and reads it back
    const std::string bare = R"({"version": 3, "units": "m", "paths": [],
        "generation": {"structure": "4.2", "space": "3.2", "assets": "slikarski-c-1", "seed": 5}})";
    prkos::LevelDocument doc = prkos::LevelDocument::parse(bare);
    doc.terrain = referenceBrief();
    check(doc.serialize().find("\"look\"") == std::string::npos, "a Legacy terrain writes no look block");
    check(prkos::LevelDocument::parse(doc.serialize()).terrain->look == TerrainLook{},
          "and a file without one is read as Legacy");
    doc.terrain->look = styled;
    doc.terrain->look.params.holeDensity = 0.9;
    const std::string text = doc.serialize();
    check(text.find("\"palette\": \"terracotta\"") != std::string::npos &&
              text.find("\"oxide\": \"#010203\"") != std::string::npos &&
              text.find("\"version\": 2") != std::string::npos,
          "the version, the preset by name and the changed colour are written");
    const prkos::LevelDocument reread = prkos::LevelDocument::parse(text);
    check(reread.terrain == doc.terrain && reread.serialize() == text,
          "the look survives writing and reading");
    check(prkos::LevelDocument::parse(text).terrain->look.params == doc.terrain->look.params,
          "every parameter comes back");
    const auto replaced = [&](const std::string& from, const std::string& to) {
        std::string changed = text;
        const size_t at = changed.find(from);
        check(at != std::string::npos, "the file holds " + from);
        changed.replace(at, from.size(), to);
        return changed;
    };
    check(throws([&] { (void)prkos::LevelDocument::parse(replaced("\"terracotta\"", "\"chrome\"")); }),
          "an unknown palette is refused");
    check(throws([&] { (void)prkos::LevelDocument::parse(replaced("\"oxide\"", "\"rust\"")); }),
          "an unknown role is refused");
    check(throws([&] { (void)prkos::LevelDocument::parse(replaced("\"#010203\"", "\"#0102\"")); }),
          "a malformed colour is refused");
    check(throws([&] { (void)prkos::LevelDocument::parse(replaced("\"version\": 2", "\"version\": 7")); }),
          "an unknown look version is refused");
    check(prkos::LevelDocument::parse(replaced("\"version\": 2", "\"version\": 1")).terrain->look ==
              TerrainLook{},
          "a look of the version 1 is the Legacy look");
    check(throws([&] {
              (void)prkos::LevelDocument::parse(replaced("\"zoneM\": 18", "\"zoneM\": 80")).serialize();
          }),
          "a parameter outside its range is refused");

    // what the generator is given and what comes back
    prkos::TerrainBrief brief = referenceBrief();
    brief.look = ochre;
    const auto terrain = prkos::generateTerrain(brief);
    const prkos::terrain::VisualInfo& info = terrain->description.visual;
    check(info.version == prkos::terrain::ochreVisualVersion && info.params == ochre.forBuild().params,
          "the terrain carries the look it was built with");
    check(info.originM[0] == terrain->extent.left && info.originM[1] == terrain->extent.top,
          "its world starts where the extent does");
    check(info.surfaceIds == std::vector<std::uint64_t>{prkos::terrainSurfaceId(u"walk")},
          "and it knows its curve by the identity of the curve");
    check(prkos::generateTerrain(referenceBrief())->description.visual == prkos::terrain::VisualInfo{},
          "a Legacy brief gives a Legacy terrain");
    prkos::TerrainBrief ribs = brief;
    ribs.setParameter("ribStyle", 1);
    check(prkos::generateTerrain(ribs)->description.visual == prkos::terrain::VisualInfo{},
          "OchreV1 needs the Voronoi ribs: with the parallel ones the rock stays as it was");

    // pieces: a recolouring generates nothing, a change of the openings generates the rock again
    prkos::TerrainBrief two;
    two.groundY = 30;
    two.look = ochre;
    two.curves = {{u"a", {{0, 20}, {20, 19}, {40, 20}}}, {u"b", {{80, 18}, {100, 17}, {120, 18}}}};
    const auto first = prkos::generateTerrain(two);
    check(first->description.visual.surfaceIds ==
              std::vector<std::uint64_t>{prkos::terrainSurfaceId(u"a"), prkos::terrainSurfaceId(u"b")},
          "the identities follow the curves from left to right across the pieces");
    prkos::TerrainBrief recoloured = two;
    recoloured.look.params.paletteId = 3;
    recoloured.look.params.peel = 0.8;
    recoloured.look.colours[0] = prkos::terrain::Rgb8{9, 9, 9};
    const auto again = prkos::generateTerrain(recoloured, prkos::TerrainDetail::Full, first.get());
    check(again->piecesBuilt == 0 && again->brief.look == recoloured.look &&
              prkos::terrain::toJson(again->description) == prkos::terrain::toJson(first->description),
          "the palette, the colours and the painting parameters generate nothing");
    check(again->scene.visual.params.paletteId == 3 && again->scene.visual.params.peel == 0.8 &&
              again->scene.visual.params.holeDensity == recoloured.look.params.holeDensity &&
              again->scene.colours[0] == prkos::terrain::Rgb8{9, 9, 9} && !again->scene.bedding.empty(),
          "they reach the painter in the scene, with the bedding of the rock");
    check(prkos::generateTerrain(referenceBrief())->scene.bedding.empty(), "a Legacy scene has no bedding");
    prkos::TerrainBrief denser = two;
    denser.look.params.holeDensity = 0.9;
    const auto rebuilt = prkos::generateTerrain(denser, prkos::TerrainDetail::Full, first.get());
    check(rebuilt->piecesBuilt == 3 && rebuilt->description.visual.params.holeDensity == 0.9,
          "the density generates every piece again");
    // reordering and adding curves leaves the identities of the others alone
    prkos::TerrainBrief swapped = two;
    std::swap(swapped.curves[0], swapped.curves[1]);
    check(prkos::generateTerrain(swapped)->description.visual.surfaceIds ==
              first->description.visual.surfaceIds,
          "the order of the curves in the file is not their identity");
}

int main() {
    try {
        briefChecks();
        documentChecks();
        generationChecks();
        pieceChecks();
        lookChecks();
        earthworksChecks();
    } catch (const std::exception& error) {
        std::printf("FAIL  unexpected exception: %s\n", error.what());
        return 1;
    }
    std::printf(failures == 0 ? "level terrain: all checks passed\n" : "level terrain: %d checks failed\n",
                failures);
    return failures == 0 ? 0 : 1;
}
