// Terrain editing without a window: the curve rules of the Terrain tool, terrain edits in an
// EditSession (generation, undo, failure atomicity) and the background preview generator.
//
//   terrain_editing_tests <examples folder>
#include "editing/editSession.hpp"
#include "editing/terrainCurves.hpp"
#include "editing/terrainPreview.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <thread>

namespace {
using prkos::WorldPoint;
using prkos::organic::Ring;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

bool valid(const prkos::TerrainBrief& brief) {
    try {
        brief.validate();
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

prkos::TerrainBrief smallBrief() {
    prkos::TerrainBrief brief;
    brief.groundY = 12;
    brief.curves = {{u"walk-1", {{10, 9}, {20, 7}, {30, 8}, {40, 10}}}};
    return brief;
}

void curveRules() {
    const auto brief = smallBrief();
    // A right-to-left trail with jitter becomes a clean curve over the same stretch.
    Ring trail;
    for (int i = 0; i <= 300; ++i) {
        const double x = 45 - i * 0.12; // from x = 45 to x = 9
        trail.push_back({x, 6 + std::sin(x) * 0.5 + (i % 2 ? 0.01 : -0.01)});
    }
    const Ring curve = foundry::strokeToCurve(trail, brief);
    require(curve.size() >= 2 && curve.size() <= 24, "a stroke gives 2 to 24 points");
    require(curve.front().x < 9.2 && curve.back().x > 44.8, "a stroke keeps its stretch");
    for (size_t i = 0; i < curve.size(); ++i) {
        require(i == 0 || curve[i].x >= curve[i - 1].x + prkos::minimumPointSpacingM, "a stroke runs right");
    }
    require(foundry::clampToTerrain(brief, {100, -200}) == WorldPoint{100, 12 - prkos::terrainMaximumRiseM} &&
                foundry::clampToTerrain(brief, {-50, 20}) == WorldPoint{-50, 12},
            "a curve stays between the ground line and the highest rise above it");
    require(foundry::strokeToCurve({{20, 5}, {20.5, 5}}, brief).empty(), "a short stroke is ignored");

    // Hits prefer the curve being edited; curve hits use the generator's smooth curve.
    auto two = brief;
    two.curves.push_back({u"walk-2", {{20, 7}, {35, 4}}});
    require(foundry::hitCurvePoint(two, {20.05, 7}, 0.3) == foundry::CurvePoint{0, 1}, "first curve wins");
    require(foundry::hitCurvePoint(two, {20.05, 7}, 0.3, 1) == foundry::CurvePoint{1, 0},
            "the preferred curve wins a tie");
    require(!foundry::hitCurvePoint(two, {25, 1}, 0.3), "empty space hits nothing");
    require(foundry::hitCurve(two, {25, 7.4}, 0.5) == 0u, "a point near a curve selects it");
    require(!foundry::hitCurve(two, {25, 2}, 0.5), "a point away from all curves selects none");

    // Moving keeps the order and the band above the ground; adding sorts; removing the last spare point
    // removes the curve.
    auto edited = brief;
    foundry::moveCurvePoint(edited, {0, 1}, {35, -140});
    require(valid(edited), "a moved point keeps the brief valid");
    require(edited.curves[0].points[1].x < 30 &&
                edited.curves[0].points[1].y == 12 - prkos::terrainMaximumRiseM,
            "a moved point is held");
    require(foundry::addCurvePoint(edited, 0, {25, 6}) == 1u, "a point is inserted in X order");
    require(!foundry::addCurvePoint(edited, 0, {25.01, 6}), "a point too close to another is refused");
    require(valid(edited), "an added point keeps the brief valid");
    auto shrinking = brief;
    shrinking.curves[0].points = {{10, 9}, {40, 10}};
    require(foundry::removeCurvePoint(shrinking, {0, 0}) && shrinking.curves.empty(),
            "a curve without a second point disappears");

    // Ends near another curve join it; the sampled curve never dips below the ground line.
    auto ramp = brief;
    ramp.curves.push_back({u"walk-2", {{22, 7.3}, {38, 3}}});
    const auto joined = foundry::joinedEnds(ramp);
    require(joined.size() == 1 && std::abs(joined[0].x - 22) < 1e-9, "the lower end joins the curve");
    const Ring line = foundry::sampleCurve(brief.curves[0].points, 0.5, 8.5);
    require(line.front().x == 10 && line.back().x == 40, "a sampled curve spans its points");
    for (const WorldPoint p : line) {
        require(p.y <= 8.5, "a sampled curve stays above the ground line");
    }
}

void sessionEdits(const std::filesystem::path& examples) {
    foundry::EditSession session;
    session.replace(prkos::LevelDocument::load(examples / "rock-gallery.json"));
    require(session.terrain() && !session.terrain()->ground.solids.empty(), "an opened level has rock");
    const auto opened = session.terrain();

    // A parameter change is one undo step that brings back the very same terrain object.
    auto brief = *session.document().terrain;
    brief.setParameter("arches", 3);
    session.setTerrain(brief);
    require(session.terrain() != opened && session.terrain()->brief == brief,
            "the terrain follows the brief");
    require(session.builtGround().rock.size() == session.terrain()->ground.solids.size(),
            "the buildings stand on the new ground");
    require(session.undo() && session.terrain()->brief == opened->brief, "undo restores the brief");
    require(session.redo() && session.terrain()->brief == brief, "redo reapplies it");

    // An invalid brief changes nothing.
    const auto revision = session.currentRevision();
    auto broken = brief;
    broken.curves[0].points[1].x = broken.curves[0].points[0].x; // not left to right
    try {
        session.setTerrain(broken);
        require(false, "an invalid brief is refused");
    } catch (const std::invalid_argument&) {
    }
    require(session.currentRevision() == revision && session.terrain()->brief == brief, "nothing changed");

    // Curves can be erased like any authored element.
    auto withLine = brief;
    withLine.curves.push_back({u"walk-9", {{2, 18}, {20, 17}}});
    session.setTerrain(withLine);
    session.erase(u"walk-9");
    require(session.document().terrain->curves.size() == brief.curves.size(), "a curve is erased");

    // A terrain generated on another thread is adopted by the edit that sets its brief.
    auto offeredBrief = brief;
    offeredBrief.seed = 99;
    const auto generated =
        prkos::generateTerrain(offeredBrief, prkos::TerrainDetail::Full, session.terrain().get(),
                               session.document().perspective, session.document().contentBounds());
    session.offerTerrain(generated);
    session.setTerrain(offeredBrief);
    require(session.terrain() == generated, "an offered terrain is used, not generated again");
    session.offerTerrain(prkos::generateTerrain(brief, prkos::TerrainDetail::Preview));
    session.setTerrain(brief);
    require(session.terrain()->detail == prkos::TerrainDetail::Full, "a preview is never adopted");

    // Removing the terrain removes the ground under the buildings.
    session.setTerrain(std::nullopt);
    require(!session.terrain() && session.builtGround().rock.empty(), "no terrain, no ground");
    require(session.undo() && session.terrain(), "undo brings the terrain back");

    // The ground reaches under the rest of the level: content inside the terrain's extent keeps the rock,
    // content beyond it widens the ground, content too far away is refused.
    const auto kept = session.terrain();
    session.addBuildingRoom({.left = 20, .right = 30, .top = 5, .bottom = 10});
    require(session.terrain() == kept, "content inside the extent keeps the rock");
    session.addBuildingRoom({.left = 120, .right = 130, .top = 5, .bottom = 10});
    require(session.terrain()->extent.right == 140 && session.terrain()->solid({125, 22}),
            "content beyond it widens the ground");
    const auto wide = session.currentRevision();
    try {
        session.addBuildingRoom({.left = 800, .right = 810, .top = 5, .bottom = 10});
        require(false, "content that would make the terrain too wide is refused");
    } catch (const std::invalid_argument&) {
    }
    require(session.currentRevision() == wide, "and changes nothing");
}

void preview() {
    foundry::TerrainPreview worker;
    auto brief = smallBrief();
    for (int i = 0; i < 5; ++i) { // only the newest of several quick requests matters
        brief.curves[0].points[1].y = 7 - 0.2 * i;
        worker.request(brief, prkos::TerrainDetail::Preview);
    }
    std::shared_ptr<const prkos::LevelTerrain> latest;
    for (int wait = 0; wait < 400 && worker.busy(); ++wait) {
        if (auto terrain = worker.take()) {
            latest = terrain;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (auto terrain = worker.take()) {
        latest = terrain;
    }
    require(latest && latest->brief == brief && latest->detail == prkos::TerrainDetail::Preview,
            "the newest brief is generated last");
    require(!worker.busy(), "a taken preview leaves the worker idle");

    auto invalid = brief;
    invalid.groundY = 200; // the curves would rise more than 120 m above it
    worker.request(invalid, prkos::TerrainDetail::Preview);
    for (int wait = 0; wait < 400 && worker.busy(); ++wait) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(!worker.take() && !worker.error().empty(), "an invalid brief reports an error");

    worker.request(brief, prkos::TerrainDetail::Full);
    worker.cancel();
    require(!worker.busy() && !worker.take(), "a cancelled request publishes nothing");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage: terrain_editing_tests <examples folder>\n", stderr);
        return 2;
    }
    try {
        curveRules();
        sessionEdits(argv[1]);
        preview();
        std::puts("terrain editing: curve rules, session edits and previews pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "terrain editing: %s\n", error.what());
        return 1;
    }
}
