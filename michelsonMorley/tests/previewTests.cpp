// The preview's head-less rules: scene documents, obstacle geometry, masks, the clock, the run on Aether,
// the worker and the mapping of the picture (work order MM_03, MM_05, MM_06, MM_09, 13.2).
#include "studio/clock.hpp"
#include "studio/display.hpp"
#include "studio/effectModel.hpp"
#include "studio/masks.hpp"
#include "studio/obstacles.hpp"
#include "studio/previewRun.hpp"
#include "studio/previewScene.hpp"
#include "studio/previewWorker.hpp"
#include "tests/testing.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
EffectText fixture(const std::string& name, const std::string& id) {
    EffectText e;
    e.id = id;
    e.text = readText(aetherFixtures() / "valid" / (name + ".json"));
    e.source = "fixtures/valid/" + name + ".json";
    return e;
}

/// A small test scene: camera at the origin, no ambient fog unless asked, a small margin.
PreviewScene testScene() {
    PreviewScene s = newScene("test", "Test");
    s.seed = 4821;
    s.marginM = .5;
    s.fog.medium.atmosphere = 0;
    return s;
}

SceneObstacle wallAt(std::string id, double x, double height, int slits = 0, double gap = .3) {
    SceneObstacle o;
    o.id = std::move(id);
    o.name = "Wall";
    o.shape.kind = slits > 0 ? ShapeKind::SlitWall : ShapeKind::Block;
    o.shape.widthM = .4;
    o.shape.heightM = height;
    o.shape.slits = slits;
    o.shape.gapM = gap;
    o.pose.position = {x, 0};
    return o;
}

std::shared_ptr<const RunScenario> scenarioOf(PreviewScene scene, std::vector<EffectText> effects) {
    return std::make_shared<RunScenario>(
        makeScenario(std::move(scene), std::move(effects), {.profile = aether::Profile::Low}));
}

bool sameRecords(const std::vector<aether::EffectSystem::Record>& a,
                 const std::vector<aether::EffectSystem::Record>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
               return x.step == y.step && x.instance == y.instance && x.emitter == y.emitter &&
                      x.ordinal == y.ordinal && x.kept == y.kept && x.what == y.what;
           });
}
} // namespace

MM_TEST(slitWallThreeSlitsGiveFourParts) {
    const std::optional<SlitLayout> layout = slitLayout(2.0, 3, .2);
    require(layout.has_value(), "three slits of 0.2 m fit a 2 m wall");
    require(layout->parts.size() == 4, "n + 1 = 4 solid parts");
    require(layout->openings.size() == 3, "three openings");
    const double h = (2.0 - 3 * .2) / 4;
    requireNear(layout->partM, h, 1e-12, "h = (H - n g) / (n + 1)");
    double total = 0;
    for (std::size_t i = 0; i < layout->parts.size(); ++i) {
        requireNear(layout->parts[i].first, double(i) * (h + .2), 1e-12, "part i starts at i (h + g)");
        total += layout->parts[i].second - layout->parts[i].first;
    }
    for (const auto& [a, b] : layout->openings) {
        requireNear(b - a, .2, 1e-12, "every opening is g wide");
        total += b - a;
    }
    requireNear(total, 2.0, 1e-12, "parts and openings add up to H");
    requireNear(layout->parts.back().second, 2.0, 1e-12, "the last part ends at the top");

    // The same through the shape: four separate quads, nothing over the openings, turned about one anchor.
    Shape wall{.kind = ShapeKind::SlitWall, .widthM = .3, .heightM = 2.0, .slits = 3, .gapM = .2};
    const std::vector<SolidPart> parts = solidParts(wall, {.position = {1, 2}, .rotationDeg = 30});
    require(parts.size() == 4, "a slit wall is four solid quads");
    const WorldPoint openingCentre = placePoint({.position = {1, 2}, .rotationDeg = 30}, {0, 1 - (h + .1)});
    require(!hitParts(parts, openingCentre, 0), "the middle of the lowest opening is open");
    const WorldPoint partCentre = placePoint({.position = {1, 2}, .rotationDeg = 30}, {0, 1 - h / 2});
    require(hitParts(parts, partCentre, 0), "the middle of the lowest part is solid");
}

MM_TEST(slitWallWithoutSlitsIsFullWall) {
    const std::optional<SlitLayout> layout = slitLayout(2.0, 0, 0);
    require(layout && layout->parts.size() == 1 && layout->openings.empty(), "n = 0: one full part");
    requireNear(layout->partM, 2.0, 1e-12, "the part is the whole height");
    Shape wall{.kind = ShapeKind::SlitWall, .widthM = .3, .heightM = 2.0, .slits = 0};
    require(solidParts(wall, {}).size() == 1, "one quad");
}

MM_TEST(slitWallRefusesInvalidRanges) {
    std::vector<ShapeIssue> issues;
    require(!slitLayout(2.0, 4, .5, &issues), "4 x 0.5 = 2 is not below H = 2");
    require(!issues.empty() && issues[0].field == "gapM" &&
                issues[0].message.find("below") != std::string::npos,
            "the message is at the gap and says it must stay below the height: " +
                (issues.empty() ? std::string() : issues[0].message));
    issues.clear();
    require(!slitLayout(2.0, 2, 0, &issues) && !issues.empty() && issues[0].field == "gapM",
            "slits need a gap above 0");
    issues.clear();
    require(!slitLayout(2.0, -1, .1, &issues) && !issues.empty() && issues[0].field == "slits",
            "a negative count is refused at the count");
    Shape bad{.kind = ShapeKind::SlitWall, .widthM = .3, .heightM = 1.0, .slits = 5, .gapM = .3};
    require(!validShape(bad) && solidParts(bad, {}).empty(), "an invalid wall gives no parts at all");
    Shape sideways{.kind = ShapeKind::SlitWall,
                   .widthM = 1.0,
                   .heightM = 3.0,
                   .slits = 5,
                   .gapM = .3,
                   .slitOrientation = SlitOrientation::Vertical};
    const std::vector<ShapeIssue> along = checkShape(sideways);
    require(!along.empty() && along[0].message.find("width") != std::string::npos,
            "vertical slits are measured along the width");
    Shape polygon{.kind = ShapeKind::Polygon, .vertices = {{0, 0}, {1, 1}, {1, 0}, {0, 1}}};
    require(!validShape(polygon), "a self-intersecting polygon is refused");
    Shape flat{.kind = ShapeKind::Polygon, .vertices = {{0, 0}, {1, 0}, {2, 0}}};
    require(!validShape(flat), "a polygon without area is refused");
}

MM_TEST(duplicateGivesNewId) {
    PreviewScene scene = testScene();
    scene.obstacles.push_back(wallAt("wall", 0, 3, 3));
    scene.obstacles.push_back(wallAt("floor", 0, .2));
    const std::string copy = duplicateObstacle(scene, "wall", {.5, 0});
    require(copy == "wall-2", "the copy is wall-2, got " + copy);
    require(scene.obstacles[1].id == "wall-2", "right after the original");
    requireNear(scene.obstacles[1].pose.position.x, .5, 1e-12, "moved by the offset");
    require(scene.obstacles[1].shape == scene.obstacles[0].shape, "the same shape");
    require(duplicateObstacle(scene, "wall-2", {}) == "wall-3", "a copy of a copy counts on");
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    boom.seed = 7;
    scene.instances.push_back(boom);
    const std::string again = duplicateInstance(scene, "boom", {1, 0});
    require(again == "boom-2" && !scene.instances[1].seed, "an instance copy gets its own derived seed");
    require(instanceSeed(scene, scene.instances[1]) != instanceSeed(scene, scene.instances[0]),
            "and a new one");
    require(checkScene(scene).empty(), "ids stay unique");
}

MM_TEST(sceneSaveAndReadKeepEverything) {
    PreviewScene scene = testScene();
    SceneObstacle wall = wallAt("wall", 1.25, 3, 3, .15);
    wall.pose.rotationDeg = 17.5;
    wall.shape.anchor = {.5, 1};
    wall.roles = {.rhrcOccluder = false,
                  .transmission = .35,
                  .collision = false,
                  .frontMask = true,
                  .cast3DShadows = true};
    wall.visible = false;
    wall.locked = true;
    wall.colour = {.3f, .2f, .1f};
    wall.extras["futureField"] = 42;
    scene.obstacles.push_back(wall);
    SceneObstacle grate;
    grate.id = "grate";
    grate.shape = {.kind = ShapeKind::Grating,
                   .bars = 4,
                   .barThicknessM = .04,
                   .spacingM = .1,
                   .lengthM = 1.5,
                   .frameM = .05,
                   .barDirection = BarDirection::Horizontal};
    grate.pose = {{-2, .5}, -90};
    scene.obstacles.push_back(grate);
    SceneLight lamp;
    lamp.id = "lamp";
    lamp.directional = true;
    lamp.apertureDeg = 40;
    lamp.pose = {{-3, 0}, 10};
    lamp.parent = "grate";
    scene.lights.push_back(lamp);
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    boom.parameters = {{"power", 1.5}};
    boom.repeat = {.count = 3, .intervalSeconds = .5, .offset = {1, 0}};
    boom.end = EndRule::StopAt;
    boom.endSeconds = .3;
    scene.instances.push_back(boom);
    SceneTrack move;
    move.id = "move";
    move.target = TrackTarget::Obstacle;
    move.object = "wall";
    move.keys = {{.atSeconds = 0, .value = {1.25, 0}},
                 {.atSeconds = 1, .value = {2, 0}, .ease = TrackEase::Smooth}};
    scene.tracks.push_back(move);
    scene.events.push_back({.id = "cut", .atSeconds = .5, .kind = SceneEventKind::CameraCut});

    const std::string text = writeScene(scene);
    SceneReadResult read = readScene(text);
    require(read.ok(),
            "the written scene reads back: " + (read.problems.empty() ? "" : read.problems[0].text()));
    const SceneObstacle& w = read.scene.obstacles[0];
    require(w.pose == wall.pose, "position and orientation kept");
    require(w.shape == wall.shape, "the shape kept");
    require(w.roles == wall.roles, "every role kept");
    require(w.colour == wall.colour && !w.visible && w.locked, "material and flags kept");
    require(read.scene.obstacles[1].shape == grate.shape, "the grating kept");
    require(read.scene.lights[0].parent == "grate" && read.scene.lights[0].apertureDeg == 40,
            "the light kept");
    require(read.scene.instances[0].repeat == boom.repeat &&
                read.scene.instances[0].parameters == boom.parameters,
            "the instance kept");
    require(read.unknownFields.size() == 1 && read.unknownFields[0] == "/obstacles/0/futureField",
            "an unknown field is listed");
    require(writeScene(read.scene) == text, "and written back byte for byte (unknown field included)");

    // Unknown fields nested in known objects come back too.
    std::string nested = text;
    nested.replace(nested.find("\"rhrcOccluder\""), 0, "\"futureRole\": 1, ");
    SceneReadResult again = readScene(nested);
    require(again.ok() && writeScene(again.scene).find("\"futureRole\": 1") != std::string::npos,
            "a nested unknown field is kept");

    std::string broken = text;
    broken.replace(broken.find("\"transmission\": 0.35"), 20, "\"transmission\": 1.5");
    SceneReadResult bad = readScene(broken);
    require(!bad.ok() && bad.problems[0].path == "/obstacles/0/roles/transmission",
            "a broken field is reported by pointer");
}

MM_TEST(maskLightFormulaWithTransmission) {
    const aether::GridMap map{{0, 0, 4, 1}, {4, 1}};
    auto block = [](double left, double right) {
        return std::vector<SolidPart>{{PartKind::Quad, {{left, -1}, {right, -1}, {right, 2}, {left, 2}}, 0}};
    };
    // Cell 0: two occluders cover it whole, tau .5 and .25. Cell 1: one opaque occluder covers half of it.
    // Cell 2: a half-transparent occluder that does not collide. Cell 3: a front-only obstacle.
    std::vector<MaskSource> sources = {
        {.parts = block(0, 1), .light = true, .transmission = .5, .collision = true},
        {.parts = block(0, 1), .light = true, .transmission = .25, .collision = true},
        {.parts = block(1, 1.5), .light = true, .transmission = 0, .collision = true},
        {.parts = block(2, 3), .light = true, .transmission = .5, .collision = false},
        {.parts = block(3, 4), .light = false, .collision = false, .front = true},
    };
    const ObstacleMasks masks = buildMasks(sources, map);
    requireNear(masks.light.at(0, 0), 1 - (1 - .5) * (1 - .75), 1e-6, "1 - prod (1 - c (1 - tau))");
    requireNear(masks.light.at(1, 0), .5, 1e-6, "half covered, opaque: 0.5");
    requireNear(masks.light.at(2, 0), .5, 1e-6, "covered, tau 0.5: 0.5");
    requireNear(masks.light.at(3, 0), 0, 1e-6, "a front-only obstacle blocks no light");
    requireNear(masks.collision.at(0, 0), 1, 1e-6, "overlapping colliders cover a sample once");
    requireNear(masks.collision.at(1, 0), .5, 1e-6, "half a cell collides");
    requireNear(masks.collision.at(2, 0), 0, 1e-6, "a non-colliding occluder is not in the collision mask");
    requireNear(masks.front.at(3, 0), 1, 1e-6, "the front mask has the front obstacle");
    const aether::Obstacles obstacles = masks.obstacles(9);
    require(obstacles.shapes.empty() && !obstacles.light.empty() && !obstacles.collision.empty() &&
                !obstacles.front.empty(),
            "masks only, no shapes, so nothing counts twice");

    MaskCache cache;
    const auto check = [&](const aether::GridMap& grid, MaskRoles roles = {}) {
        const auto& partial = cache.get(sources, grid, roles);
        const auto full = buildMasks(sources, grid, 4, roles);
        require(partial.light.cells == full.light.cells && partial.collision.cells == full.collision.cells &&
                    partial.front.cells == full.front.cells && partial.key == full.key,
                "partial mask update must match rasterising every obstacle");
    };
    const aether::GridMap finer{{0, 0, 4, 1}, {80, 20}};
    check(finer);
    check(finer);
    require(!cache.rebuilt(), "unchanged masks were redrawn");
    sources[0].parts = block(.44, 1.24);
    check(finer);
    sources[0].transmission = .7;
    sources[0].front = true;
    check(finer);
    sources[0].parts = block(-1, -.2);
    check(finer);
    sources.pop_back();
    check(finer);
    check(finer, {.light = false, .collision = true, .front = false});
    check(map);
    sources.clear();
    check(map);
}

MM_TEST(pointMapsToSameWorldPositionThroughGridsAndViewport) {
    // A scene camera at the reference viewport, a 480 x 270 picture letterboxed into a 1000 x 800 panel.
    SceneCamera camera{.centre = {1.5, -.5}, .zoom = 1.25};
    const aether::ViewState view = sceneView(camera);
    const aether::TargetPlan plan =
        aether::planTargets({.profile = aether::Profile::Low}, {480, 270}, aether::visibleRect(view), 2);
    const aether::GridMap& output = plan.composite.map;
    const aether::GridMap& transfer = plan.light.map;
    const ImageFit fit = fitImage(100, 50, 1000, 800, 480, 270, 1.0, {});
    require(fit.top > 50 + 1, "empty bars above and below a wide picture");
    const WorldPoint p{2.137, .421};
    const WorldPoint panel = worldToPanel(fit, p, output);
    const std::optional<WorldPoint> back = panelToWorld(fit, panel.x, panel.y, output);
    require(back.has_value(), "inside the picture");
    requireNear(back->x, p.x, 1e-9, "x back through the panel");
    requireNear(back->y, p.y, 1e-9, "y back through the panel");
    require(!panelToWorld(fit, 600, 60, output), "a click on an empty bar places nothing");
    // The cell under p in each grid has its centre within half a cell of p, in plane metres.
    for (const aether::GridMap* map : {&output, &transfer}) {
        const WorldPoint c = map->toCells(p);
        const WorldPoint centre = map->cellCentre(int(std::floor(c.x)), int(std::floor(c.y)));
        require(std::abs(centre.x - p.x) <= map->cellWidth() / 2 + 1e-12 &&
                    std::abs(centre.y - p.y) <= map->cellHeight() / 2 + 1e-12,
                "the cell under the point holds it");
        const WorldPoint again = map->toPlane(c);
        requireNear(again.x, p.x, 1e-9, "the same plane point through the grid");
        requireNear(again.y, p.y, 1e-9, "the same plane point through the grid");
    }
    // The picture's zoom and pan do not move the plane.
    const ImageFit zoomed = fitImage(100, 50, 1000, 800, 480, 270, 3.0, {-200, 40});
    const WorldPoint panel2 = worldToPanel(zoomed, p, output);
    const std::optional<WorldPoint> back2 = panelToWorld(zoomed, panel2.x, panel2.y, output);
    require(back2 && std::abs(back2->x - p.x) < 1e-9, "zooming the picture keeps the plane point");
}

MM_TEST(sameStepsForTwoFrameDivisionsGiveSameEvents) {
    PreviewScene scene = testScene();
    SceneInstance a;
    a.id = "a";
    a.effect = "sparks";
    scene.instances.push_back(a);
    SceneInstance b = a;
    b.id = "b";
    b.startSeconds = .1;
    b.end = EndRule::StopAt;
    b.endSeconds = .15;
    b.pose.position = {1, 0};
    scene.instances.push_back(b);
    scene.events.push_back({.id = "again", .atSeconds = .3, .kind = SceneEventKind::Start, .instance = "a"});
    scene.events.push_back({.id = "cut", .atSeconds = .35, .kind = SceneEventKind::CameraCut});
    const auto scenario = scenarioOf(scene, {fixture("sparks", "sparks")});

    auto drive = [&](const std::vector<double>& frames) {
        PreviewClock clock({.stepSeconds = scene.stepSeconds, .maxCatchUpSeconds = 1, .maxLeadSteps = 1000});
        PreviewRun run;
        run.setScenario(scenario);
        clock.play();
        for (const double f : frames) {
            const ClockTick tick = clock.advance(f, run.step());
            run.seek(tick.step);
        }
        return std::make_pair(run.applied(), run.system()->records());
    };
    const std::vector<double> even(30, 1. / 60);
    const std::vector<double> uneven = {.004, .03, .0123, .07, .001, .2 - .004 - .03 - .0123 - .07 - .001,
                                        .1,   .2};
    const auto [evenActions, evenRecords] = drive(even);
    const auto [unevenActions, unevenRecords] = drive(uneven);
    require(!evenActions.empty() && evenActions.size() == unevenActions.size(), "as many actions");
    for (std::size_t i = 0; i < evenActions.size(); ++i) {
        require(evenActions[i].step == unevenActions[i].step &&
                    evenActions[i].kind == unevenActions[i].kind &&
                    evenActions[i].instance == unevenActions[i].instance &&
                    evenActions[i].activation == unevenActions[i].activation,
                "the same action at the same step");
    }
    require(sameRecords(evenRecords, unevenRecords), "the same births and events");
    // Times become steps by Aether's half-open rule: 0.1 s at 1/60 is step 6, 0.25 s step 15.
    const auto stop = std::find_if(evenActions.begin(), evenActions.end(), [](const AppliedAction& x) {
        return x.kind == ScheduledAction::Kind::Stop;
    });
    require(stop != evenActions.end() && stop->step == 15, "the stop rule at 0.1 + 0.15 s is step 15");
    require(PreviewClock::nearestStep(.42, 1. / 60) == 25, "0.42 s shows step 25");
    require(PreviewClock::nearestStep(2.5 / 60, 1. / 60) == 3, "a tie goes to the later step");
}

MM_TEST(loopBoundaryFiresEventOncePerPass) {
    PreviewScene scene = testScene();
    SceneInstance a;
    a.id = "a";
    a.effect = "sparks";
    a.startSeconds.reset();
    scene.instances.push_back(a);
    const double dt = scene.stepSeconds;
    scene.events.push_back(
        {.id = "atIn", .atSeconds = 6 * dt, .kind = SceneEventKind::Start, .instance = "a"});
    scene.events.push_back(
        {.id = "atOut", .atSeconds = 12 * dt, .kind = SceneEventKind::Start, .instance = "a"});
    const auto scenario = scenarioOf(scene, {fixture("sparks", "sparks")});
    PreviewClock clock({.stepSeconds = dt, .maxCatchUpSeconds = 1, .maxLeadSteps = 1000});
    clock.setLoop(6, 12);
    PreviewRun run;
    run.setScenario(scenario);
    run.seek(clock.step());
    clock.play();
    int wraps = 0;
    for (int frame = 0; frame < 20 && wraps < 3; ++frame) {
        const ClockTick tick = clock.advance(1.5 * dt, run.step()); // frames of one and a half steps
        require(tick.step >= 6 && tick.step < 12, "the clock stays in [in, out)");
        run.seek(tick.step);
        const auto& log = run.applied();
        const auto atIn =
            std::count_if(log.begin(), log.end(), [](const AppliedAction& x) { return x.step == 6; });
        const auto atOut =
            std::count_if(log.begin(), log.end(), [](const AppliedAction& x) { return x.step == 12; });
        require(atIn == (run.step() > 6 ? 1 : 0), "the event at In fires once in this pass");
        require(atOut == 0, "the event at Out never fires inside the loop");
        wraps += tick.wrapped ? 1 : 0;
    }
    require(wraps == 3 && clock.passes() == 3, "three passes, each reconstructed");
}

MM_TEST(effectLightPreviewFades) {
    const auto json = JsonText::parse(R"({"schema":"prkos.aether.effect/1","id":"flare","name":"Flare"})");
    const auto added = addEffectLight(*json);
    require(added.ok, "create a light-only effect");
    PreviewScene scene = testScene();
    scene.fog.medium.atmosphere = .2;
    scene.instances.push_back({.id = "burst", .effect = "flare"});
    PreviewRun run;
    run.setScenario(scenarioOf(scene, {{.id = "flare", .text = added.text}}));
    const auto peak = [&](int step, bool enabled) {
        run.seek(step);
        RenderRequest request{.output = {64, 36}, .channel = aether::View::Light};
        request.effectLights = enabled;
        const auto frame = run.render(request);
        float brightest = 0;
        for (const auto& pixel : frame->reference.light.cells) {
            brightest = std::max(brightest, pixel.peak());
        }
        return brightest;
    };
    const float start = peak(1, true), fading = peak(24, true);
    require(start > fading && fading > 0 && peak(24, false) == 0 && peak(120, true) == 0,
            "the effect's own light reaches the preview, obeys the light switch and expires");
}

MM_TEST(pausedRerenderAddsNothing) {
    PreviewScene scene = testScene();
    scene.fog.medium.atmosphere = .2;
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    scene.instances.push_back(boom);
    scene.obstacles.push_back(wallAt("wall", 2, 3));
    const auto scenario = scenarioOf(scene, {fixture("explosion", "explosion")});
    PreviewRun run;
    run.setScenario(scenario);
    run.seek(8);
    const aether::EffectSystem& system = *run.system();
    const std::size_t records = system.records().size();
    const std::vector<float> density = system.medium().density().cells;
    const int particles = system.telemetry().particles;
    const RenderRequest request{
        .output = {64, 36}, .fog = aether::FogMode::Ambient, .probe = WorldPoint{2, 0}};
    const auto first = run.render(request);
    // Inspect Lighting: the wall moved and a lamp added, while paused.
    PreviewScene edited = scene;
    edited.obstacles[0].pose.position = {-2, 0};
    edited.lights.push_back({.id = "lamp", .pose = {{0, -1}, 0}, .intensity = 8});
    const auto second = run.render(request, &edited);
    for (const auto& frame : {first, second}) {
        require(frame->renderFrame.steps == 0, "a paused frame runs no step");
        require(std::all_of(frame->renderFrame.born.begin(), frame->renderFrame.born.end(),
                            [](int n) { return n == 0; }),
                "no births");
    }
    require(system.records().size() == records, "no new records: no birth, no event");
    require(system.medium().density().cells == density, "no density injected, no impulse moved it");
    require(system.telemetry().particles == particles, "the same particles");
    require(run.step() == 8, "the step did not move");
    require(second->inspected && !first->inspected, "the inspected frame says so");
    require(first->probe && second->probe && first->probe->lightMask && *first->probe->lightMask > .9f,
            "the wall at x = 2 blocks light before the edit");
    require(!second->probe->lightMask || *second->probe->lightMask < .1f, "after the move the place is open");
    require(second->probe->collisionMask && *second->probe->collisionMask > .9f,
            "the history's collisions keep the old geometry until a replay");
    run.seek(9);
    require(system.records().size() > records || run.step() == 9, "the run goes on from the same state");
}

MM_TEST(replayToStepGivesSameState) {
    PreviewScene scene = testScene();
    scene.fog.medium.atmosphere = .1;
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    boom.pose.position = {-1, 0};
    scene.instances.push_back(boom);
    SceneInstance sparks;
    sparks.id = "sparks";
    sparks.effect = "sparks";
    sparks.startSeconds = .05;
    scene.instances.push_back(sparks);
    SceneObstacle floor = wallAt("floor", 0, .3);
    floor.shape.widthM = 10;
    floor.pose.position = {0, 1};
    scene.obstacles.push_back(floor);
    SceneTrack slide{.id = "slide", .target = TrackTarget::Instance, .object = "sparks"};
    slide.keys = {{.atSeconds = 0, .value = {1, 0}}, {.atSeconds = 1, .value = {2, -1}}};
    scene.tracks.push_back(slide);
    const auto scenario = scenarioOf(scene, {fixture("explosion", "explosion"), fixture("sparks", "sparks")});
    const RenderRequest request{.output = {32, 18}, .fog = aether::FogMode::None};

    PreviewRun run;
    run.setScenario(scenario);
    run.seek(12);
    const auto records = run.system()->records();
    const auto before = run.render(request);
    const std::vector<float> density = run.system()->medium().density().cells;
    const SeekOutcome ahead = run.seek(32);
    require(!ahead.replayed && ahead.reached == 32, "forward from the state");
    const SeekOutcome back = run.seek(12);
    require(back.replayed && back.reached == 12, "back is a replay from step 0");
    require(sameRecords(records, run.system()->records()), "the same records after the replay");
    require(run.system()->medium().density().cells == density, "the same medium");
    const auto after = run.render(request);
    require(before->reference.output.cells.size() == after->reference.output.cells.size(), "same size");
    bool samePicture = true;
    for (std::size_t i = 0; i < before->reference.output.cells.size(); ++i) {
        samePicture = samePicture &&
                      before->reference.output.cells[i].colour == after->reference.output.cells[i].colour;
    }
    require(samePicture, "the same particles drawn at the same places");
    require(before->records.births > 0, "the explosion was born");
}

MM_TEST(fullWallLeavesNoDirectLightBehindIt) {
    PreviewScene scene = testScene();
    scene.lights.push_back({.id = "source", .pose = {{-3, 0}, 0}, .radiusM = .1, .intensity = 20});
    scene.obstacles.push_back(wallAt("wall", 0, 40)); // across the whole extended area
    const auto start = std::chrono::steady_clock::now();
    PreviewRun run;
    run.setScenario(scenarioOf(scene, {}));
    const auto frame = run.render({.output = {160, 90}, .channel = aether::View::Light});
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    require(frame->reference.transferRan, "the transfer ran");
    const aether::GridMap& map = frame->reference.transfer.map;
    const aether::Grid<aether::Rgb>& light = frame->reference.light;
    double front = 0, behind = 0;
    int frontCells = 0;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            const WorldPoint c = map.cellCentre(i, j);
            if (c.x > -2.5 && c.x < -.5 && std::abs(c.y) < 2) {
                front += light.at(i, j).peak();
                ++frontCells;
            } else if (c.x > .5) {
                behind = std::max(behind, double(light.at(i, j).peak()));
            }
        }
    }
    front /= std::max(frontCells, 1);
    require(front > 1e-2, "light reaches the space in front of the wall");
    require(behind < front * 1e-4,
            "no direct light behind a full wall: " + std::to_string(behind) + " vs " + std::to_string(front));
    // A slit wall in its place lets light through its openings.
    PreviewScene slits = scene;
    slits.obstacles[0] = wallAt("wall", 0, 40, 3, .5);
    run.setScenario(scenarioOf(slits, {}));
    const auto open = run.render({.output = {160, 90}, .channel = aether::View::Light});
    double through = 0;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            if (open->reference.transfer.map.cellCentre(i, j).x > .5) {
                through = std::max(through, double(open->reference.light.at(i, j).peak()));
            }
        }
    }
    require(through > behind * 100 + 1e-6, "the slits let light through");
    require(ms < 5000, "small and fast enough for a test: " + std::to_string(ms) + " ms");
}

MM_TEST(missingEffectIsReportedLocally) {
    PreviewScene scene = testScene();
    SceneInstance ghost;
    ghost.id = "ghost";
    ghost.effect = "no-such-effect";
    scene.instances.push_back(ghost);
    scene.obstacles.push_back(wallAt("wall", 0, 2));
    PreviewRun run;
    run.setScenario(scenarioOf(scene, {}));
    run.seek(3);
    require(!run.notes().empty() && run.notes()[0].find("no-such-effect") != std::string::npos,
            "the instance names the missing effect");
    require(!run.applied().empty() && !run.applied()[0].done, "its start was refused, nothing else");
    const auto frame = run.render({.output = {32, 18}, .fog = aether::FogMode::None});
    require(frame->silhouettes.size() == 1, "the basic shapes still work");
}

MM_TEST(workerTakesNewestRequestAndShutsDown) {
    PreviewScene scene = testScene();
    SceneInstance a;
    a.id = "a";
    a.effect = "sparks";
    scene.instances.push_back(a);
    const auto scenario = scenarioOf(scene, {fixture("sparks", "sparks")});
    std::uint64_t last = 0;
    {
        PreviewWorker worker;
        worker.submit({.scenario = scenario, .targetStep = 2000, .render = false});
        worker.submit({.scenario = scenario, .targetStep = 3000, .render = false});
        last = worker.submit({.scenario = scenario,
                              .targetStep = 4,
                              .render = true,
                              .view = {.output = {32, 18}, .fog = aether::FogMode::None}});
        const auto result = worker.waitFor(last, std::chrono::seconds(20));
        require(result && result->generation == last, "the newest request's result");
        require(result->step == 4 && result->reachedTarget && result->frame, "at its target, drawn");
        require(worker.latest()->generation == last, "nothing older replaces it");
        // A long request is left running: the destructor must stop it.
        worker.submit({.scenario = scenario, .targetStep = 100000, .render = false});
    }
    require(last == 3, "generations count the submissions");
}

MM_TEST(startingScenesReadAndKeepTheirText) {
    const std::filesystem::path folder =
        (aetherFixtures() / ".." / ".." / ".." / ".." / "assets" / "michelsonMorley" / "scenes")
            .lexically_normal();
    const std::vector<std::string> names = {"neutral",      "fog-chamber",    "moving-gate",
                                            "crawler-beam", "night-sequence", "camera-edge"};
    for (const std::string& name : names) {
        const std::string text = readCanonicalText(folder / (name + ".scene.json"));
        const SceneReadResult read = readScene(text);
        require(read.ok(), name + " reads: " + (read.problems.empty() ? "" : read.problems[0].text()));
        require(read.unknownFields.empty(), name + " has no unknown field");
        require(read.scene.id == name, name + " has its file's id");
        require(writeScene(read.scene) == text, name + " is written as it is stored");
        for (const SceneInstance& i : read.scene.instances) {
            require(i.effect == "furnace-burst" || i.effect == "spark-burst" || i.effect == "crawler-lamp",
                    name + ": " + i.effect + " is one of the starting effects");
        }
        for (const SceneObstacle& o : read.scene.obstacles) {
            if (o.id == "crawler" || o.id == "protagonist") {
                require(o.note.find("stand-in shape") != std::string::npos,
                        name + ": " + o.id + " says stand-in");
            }
        }
    }
    // Ten explosions are one instance with ten activations: one transfer, not ten systems.
    const SceneReadResult night = readScene(readText(folder / "night-sequence.scene.json"));
    const int furnace = instanceIndex(night.scene, "furnace");
    const std::vector<ScheduledAction> schedule = sceneSchedule(night.scene, 1000);
    const auto starts = std::count_if(schedule.begin(), schedule.end(), [&](const ScheduledAction& a) {
        return a.kind == ScheduledAction::Kind::Start && a.instance == furnace;
    });
    const auto stops = std::count_if(schedule.begin(), schedule.end(), [&](const ScheduledAction& a) {
        return a.kind == ScheduledAction::Kind::Stop && a.instance == furnace;
    });
    require(starts == 10 && stops == 10, "ten starts and ten stops of one instance");
    require(sceneSchedule(night.scene, 1000).size() == schedule.size(),
            "the same schedule from the same scene");
    // Without the effects the scene still runs: the instances report locally, the shapes are drawn.
    PreviewRun run;
    run.setScenario(scenarioOf(night.scene, {}));
    run.seek(40);
    require(!run.notes().empty() && run.notes()[0].find("not loaded") != std::string::npos,
            "missing effects are reported: " + (run.notes().empty() ? std::string() : run.notes()[0]));
    const auto frame = run.render({.output = {32, 18}, .fog = aether::FogMode::None});
    require(frame->silhouettes.size() == night.scene.obstacles.size(), "every shape drawn");
}
