// aether.*: the rules of prkos::aether that hold without a window or a GPU.
//
//     aether_tests <rule> <fixtures folder>
//
// One rule per behaviour AETHER_10 asks to check, plus the parts the work order relies on (plans, the
// composition's arithmetic, the random streams the GPU shares). The R-HRC rules run the CPU reference; they
// say nothing about the GPU's shaders, which are not compiled here.
#include "prkos/aether/backdrop.hpp"
#include "prkos/aether/beamMouth.hpp"
#include "prkos/aether/composite.hpp"
#include "prkos/aether/flipbook.hpp"
#include "prkos/aether/fogEdges.hpp"
#include "prkos/aether/gpuPlan.hpp"
#include "prkos/aether/library.hpp"
#include "prkos/aether/plane.hpp"
#include "prkos/aether/quality.hpp"
#include "prkos/aether/random.hpp"
#include "prkos/aether/reference.hpp"
#include "prkos/aether/retire.hpp"
#include "prkos/aether/system.hpp"
#include "prkos/aether/transfer.hpp"
#include "prkos/geometry/perspective.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace prkos::aether;
using prkos::WorldPoint;
namespace fs = std::filesystem;

fs::path fixtures;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::string readFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    require(bool(in), "cannot read " + file.string());
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

bool hasProblemAt(const std::vector<Problem>& problems, const std::string& path) {
    return std::any_of(problems.begin(), problems.end(), [&](const Problem& p) { return p.path == path; });
}

std::string listOf(const std::vector<Problem>& problems) {
    std::string s;
    for (const Problem& p : problems) {
        s += "\n  " + p.text();
    }
    return s;
}

/// A frame of `seconds` for a camera at the origin (16 x 9 m on a 1920 x 1080 view).
FrameContext frameOf(std::uint64_t n, double seconds, bool paused = false) {
    FrameContext f;
    f.frame = n;
    f.elapsedSeconds = seconds;
    f.paused = paused;
    f.current.viewport = {1920, 1080, 1920, 1080};
    f.previous = f.current;
    return f;
}

float peakOf(const Grid<Rgb>& g) {
    float m = 0;
    for (const Rgb& c : g.cells) {
        m = std::max(m, c.peak());
    }
    return m;
}

// ---- Loading ----------------------------------------------------------------------------------------------

/// A valid definition, then an invalid edit of the same id: the old one stays active and the error names
/// the field. Invalid files are refused with the field, what was there and what was expected.
void loader() {
    EffectLibrary library;
    const StageReport first = library.stageFile(fixtures / "valid/sparks.json");
    require(first.accepted, "sparks.json was refused:" + listOf(first.problems));
    library.commit();
    const auto active = library.find("sparks");
    require(active != nullptr, "sparks is not active after its commit");

    const StageReport broken = library.stageFile(fixtures / "invalid/sparks-broken.json");
    require(!broken.accepted, "an edit with a negative lifetime was accepted");
    require(hasProblemAt(broken.problems, "/emitters/0/particle/lifetime"),
            "the refusal does not name the lifetime:" + listOf(broken.problems));
    library.commit();
    require(library.find("sparks") == active, "a refused edit replaced the active version");
    require(!library.rejection("sparks").empty(), "the refusal is not kept for the report");

    const std::map<std::string, std::string> refused{
        {"invalid/unknown-field.json", "/emitters/0/particle/lifetme"},
        {"invalid/cycle.json", "/emitters/1/events"},
        {"invalid/frames.json", "/textures/0/frames"},
        {"invalid/schema.json", "/schema"}};
    for (const auto& [file, path] : refused) {
        const ParseResult r = parseEffect(readFile(fixtures / file), file);
        require(!r.ok(), file + " was accepted");
        require(hasProblemAt(r.problems, path),
                file + " is not refused at " + path + ":" + listOf(r.problems));
        for (const Problem& p : r.problems) {
            require(!p.received.empty() && !p.expected.empty(), file + ": a problem without what or why");
        }
    }

    // Without an image probe the atlas's pixel size cannot be checked: said, not hidden.
    const ParseResult explosion = parseEffect(readFile(fixtures / "valid/explosion.json"), "explosion.json");
    require(explosion.ok(), "explosion.json was refused:" + listOf(explosion.problems));
    require(!explosion.unchecked.empty(), "the unchecked pixel size is not reported");
    // With one, a size that does not divide into the grid is a problem of the path.
    const ImageProbe wrong = [](const std::string&) { return std::optional<GridSize>(GridSize{510, 256}); };
    const ParseResult sized =
        parseEffect(readFile(fixtures / "valid/explosion.json"), "explosion.json", wrong);
    require(hasProblemAt(sized.problems, "/textures/0/path"), "a 510-pixel atlas of 4 columns was accepted");

    // Effects that start each other: a cycle across files is refused at staging.
    EffectLibrary chain;
    const auto effectWith = [](const std::string& id, const std::string& target) {
        return R"({"schema": "prkos.aether.effect/1", "id": ")" + id +
               R"(", "emitters": [{"id": "e", "bursts": [{"at": 0, "count": 1}], "events": [{"on": "death", "effect": ")" +
               target + R"("}]}]})";
    };
    const std::string leaf =
        R"({"schema": "prkos.aether.effect/1", "id": "b", "emitters": [{"id": "e", "rate": 1}]})";
    require(chain.stage(leaf, "b").accepted, "a plain effect was refused");
    chain.commit();
    require(chain.stage(effectWith("a", "b"), "a").accepted, "an effect that starts a known one was refused");
    chain.commit();
    require(!chain.stage(effectWith("b", "a"), "b").accepted,
            "a cycle of effects that start each other was accepted");
}

// ---- Lifetimes
// ---------------------------------------------------------------------------------------------

/// A killed and released instance's slot is taken by a new one: the old handle changes nothing. Stopping
/// twice is stopping once.
void lifetime() {
    EffectLibrary library;
    require(library.stageFile(fixtures / "valid/sparks.json").accepted, "sparks.json was refused");
    EffectSystem effects(library, {.instanceCapacity = 1, .recordBirths = true});
    effects.beginFrame(frameOf(0, 0), {});
    const Handle old = effects.create("sparks", {}, 7);
    require(bool(old), "no instance was made");
    effects.start(old);
    effects.release(old);
    effects.kill(old);
    effects.beginFrame(frameOf(1, 1. / 60), {});
    require(!effects.alive(old), "a killed, released instance is still there");

    const Handle fresh = effects.create("sparks", {}, 8);
    require(bool(fresh), "the freed slot was not given out again");
    require(fresh.index == old.index && fresh.generation != old.generation,
            "the slot was not reused as expected");
    effects.start(fresh);
    effects.beginFrame(frameOf(2, 1. / 60), {});
    const int staleBefore = effects.telemetry().staleHandles;
    effects.kill(old);
    effects.stop(old);
    effects.beginFrame(frameOf(3, 1. / 60), {});
    require(effects.alive(fresh) && !effects.ended(fresh), "the old handle ended the new instance");
    require(effects.telemetry().staleHandles == staleBefore + 2, "stale handles are not counted");

    effects.stop(fresh);
    effects.stop(fresh);
    effects.beginFrame(frameOf(4, 1. / 60), {});
    const std::size_t births = effects.records().size();
    effects.stop(fresh);
    effects.beginFrame(frameOf(5, 0), {});
    require(effects.records().size() == births, "a repeated stop started something");
}

// ---- Time
// --------------------------------------------------------------------------------------------------

std::vector<EffectSystem::Record> playFor(const std::vector<double>& frames, bool pauses) {
    EffectLibrary library;
    require(library.stageFile(fixtures / "valid/sparks.json").accepted, "sparks.json was refused");
    require(library.stageFile(fixtures / "valid/explosion.json").accepted, "explosion.json was refused");
    EffectSystem effects(library, {.stepSeconds = 1. / 120, .maxSteps = 8, .recordBirths = true});
    effects.beginFrame(frameOf(0, 0), {});
    effects.start(effects.create("sparks", {.position = {0, 0}}, 11));
    effects.start(effects.create("explosion", {.position = {2, 0}}, 12));
    std::uint64_t n = 1;
    for (const double seconds : frames) {
        effects.beginFrame(frameOf(n++, seconds), {});
        if (pauses) {
            effects.beginFrame(frameOf(n++, .1, true), {}); // time passes, the game is paused
        }
    }
    return effects.records();
}

/// The same time divided into frames differently, with or without pauses between them, gives the same
/// births and events at the same steps, each once.
void timing() {
    std::vector<double> even(120, 1. / 120);
    std::vector<double> uneven;
    for (int i = 0; uneven.size() < 200; i++) {
        uneven.push_back(i % 3 == 0 ? 3. / 120 : (i % 3 == 1 ? .5 / 120 : .5 / 120));
    }
    // Trim the uneven list to exactly one second.
    double sum = 0;
    std::vector<double> second;
    for (const double s : uneven) {
        if (sum + s > 1 + 1e-12) {
            break;
        }
        second.push_back(s);
        sum += s;
    }
    if (sum < 1 - 1e-12) {
        second.push_back(1 - sum);
    }
    const auto a = playFor(even, false);
    const auto b = playFor(second, false);
    const auto c = playFor(even, true);
    require(!a.empty(), "nothing was born");
    const auto same = [](const std::vector<EffectSystem::Record>& x,
                         const std::vector<EffectSystem::Record>& y) {
        if (x.size() != y.size()) {
            return false;
        }
        for (std::size_t i = 0; i < x.size(); i++) {
            if (x[i].step != y[i].step || x[i].instance != y[i].instance || x[i].emitter != y[i].emitter ||
                x[i].ordinal != y[i].ordinal || x[i].kept != y[i].kept || x[i].what != y[i].what) {
                return false;
            }
        }
        return true;
    };
    require(same(a, b), "another division of the same second changed the births (" +
                            std::to_string(a.size()) + " against " + std::to_string(b.size()) + ")");
    require(same(a, c), "pauses changed the births");

    // The births of one step leave spread over it, not in a clump: a straight stream at 2 m/s.
    EffectLibrary streams;
    const StageReport jet = streams.stage(
        R"({"schema": "prkos.aether.effect/1", "id": "jet", "emitters": [{"id": "e", "rate": 600,
            "particle": {"lifetime": 1, "speed": 2, "directionDeg": 0, "spreadDeg": 0, "size": 0.01}}]})",
        "jet");
    require(jet.accepted, "the stream was refused:" + listOf(jet.problems));
    streams.commit();
    const double step = 1. / 120;
    EffectSystem stream(streams, {.stepSeconds = step});
    stream.beginFrame(frameOf(0, 0), {});
    stream.start(stream.create("jet", {}, 1));
    const FrameProducts& shown = stream.beginFrame(frameOf(1, step), {});
    std::vector<double> xs;
    for (const SpriteInstance& sprite : shown.sprites) {
        xs.push_back(sprite.position.x);
    }
    std::sort(xs.begin(), xs.end());
    require(xs.size() >= 2, "the stream had fewer than two births in its first step");
    const double gap = 2 * step / double(xs.size());
    for (std::size_t k = 0; k + 1 < xs.size(); k++) {
        require(std::abs(xs[k + 1] - xs[k] - gap) < 1e-9, "the births of one step left in a clump");
    }
    require(xs.back() < 2 * step, "a particle moved further than the step it lived");
}

/// A beam's line: along its emitter's segment by itself, or as given; each point's fade reaches its colour
/// and its light.
void beams() {
    EffectLibrary library;
    const auto effect = library.stage(R"({
        "schema":"prkos.aether.effect/1","id":"streak","emitters":[
        {"id":"line","shape":{"kind":"segment","offset":[-2,0],"to":[2,0]},
         "particle":{"colourOverLife":[[0,[1,0.6,0.2]],[1,[1,0.6,0.2]]],
                     "emissionOverLife":[[0,5],[1,5]]},
         "render":{"kind":"beam","blend":"additive","width":0.8,"softness":1}}]})",
                                      "streak");
    require(effect.accepted, listOf(effect.problems));
    library.commit();
    EffectSystem system(library, {.stepSeconds = 1. / 60});
    const Handle streak = system.create("streak", {}, 1);
    system.start(streak);
    const auto lightOf = [](const FrameProducts& products) {
        double sum = 0;
        for (const FieldSplat& s : products.splats) {
            sum += s.emission.peak();
        }
        return sum;
    };
    const auto& alone = system.beginFrame(frameOf(1, 1. / 60), {});
    require(alone.ribbons.size() == 1, "a beam without a line was not drawn along its segment");
    const Ribbon& own = alone.ribbons.front();
    require(own.softness == 1 && own.points.size() == own.fade.size() && own.fade.front() < .01f &&
                own.fade.back() < .01f && own.fade[own.fade.size() / 2] > .95f,
            "a beam along its segment does not go out at both ends");
    const std::array<WorldPoint, 3> line{WorldPoint{0, 0}, WorldPoint{1, 0}, WorldPoint{1, 1}};
    system.setPolyline(streak, "line", line);
    const double full = lightOf(system.beginFrame(frameOf(2, 1. / 60), {}));
    const std::array<float, 3> fades{0, .5f, 0};
    system.setPolyline(streak, "line", line, fades);
    const auto& faded = system.beginFrame(frameOf(3, 1. / 60), {});
    require(faded.ribbons.size() == 1 && faded.ribbons.front().points.size() == 3 &&
                std::ranges::equal(faded.ribbons.front().fade, fades),
            "the fades given with a line did not reach its ribbon");
    require(full > 0 && lightOf(faded) > 0 && lightOf(faded) < .6 * full,
            "the fades given with a line did not dim its light");
}

void collisions() {
    EffectLibrary library;
    const auto effect = library.stage(R"({
        "schema":"prkos.aether.effect/1","id":"shot","emitters":[
        {"id":"spark","bursts":[{"at":0,"count":1}],
         "particle":{"speed":24,"lifetime":1,"directionDeg":0,"spreadDeg":0,
                     "collision":"bounce","restitution":1},
         "render":{"kind":"sprite","trailStrength":0.4,"trailPoints":14,"trailSeconds":0.16}},
        {"id":"ember","bursts":[{"at":0,"count":1}],
         "particle":{"speed":24,"lifetime":1,"directionDeg":0,"spreadDeg":0,"collision":"die"}}]})",
                                      "shot");
    require(effect.accepted, listOf(effect.problems));
    library.commit();
    constexpr double dt = 1. / 60;
    EffectSystem system(library, {.stepSeconds = dt});
    require(!gpuEligible(*library.find("shot"), 0), "the GPU particle step has no trail history");
    system.start(system.create("shot", {}, 123));
    FrameInputs inputs{};
    // Both endpoints of the first step are clear. A coarse optical cell covers the
    // emitter, while the actual wall is only 2 cm thick, 13 cm to its right.
    const std::array<float, 4> solid{1, 1, 1, 1};
    inputs.obstacles.collision = {{{-1, -1, 1, 1}, {2, 2}}, solid};
    inputs.particleSolids = {[](WorldPoint p) { return p.x >= .13 && p.x < .15; }, .02};
    // A burst is born at the end of the first step.
    const auto& born = system.beginFrame(frameOf(1, dt), inputs);
    require(born.sprites.size() == 2 && born.ribbons.empty() && !system.telemetry().contacts,
            "a trail cannot start before its spark moves");
    const auto& hit = system.beginFrame(frameOf(2, dt), inputs);
    require(hit.sprites.size() == 1 && system.telemetry().contacts == 2,
            "a fast particle missed the thin wall or an ember survived contact");
    const double x = hit.sprites.front().position.x;
    require(x >= .11 && x < .13, "the bounce used the coarse smoke mask or crossed the wall");
    auto wide = frameOf(3, dt);
    wide.current.camera.zoom = .25;
    const auto& away = system.beginFrame(wide, inputs);
    require(away.sprites.size() == 1 && away.sprites.front().position.x < 0 && !system.telemetry().contacts,
            "the spark must reflect and leave the wall even while zooming out");
    require(away.ribbons.size() == 1, "only the surviving spark should leave a trail");
    const auto& trail = away.ribbons.front();
    require(trail.points.size() == 3 && trail.points.front().x == 0 && trail.points[1].x == x &&
                trail.points.back() == away.sprites.front().position,
            "the trail lost the bounce or separated from its sprite");
    require(trail.fade.size() == 3 && trail.fade.front() < trail.fade[1] &&
                trail.fade[1] < trail.fade.back() && trail.fade.back() == .4f,
            "the trail must fade towards its old end");
    for (int step = 4; step <= 18; ++step) {
        const auto& moved = system.beginFrame(frameOf(step, dt), inputs);
        require(moved.ribbons.size() == 1 &&
                    moved.ribbons.front().points.back() == moved.sprites.front().position,
                "the trail detached when its ring wrapped");
        if (step == 18) {
            const auto& points = moved.ribbons.front().points;
            require(points.front().x < -2, "the trail retained expired points");
            require(points.size() < 10, "straight spans were not compacted");
        }
    }
}

void blastBoundaries() {
    EffectLibrary library;
    const auto effect = library.stage(R"({
        "schema":"prkos.aether.effect/1","id":"blast","obstacleRadius":5,
        "emitters":[
          {"id":"cloud","bursts":[{"at":0,"count":1}],"particle":{"size":4},
           "render":{"anchor":[0.5,0.95]}},
          {"id":"flare","bursts":[{"at":0,"count":1}],"particle":{"size":4},
           "render":{"layer":"front"}}],
        "lights":[{"id":"base","intensity":1},{"id":"cap","offset":[0,-2],"intensity":1}],
        "medium":[{"kind":"puff","radius":2,"amount":1}]})",
                                      "blast");
    require(effect.accepted, listOf(effect.problems));
    library.commit();
    constexpr double dt = 1. / 60;
    EffectSystem system(library, {.stepSeconds = dt});
    system.start(system.create("blast", {}, 123));
    FrameInputs inputs{};
    inputs.particleSolids = {[](WorldPoint p) { return p.y <= -1 || (p.x >= .13 && p.x < .15); }, .02, 1};
    const auto& burst = system.beginFrame(frameOf(1, dt), inputs);
    require(burst.sprites.size() == 2, "missing plume or glare");
    const auto& cloud = burst.sprites.front();
    const auto& glare = burst.sprites.back();
    const auto survey = cloud.boundary;
    require(survey && survey->contains({-.5, 0}) && !survey->contains({.5, 0}) && !survey->contains({0, -2}),
            "the pressure front passed through a wall or was blocked in open air");
    require(cloud.size.x > 4 && cloud.size.y < 2 && burst.sources.size() == 1,
            "the plume or its light rose through the ceiling");
    require(glare.layer == Layer::Front && !glare.boundary && glare.size.x == 4 && glare.size.y == 4,
            "a wall clipped the optical flare");
    const auto& air = system.medium();
    const auto& map = air.densityGrid().map;
    float left = 0, right = 0;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            const auto p = map.cellCentre(i, j);
            if (p.x < -.25)
                left += air.density().at(i, j);
            if (p.x > .25)
                right += air.density().at(i, j);
        }
    }
    require(left > 0 && right == 0, "smoke was deposited through the wall");
    auto wide = frameOf(2, 0, true);
    wide.current.camera.zoom = .25;
    require(system.beginFrame(wide, inputs).sprites.front().boundary == survey,
            "zooming rebuilt the survey of a static level");
    inputs.particleSolids = {[](WorldPoint) { return false; }, .02, 2};
    const auto& open = system.beginFrame(frameOf(3, 0, true), inputs);
    require(open.sources.size() == 2 && open.sprites.front().size.y == 4 &&
                open.sprites.front().boundary->contains({.5, 0}),
            "the old ceiling still blocked a paused preview after an edit");
}

// ---- Sub-emitters and capacity
// -------------------------------------------------------------------------------

/// A full capacity refuses births in a controlled way and says so; a cycle of emitters is refused at load
/// (loader rule); events stay within their limits.
void subemitters() {
    EffectLibrary library;
    require(library.stageFile(fixtures / "valid/sparks.json").accepted, "sparks.json was refused");
    EffectSystem effects(library, {.particleCapacity = 20});
    effects.beginFrame(frameOf(0, 0), {});
    effects.start(effects.create("sparks", {}, 3));
    int refused = 0, most = 0;
    for (int i = 1; i <= 30; i++) {
        effects.beginFrame(frameOf(std::uint64_t(i), 1. / 60), {});
        refused += effects.telemetry().rejected[3] + effects.telemetry().evicted[3];
        most = std::max(most, effects.telemetry().particles);
    }
    require(most <= 20, "more particles than the capacity: " + std::to_string(most));
    require(refused > 0, "a full capacity refused nothing (or did not say so)");
}

// ---- Atlas
// -------------------------------------------------------------------------------------------------

/// A 4 x 2 grid from index 2 with five frames plays 2..6; a loop returns to 2, hold stays on 6, once ends;
/// index 7 is never read.
void atlas() {
    TextureDef t;
    t.columns = 4;
    t.rows = 2;
    t.first = 2;
    t.frames = 5;
    Animation a;
    a.clock = AnimationClock::Fps;
    a.fps = 1;
    a.interpolate = true;
    for (int k = 0; k < 5; k++) {
        require(flipbookFrame(t, a, k, 100, 0).a == 2 + k,
                "frame " + std::to_string(k) + " is not " + std::to_string(2 + k));
    }
    require(flipbookFrame(t, a, 5, 100, 0).a == 2, "a loop does not return to 2");
    require(flipbookFrame(t, a, 4.5, 100, 0).b == 2, "a loop does not blend into 2 after 6");
    a.end = AnimationEnd::Hold;
    require(flipbookFrame(t, a, 7, 100, 0).a == 6, "hold does not stay on 6");
    require(flipbookFrame(t, a, 4.5, 100, 0).b == 6, "hold blends past the last frame");
    a.end = AnimationEnd::Once;
    require(!flipbookFrame(t, a, 5, 100, 0).visible, "once is still shown after its last frame");
    for (const AnimationEnd end : {AnimationEnd::Loop, AnimationEnd::Hold, AnimationEnd::Once}) {
        a.end = end;
        for (double age = 0; age < 20; age += .125) {
            const FlipbookFrame f = flipbookFrame(t, a, age, 100, 0);
            require(f.a >= 2 && f.a <= 6 && f.b >= 2 && f.b <= 6, "a frame outside 2..6 was read");
        }
    }
    // Rows order: index 6 is column 2 of row 1; padding insets the rectangle.
    t.paddingPx = 2;
    const FrameRect r = frameRect(t, 6, {256, 128});
    require(std::abs(r.u0 - (128 + 2) / 256.f) < 1e-6f && std::abs(r.v0 - (64 + 2) / 128.f) < 1e-6f,
            "the rectangle of frame 6 is not where rows order puts it");
}

// ---- Mapping
// -----------------------------------------------------------------------------------------------

/// The same plane point maps to the same place through grids of different sizes, and a lattice-fixed grid
/// does not move for a view that moves by less than a cell.
void mapping() {
    const PlaneRect area{-3.2, 1.1, 12.8, 10.1};
    const GridMap coarse{area, {64, 36}}, fine{area, {512, 288}};
    for (const WorldPoint p : {WorldPoint{0, 2}, WorldPoint{-3.2, 1.1}, WorldPoint{7.77, 9.99}}) {
        const WorldPoint a = coarse.toPlane(coarse.toCells(p));
        const WorldPoint b = fine.toPlane(fine.toCells(a));
        require(std::abs(b.x - p.x) < 1e-9 && std::abs(b.y - p.y) < 1e-9, "a point moved between two grids");
    }
    const double cell = cellLadder(.06);
    const LatticeGrid before = placeOnLattice({0, 0, 16, 9}, {300, 170}, cell);
    const LatticeGrid after =
        placeOnLattice({.3 * cell, .2 * cell, 16 + .3 * cell, 9 + .2 * cell}, {300, 170}, cell);
    require(before.map.area == after.map.area, "the grid moved with a view that moved by less than a cell");
    const LatticeGrid moved = placeOnLattice({3 * cell, 0, 16 + 3 * cell, 9}, {300, 170}, cell);
    require(shiftOf(before, moved).dx == -3, "a shift of three cells is not three cells");
    // Every plan's images share their plane: the transfer's grid covers the extended rectangle.
    const TargetPlan plan = planTargets({}, {1920, 1080}, {0, 0, 16, 9}, 2);
    require(plan.light.map.area.left <= plan.extended.left &&
                plan.light.map.area.right >= plan.extended.right &&
                plan.light.map.area.top <= plan.extended.top &&
                plan.light.map.area.bottom >= plan.extended.bottom,
            "the transfer's grid does not cover the extended rectangle");
}

/// A texture that is opaque white everywhere, so that a sprite shows its own colour unchanged.
Rgba opaqueTexels(const EffectDefinition&, int, int, WorldPoint) {
    return {1, 1, 1, 1};
}

// ---- Medium
// ------------------------------------------------------------------------------------------------

/// Without sources and with zero density there is no fog layer and nothing behind is dimmed.
void medium() {
    const FogLook look;
    const Rgba none = fogFilm(look, 0, 0, {5, 5, 5});
    require(none == Rgba{}, "zero density made a film");
    Medium air;
    // The row recurrence must agree with the point sampler, including after a pan and a zoom.
    air.configure({.wind = {-.8, .2}, .swirl = 1.2, .swirlSizeM = .75, .seed = 42});
    for (const PlaneRect area :
         {PlaneRect{-60, -8, 4, -6}, PlaneRect{-57, -7, 7, -5}, PlaneRect{-150, -15, 106, -7}}) {
        air.place(area, {1024, 32}, {512, 16}, false);
        air.step(1. / 60, 12.5, {}, {}, {});
        const auto& velocity = air.velocityGrid().map;
        for (int j = 0; j < velocity.size.height; ++j) {
            for (int i = 0; i < velocity.size.width; ++i) {
                const auto ref = air.freeVelocity(velocity.cellCentre(i, j), 12.5);
                const auto v = air.velocity().at(i, j);
                require(std::abs(v.x - ref.x) < 1e-10 && std::abs(v.y - ref.y) < 1e-10,
                        "the swirl drifted away from the point sampler");
            }
        }
    }
    air.configure({.wind = {0, 0}, .swirl = 0, .atmosphere = 0});
    const TargetPlan plan = planTargets({.profile = Profile::Low}, {64, 36}, {0, 0, 16, 9}, .5);
    FrameProducts products;
    const EffectDefinition card;
    SpriteInstance s;
    s.position = {8, 4.5};
    s.size = {4, 4};
    s.colour = {.2f, .4f, .6f, 1};
    s.layer = Layer::Behind;
    s.texture = 0;
    s.effect = &card;
    products.sprites.push_back(s);
    ReferenceSettings opaque;
    opaque.sampler = opaqueTexels;
    const ReferenceFrame frame = renderReference(plan, products, {}, &air, opaque);
    const Paint centre = frame.output.at(32, 18);
    require(std::abs(centre.colour.r - .2f) < 1e-6f && std::abs(centre.colour.a - 1) < 1e-6f,
            "an empty medium dimmed what is behind it");

    // Smoke stays where it was put when the quality changes the grid (resampled, not cleared).
    Medium smoke;
    smoke.configure({.wind = {0, 0}, .swirl = 0, .decay = 0, .atmosphere = 0});
    smoke.place({0, 0, 16, 9}, {160, 90}, {80, 45}, false);
    const MediumPush puff{.kind = MediumKind::Puff, .centre = {8, 4.5}, .radius = 1, .amount = 1};
    smoke.step(1. / 60, 0, std::span<const MediumPush>(&puff, 1), {}, {});
    const auto mass = [](const Medium& m) {
        double sum = 0;
        for (const float d : m.density().cells) {
            sum += d;
        }
        const double cell = m.densityGrid().map.cellWidth();
        return sum * cell * cell;
    };
    // Distant wisps may skip the midpoint, but a new blast and the centre keep it.
    Medium fine({.wind = {.5, -.2}, .swirl = 1});
    fine.place({0, 0, 24, 8}, {240, 80}, {120, 40}, false);
    const DensitySplat wisps[] = {{{2, 4}, .6, .5}, {{12, 4}, .6, .5}, {{22, 4}, .6, .5}};
    fine.step(.1, 0, {}, wisps, {});
    Medium adaptive = fine;
    const MediumPush blast{.kind = MediumKind::Impulse, .centre = {22, 4}, .radius = 1, .amount = 3};
    fine.step(.05, .05, {&blast, 1}, {}, {});
    adaptive.step(.05, .05, {&blast, 1}, {}, {}, true, true);
    bool different = false;
    for (int j = 0; j < 80; ++j) {
        for (int i = 0; i < 240; ++i) {
            const bool same = fine.density().at(i, j) == adaptive.density().at(i, j);
            if (i < 50)
                different |= !same;
            else
                require(same, "adaptive transport changed the centre or an active blast");
        }
    }
    require(different && std::abs(mass(fine) - mass(adaptive)) < .01 * mass(fine),
            "distant smoke should use cheaper transport without losing mass");
    const double before = mass(smoke);
    smoke.place({0, 0, 16, 9}, {80, 45}, {40, 23}, false);
    require(before > 0 && std::abs(mass(smoke) - before) < .1 * before, "a smaller grid lost the smoke");
    smoke.clear();
    smoke.step(.1, .1, {}, {}, {});
    require(!smoke.hasSmoke() && mass(smoke) == 0, "an empty medium still carries smoke");

    // Cover a strip boundary and the clipped edges. A hollow only removes density added before it.
    smoke.place({0, 0, 32, 4}, {320, 40}, {160, 20}, true);
    const auto& map = smoke.densityGrid().map;
    const WorldPoint centreOfPuff = map.cellCentre(256, 20);
    const MediumPush add{.kind = MediumKind::Puff, .centre = centreOfPuff, .radius = .8, .amount = 2};
    const MediumPush remove{.kind = MediumKind::Hollow, .centre = centreOfPuff, .radius = .8, .amount = .5};
    const MediumPush pushes[]{add, remove};
    const DensitySplat splats[]{{centreOfPuff, .8, 2}, {map.cellCentre(0, 0), .1, 1}};
    smoke.step(.25, .25, pushes, splats, {});
    require(smoke.hasSmoke() && smoke.density().at(256, 20) == 1.5f && smoke.density().at(0, 0) == .25f,
            "clipped density sources lost their order or centre");
    require(smoke.density().at(255, 20) == smoke.density().at(257, 20),
            "a disc got clipped at a strip boundary");
    smoke.place({0, 0, 32, 4}, {320, 40}, {160, 20}, true);
    require(!smoke.hasSmoke() && mass(smoke) == 0, "a camera cut must clear the smoke flag");

    // Transport across many cells in one step, including the last bilinear neighbour. With no
    // external velocity readers an idle step must still decay pushes and wake for a new puff.
    const double cell = map.cellWidth();
    smoke.configure({.wind = {10.25 * cell, -3.5 * cell}, .swirl = 0, .decay = 0});
    const MediumPush point{
        .kind = MediumKind::Puff, .centre = map.cellCentre(30, 20), .radius = .5 * cell, .amount = 1};
    smoke.step(1, 1, {}, {}, {}, false);
    smoke.step(1, 2, {&point, 1}, {}, {}, false);
    smoke.step(1, 3, {}, {}, {}, false);
    require(std::abs(smoke.density().at(40, 16) - .375f) < 1e-6f &&
                std::abs(smoke.density().at(41, 17) - .125f) < 1e-6f &&
                std::abs(mass(smoke) - cell * cell) < 1e-6 && smoke.density().at(30, 20) == 0,
            "a fast moving puff was clipped or left stale density behind");
    smoke.step(1, 4, {}, {}, {}, false);
    require(std::abs(mass(smoke) - cell * cell) < 1e-6 && smoke.density().at(30, 20) == 0,
            "a reused buffer brought back stale smoke");

    // A row can receive smoke from distant columns of two different rows. Shift the grid
    // before transport, then add a source well outside the previous smoke.
    smoke.clear();
    smoke.configure({.wind = {-1.5 * cell, 2.5 * cell}, .swirl = 0, .decay = 0});
    const DensitySplat pair[]{{map.cellCentre(12, 4), .5 * cell, 1}, {map.cellCentre(300, 5), .5 * cell, 2}};
    smoke.step(1, 5, {}, pair, {});
    smoke.place({2 * cell, 0, 32 + 2 * cell, 4}, {320, 40}, {160, 20}, false);
    const DensitySplat fresh{map.cellCentre(160, 35), .5 * cell, 3};
    smoke.step(1, 6, {}, {&fresh, 1}, {});
    require(std::abs(smoke.density().at(8, 7) - .25f) < 1e-6f &&
                std::abs(smoke.density().at(297, 7) - .5f) < 1e-6f && smoke.density().at(160, 35) == 3 &&
                std::abs(mass(smoke) - 6 * cell * cell) < 1e-6,
            "a camera shift clipped neighbouring smoke ranges or a new source");
}

// ---- Transmittance
// -----------------------------------------------------------------------------------------

/// Two equal cells one after the other let through the product of what each lets through.
void transmittance() {
    for (const float rho : {0.f, .3f, 2.f}) {
        const float one = cellTransmittance(0, rho, 1.2f, .1f);
        const float two = cellTransmittance(0, rho, 1.2f, .2f);
        require(std::abs(two - one * one) < 1e-6f, "two cells are not the product of one");
    }
    // Through the transfer: one row, a source at the left, receivers beyond one and two half-open cells.
    TransferImage open({16, 1});
    open.emission.at(0, 0) = {1, 1, 1};
    TransferImage once = open, twice = open;
    once.transmittance.at(5, 0) = .5f;
    twice.transmittance.at(5, 0) = .5f;
    twice.transmittance.at(6, 0) = .5f;
    const float l0 = transferLight(open, 1).at(10, 0).r;
    const float l1 = transferLight(once, 1).at(10, 0).r;
    const float l2 = transferLight(twice, 1).at(10, 0).r;
    require(l0 > 0, "no light reached the receiver");
    require(std::abs(l1 / l0 - .5f) < 1e-4f && std::abs(l2 / l0 - .25f) < 1e-4f,
            "two half-open cells did not let through a quarter: " + std::to_string(l1 / l0) + ", " +
                std::to_string(l2 / l0));
}

// ---- R-HRC
// -------------------------------------------------------------------------------------------------

/// One source and an opaque wall from edge to edge: nothing reaches the other side.
void barrier() {
    TransferImage scene({64, 36});
    scene.emission.at(10, 18) = {4, 3, 2};
    for (int y = 0; y < 36; y++) {
        scene.transmittance.at(32, y) = 0;
    }
    const Grid<Rgb> light = transferLight(scene, .25);
    const float near = light.at(20, 18).peak();
    float far = 0;
    for (int y = 0; y < 36; y++) {
        for (int x = 33; x < 64; x++) {
            far = std::max(far, light.at(x, y).peak());
        }
    }
    require(near > 0, "no light on the source's side");
    require(far <= 1e-6f * near, "light passed the wall: " + std::to_string(far / near));
}

/// The same medium with source and receiver swapped carries the same light both ways.
void reciprocity() {
    TransferImage field({24, 15});
    std::uint32_t k = 0;
    for (float& t : field.transmittance.cells) {
        t = .3f + .7f * float(uniform(99, 0, k++, Draw::Keep));
    }
    const std::pair<int, int> p{3, 4}, q{19, 11};
    TransferImage fromP = field, fromQ = field;
    fromP.emission.at(p.first, p.second) = {1, 1, 1};
    fromQ.emission.at(q.first, q.second) = {1, 1, 1};
    const float pq = transferLight(fromP, 1).at(q.first, q.second).r;
    const float qp = transferLight(fromQ, 1).at(p.first, p.second).r;
    require(pq > 0, "no light crossed the medium");
    require(std::abs(pq - qp) <= 1e-4f * std::max(pq, qp),
            "not reciprocal: " + std::to_string(pq) + " against " + std::to_string(qp));
}

/// A source by one edge and a wall across the grid: no light through the opposite edge; in open space the
/// light is symmetric about the source (no diagonal shadow of the discretisation).
void edges() {
    TransferImage scene({64, 36});
    scene.emission.at(31, 1) = {1, 1, 1};
    for (int x = 0; x < 64; x++) {
        scene.transmittance.at(x, 10) = 0;
    }
    const Grid<Rgb> light = transferLight(scene, 1);
    float below = 0;
    for (int y = 11; y < 36; y++) {
        for (int x = 0; x < 64; x++) {
            below = std::max(below, light.at(x, y).peak());
        }
    }
    require(below <= 1e-6f * peakOf(light), "light came round through the opposite edge");

    // Left and right are treated alike. The cascades are not the same under every shift (a source moved by
    // one cell changes its light by a few percent), so the mirror is taken about x = 32, where the blocks
    // of every level of a 64-wide grid have an edge.
    TransferImage open({64, 36});
    open.emission.at(32, 1) = {1, 1, 1};
    const Grid<Rgb> around = transferLight(open, 1);
    const float top = peakOf(around);
    for (int y = 2; y < 30; y++) {
        for (int d = 1; d < 25; d++) {
            const float l = around.at(32 - d, y).r, r = around.at(32 + d, y).r;
            require(std::abs(l - r) <= 1e-4f * top, "the light is not symmetric about the source at (" +
                                                        std::to_string(d) + ", " + std::to_string(y) + ")");
        }
    }
}

/// The down pass as the GPU gathers it gives the numbers of the formulas as written.
void gatherScatter() {
    for (const GridSize size : {GridSize{16, 9}, GridSize{13, 7}, GridSize{2, 5}, GridSize{33, 4}}) {
        TransferImage scene(size);
        std::uint32_t k = 0;
        for (std::size_t i = 0; i < scene.emission.cells.size(); i++) {
            const float u = float(uniform(5, 1, k++, Draw::Colour));
            scene.emission.cells[i] = u > .9f ? Rgb{u, 1 - u, .5f} : Rgb{};
            scene.transmittance.cells[i] = .2f + .8f * float(uniform(5, 2, k++, Draw::Keep));
        }
        const Grid<Rgb> g = transferLight(scene, 1, Order::Gather);
        const Grid<Rgb> s = transferLight(scene, 1, Order::Scatter);
        const float top = std::max(peakOf(g), 1e-12f);
        for (std::size_t i = 0; i < g.cells.size(); i++) {
            require(std::abs(g.cells[i].r - s.cells[i].r) <= 1e-5f * top &&
                        std::abs(g.cells[i].g - s.cells[i].g) <= 1e-5f * top,
                    "gather and scatter differ on " + std::to_string(size.width) + " x " +
                        std::to_string(size.height));
        }
    }
}

/// The memory of the transfer is known before anything is allocated. Complete pairs of empty blocks
/// never occupy a level, even on an axis just over a power of two.
void memory() {
    const TransferMemory tall = transferMemory(288, 512);
    const double mib = double(tall.upBytes) / double(1u << 20);
    require(mib > 54 && mib < 55, "512 x 288 needs " + std::to_string(mib) + " MiB of up levels");
    require(transferBytes({512, 288}) >= tall.upBytes + tall.downBytes,
            "the larger orientation is not the one counted");
    const auto packed = transferBuffers({128, 101});
    require(packed.downA == 128u * 3 * 102 * 16 && packed.downB == 4u * 65 * 129 * 16,
            "packed incoming light must use one uvec4 per record");
    for (int main : {32, 33, 64, 101, 127, 128, 129, 151, 192, 257}) {
        const auto axis = transferMemory(main, 111);
        std::uint64_t total = 0;
        bool even = true;
        for (int m = 1; m < axis.mainLength; m *= 2) {
            const auto level = transferLevel(main, axis.crossLength, m);
            const auto stride = std::uint64_t((2 * m + 1) * axis.crossLength);
            require(level.upRecords == std::uint64_t(2 * ((main + 2 * m - 1) / (2 * m))) * stride &&
                        level.downRecords == std::uint64_t((main + m - 1) / m) * stride,
                    "the last active block lost its sibling or kept fully padded pairs");
            require(level.downRecords * 16 <= (even ? axis.downABytes : axis.downBBytes),
                    "a compact down level does not fit its alternating buffer");
            total += level.upRecords;
            even = !even;
        }
        require(total * 16 == axis.upBytes, "the up buffer does not match compact level offsets");
    }
    require(transferBytes({128, 101}) < transferBytes({128, 101}, 16, 28),
            "light budget still accounts for unpacked radiance");
    // A budget that cannot hold the transfer makes it coarser first, then turns it off with a reason.
    const PlaneRect view{0, 0, 32, 18};
    const TargetPlan roomy = planTargets({}, {1920, 1080}, view, 2);
    require(roomy.transferOn, "the transfer is off without a budget");
    const TargetPlan tight =
        planTargets({.memoryBytes = roomy.imageBytes + roomy.transferBytes / 3}, {1920, 1080}, view, 2);
    require(tight.transferOn && tight.light.map.size.cells() < roomy.light.map.size.cells() &&
                !tight.limitedBy.empty(),
            "a tight budget did not make the transfer coarser");
    const TargetPlan none = planTargets({.memoryBytes = roomy.imageBytes}, {1920, 1080}, view, 2);
    require(!none.transferOn && !none.transferOff.empty(), "a budget without room left the transfer on");
}

// ---- Quality
// -----------------------------------------------------------------------------------------------

/// Profiles give the work order's sizes; lowering quality keeps every effect's state.
void quality() {
    const PlaneRect view{-8.8888888889, -5, 8.8888888889, 5};
    const GridSize output{640, 360};
    const auto normal = planTargets({.profile = Profile::Low}, output, view, 2);
    for (const GridSize limit : {GridSize{128, 84}, GridSize{96, 63}, GridSize{256, 166}}) {
        const auto capped = planTargets({.profile = Profile::Low, .transferLimit = limit}, output, view, 2);
        const GridMap& light = capped.light.map;
        require(capped.transferOn && light.size.width <= limit.width && light.size.height <= limit.height &&
                    light.area.left <= view.left - 2 && light.area.right >= view.right + 2 &&
                    light.area.top <= view.top - 2 && light.area.bottom >= view.bottom + 2,
                "light cap missed the margin or exceeded the requested grid");
        require(capped.transferBytes < normal.transferBytes &&
                    capped.sharp.map.size == normal.sharp.map.size &&
                    capped.simulation.mediumDensity == normal.simulation.mediumDensity &&
                    capped.simulation.mediumVelocity == normal.simulation.mediumVelocity,
                "a light cap changed the simulation or did not reduce cascade memory");
    }
    require(!planTargets({.transferLimit = {16, 16}}, output, view, 2).transferOn, "invalid light cap");
    const auto fitted = [&](int cap, PlaneRect area) {
        return planTargets({.transferLimit = {cap, cap}}, output, area, 0).light.map;
    };
    const auto near = fitted(129, view);
    require(near.size.width == 128 && near.area.left <= view.left && near.area.right >= view.right,
            "a one-cell increase doubled the horizontal cascade or clipped the view");
    const auto tall = fitted(160, {0, 0, 158, 127});
    require(tall.size.height == 128 && tall.size.width <= 160 &&
                std::abs(tall.cellWidth() - tall.cellHeight()) < 1e-10,
            "the cross axis missed a cascade boundary or stretched the grid");
    require(fitted(160, view).size.width == 160, "a deliberate increase in detail was lost");
    require(fitted(129, {0, 0, 127, 29.1}).size == GridSize{129, 32},
            "cascade fitting disabled a valid narrow transfer");

    FrameContext frame = frameOf(0, 0);
    frame.output = {1920, 1080};
    WorldQuality q{.outputWidth = 768};
    const auto full = worldTargets(frame, q);
    q.step = 1;
    const auto first = worldTargets(frame, q);
    require(!full.simulation.adaptiveSmoke && first.simulation.adaptiveSmoke &&
                full.light.map.size == first.light.map.size,
            "thin smoke should change before light detail");
    q.step = 0;
    q.simulationWidth = 384;
    const auto reduced = worldTargets(frame, q);
    require(reduced.output == full.output && reduced.light.map.size == full.light.map.size &&
                reduced.simulation.mediumDensity.cells() < full.simulation.mediumDensity.cells() &&
                reduced.simulation.mediumVelocity.cells() < full.simulation.mediumVelocity.cells() &&
                reduced.imageBytes < full.imageBytes,
            "smoke resolution must reduce both fields independently of the film and light grid");
    q.outputWidth = 512;
    const auto smaller = worldTargets(frame, q);
    require(reduced.density.map.size == smaller.density.map.size &&
                reduced.velocity.map.size == smaller.velocity.map.size && reduced.output != smaller.output,
            "changing the film resized independent smoke fields");
    q.outputWidth = 384;
    q.lightLimit = 96;
    q.step = lastTransferStep;
    const auto coarse = worldTargets(frame, q);
    require(coarse.transferOn && coarse.light.map.size.width <= q.lightLimit,
            "the coarsest lit step must keep fog lighting on");
    // Sprites at the window's resolution, whatever the step, without touching the light or the smoke.
    q.outputWidth = 0;
    frame.output = {3840, 2160};
    for (const int step : {0, 2, lastTransferStep}) {
        q.step = step;
        const auto window = worldTargets(frame, q);
        require(window.composite.map.size == frame.output && window.sharp.map.size == frame.output &&
                    window.soft.map.size == frame.output,
                "a zero output width must keep every pixel of the window");
        q.outputWidth = 384;
        const auto limited = worldTargets(frame, q);
        q.outputWidth = 0;
        require(window.transferOn && window.light.map.size == limited.light.map.size &&
                    window.density.map.size == limited.density.map.size,
                "full-resolution sprites changed the light grid or the smoke");
    }
    const TargetPlan planned = planTargets({.profile = Profile::Medium}, {1920, 1080}, {0, 0, 32, 18}, 0);
    require(planned.sharp.map.size == GridSize{1920, 1080} && planned.soft.map.size == GridSize{960, 540},
            "Medium does not give 100 % sharp and 50 % soft");
    const TargetPlan last =
        planTargets({.profile = Profile::Medium}, {1920, 1080}, {0, 0, 32, 18}, 0, qualitySteps - 1);
    require(!last.transferOn, "the last quality step still runs the transfer");

    EffectLibrary library;
    require(library.stageFile(fixtures / "valid/sparks.json").accepted, "sparks.json was refused");
    require(library.stageFile(fixtures / "valid/explosion.json").accepted, "explosion.json was refused");
    EffectSystem effects(library);
    effects.beginFrame(frameOf(0, 0), {});
    const Handle a = effects.create("sparks", {}, 1),
                 b = effects.create("explosion", {.position = {1, 0}}, 2);
    effects.start(a);
    effects.start(b);
    for (int i = 1; i <= 10; i++) {
        effects.beginFrame(frameOf(std::uint64_t(i), 1. / 60), {});
    }
    const int particles = effects.telemetry().particles;
    effects.setQuality(planTargets({}, {1920, 1080}, {-8, -4.5, 8, 4.5}, 2, 5).simulation);
    effects.beginFrame(frameOf(11, 0), {});
    require(effects.alive(a) && effects.alive(b) && !effects.ended(a), "a quality change ended an effect");
    require(effects.telemetry().particles == particles, "a quality change removed particles");
}

// ---- Composition
// -------------------------------------------------------------------------------------------

/// With the transfer off a texture with alpha stays as it was; only the light carried through the medium
/// goes. The film's halves are exactly the film.
void composition() {
    for (int i = 0; i < 50; i++) {
        const float a = float(uniform(3, 0, std::uint32_t(i), Draw::Keep));
        const Rgba film{a * .3f, a * .5f, a * .7f, a};
        const FilmHalves h = splitFilm(film);
        const Rgba back = over(h.front, h.back);
        require(std::abs(back.a - film.a) < 1e-6f && std::abs(back.g - film.g) < 1e-6f,
                "the halves are not the film");
    }
    Medium fog;
    fog.configure({.wind = {0, 0}, .swirl = 0, .atmosphere = 1});
    const TargetPlan plan = planTargets({.profile = Profile::Low}, {64, 36}, {0, 0, 16, 9}, .5);
    require(plan.transferOn, "the plan has no transfer to switch off");
    FrameProducts products;
    SpriteInstance front;
    front.position = {4, 4.5};
    front.size = {2, 2};
    front.colour = {.5f, .25f, .125f, 1};
    front.layer = Layer::Front;
    const EffectDefinition card;
    front.texture = 0;
    front.effect = &card;
    products.sprites.push_back(front);
    LightSource lamp;
    lamp.position = {12, 4.5};
    lamp.radius = .2;
    lamp.intensity = 20;
    products.sources.push_back(lamp);
    ReferenceSettings full;
    full.sampler = opaqueTexels;
    ReferenceSettings ambient = full;
    ambient.fog = FogMode::Ambient;
    const ReferenceFrame withLight = renderReference(plan, products, {}, &fog, full);
    const ReferenceFrame without = renderReference(plan, products, {}, &fog, ambient);
    require(withLight.transferRan && !without.transferRan, "the transfer did not run, or ran when off");
    const Paint litSprite = withLight.output.at(16, 18), plainSprite = without.output.at(16, 18);
    require(std::abs(litSprite.colour.r - plainSprite.colour.r) < 1e-6f && plainSprite.colour.a > .99f,
            "switching the transfer off changed the sprite in front");
    const Paint litFog = withLight.output.at(44, 18), plainFog = without.output.at(44, 18);
    require(litFog.colour.r > plainFog.colour.r && std::abs(litFog.colour.a - plainFog.colour.a) < 1e-6f,
            "the light in the fog did not go with the transfer, or the fog itself changed");
    const Rgba ambientFilm = fogFilm(FogLook{}, fog.densityAt({11, 4.5}), 0, {});
    require(std::abs(plainFog.colour.r - ambientFilm.r) < 1e-4f, "the ambient film is not the formula's");
}

/// A directional source's housing: what the caller drew inside it is cleared, the ring is opaque, light
/// leaves through the aperture only.
void housing() {
    const GridMap map{{0, 0, 16, 9}, {128, 72}};
    LightSource lamp;
    lamp.position = {8, 4.5};
    lamp.radius = .05;
    lamp.intensity = 10;
    lamp.directional = true;
    lamp.directionRad = 0;
    lamp.apertureRad = .7;
    lamp.housingM = .3;
    const ObstacleShape body{.kind = ObstacleKind::Box, .centre = {8, 4.5}, .halfSize = {.2, .2}};
    Obstacles obstacles;
    obstacles.shapes = std::span<const ObstacleShape>(&body, 1);
    const TransferInputs inputs =
        rasteriseTransfer(map, std::span<const LightSource>(&lamp, 1), {}, obstacles, nullptr, {}, .5f);
    const WorldPoint core = map.toCells(lamp.position);
    require(inputs.coverage.at(int(core.x), int(core.y)) == 0, "the lamp's own body closes its housing");
    const Grid<Rgb> light = transferLight(inputs.image, map.cellWidth());
    const float ahead = light.at(int(core.x) + 30, int(core.y)).r;
    const float behind = light.at(int(core.x) - 30, int(core.y)).r;
    require(ahead > 0, "no light left through the aperture");
    require(behind <= 1e-3f * ahead, "light left the housing backwards: " + std::to_string(behind / ahead));
    // The grid's core is wider than a narrow opening; the beam still carries most of what an open lamp sends
    // there.
    LightSource open = lamp;
    open.directional = false;
    open.radius = housingOf(lamp, map.cellWidth()).coreM;
    const Grid<Rgb> all = transferLight(
        rasteriseTransfer(map, std::span<const LightSource>(&open, 1), {}, {}, nullptr, {}, .5f).image,
        map.cellWidth());
    const float share = ahead / all.at(int(core.x) + 30, int(core.y)).r;
    require(share > .65f && share < 1.2f, "the housing kept the beam's light: " + std::to_string(share));
}

/// Close to a lamp that shines one way the light is the lamp's own, not the cells' of its housing: it falls
/// evenly along the beam, there is none beside it, and further away the grid's is left as it was.
void beamMouth() {
    const GridMap map{{0, 0, 16, 9}, {128, 72}};
    LightSource lamp;
    lamp.position = {8, 4.5};
    lamp.radius = .05;
    lamp.intensity = 10;
    lamp.directional = true;
    lamp.apertureRad = .7;
    LightSource round = lamp;
    round.directional = false;
    const std::array sources{round, lamp};
    const auto mouths = beamMouths(sources, map, .2);
    require(mouths.size() == 1, "only a lamp that shines one way has a mouth");
    const Rgb trapped{100, 100, 100}, around{.25f, .25f, .25f};
    const BeamMouth& mouth = mouths.front();
    const auto grid = [&](WorldPoint p) {
        return p.x < 8 - housingOf(lamp, map.cellWidth()).outerM ? around : trapped;
    };
    const auto at = [&](double x, double y) {
        return lightAtMouths(mouths, {8 + x, 4.5 + y}, trapped, grid).r;
    };
    for (double x = .1; x < mouth.fromM; x += .05) {
        require(std::abs(at(x, 0) - (.25 + 10 / (2 * std::numbers::pi) * std::exp(-.2 * x) / x)) < 1e-3,
                "the beam is not the lamp's");
    }
    require(at(-.2, 0) == .25f && at(0, .2) == .25f, "the lamp shines beside its beam");
    require(at(mouth.toM, 0) == trapped.r, "the grid's light further away was changed");
}

// ---- Shared with the GPU
// -------------------------------------------------------------------------------------

/// The random streams are pinned: the GPU's aetherRandom.glsl computes the same bits, and a change here
/// would change every effect's look.
void streams() {
    require(mix32(0) == 0 && mix32(0xdeadbeefU) == 0xe628c683U, "mix32 changed");
    require(drawBits(0, 0, 0, Draw::Lifetime) == 0x48bda4edU &&
                drawBits(12345, 2, 7, Draw::Direction) == 0x256a781dU &&
                drawBits(0xffffffffU, 7, 100000, Draw::Keep) == 0xe6ac9e16U,
            "the streams of drawBits changed");
}

/// The camera-facing cut follows the drawn fronts at every display resolution.
void fogEdges() {
    const GridSize window{512, 288};
    const PlaneRect view{0, 0, 16, 9};
    const auto map = fogEdgeMap(view, window);
    require(coversView(map, view, window) && coversView(map, {.3, .3, 16.3, 9.3}, window) &&
                !coversView(map, {10, 0, 26, 9}, window) && !coversView(map, view, {1280, 720}),
            "reuse scroll margin, invalidate on jumps and zoom");
    require(canSampleFogMask(map, {.5, .5, 15, 8}) && !canSampleFogMask(map, {12, 0, 28, 9}),
            "keep projecting a previous mask only within its guard during zoom");
    const auto ahead = fogEdgeMap(view, window, {1, -.5});
    require(coversView(ahead, {4, -2, 20, 7}, window) && ahead.cellWidth() == map.cellWidth() &&
                ahead.area.left == map.area.left && ahead.area.bottom == map.area.bottom,
            "scrolling extends the leading edges without moving or rescaling the mask");
    require(!fogEdgeMap(view, {}).valid() && makeFogMask({}, map, FogEdges::Low).pixels.cells.empty(),
            "empty views and low mode need no cover");
    const auto large = fogEdgeMap(view, {7680, 4320}, {-40, 35});
    require(large.size.width <= 4096 && large.size.height <= 4096 && coversView(large, view, {7680, 4320}),
            "large displays keep their whole view in a bounded mask");
    const auto blank = makeFogMask({}, map, FogEdges::Adaptive);
    require(blank.detailed == 0 && blank.pages.at(0, 0)[3] == 0, "empty air uses no detailed pages");
    std::vector<std::shared_ptr<const prkos::SolidRegion>> terrain{
        std::make_shared<const prkos::SolidRegion>(prkos::solidRegion(
            {{-5, 2}, {20, 3.8}, {20, 12}, {-5, 12}}, {{{12, 4}, {14, 4}, {14, 6}, {12, 6}}}))};
    std::vector<prkos::Ring> cuts{{{4, 2}, {10, 2}, {10, 8}, {4, 8}}};
    std::vector<std::vector<prkos::Ring>> structures{
        {{{4, 2}, {10, 2}, {10, 8}, {4, 8}}, {{4.3, 2.3}, {4.3, 7.7}, {9.7, 7.7}, {9.7, 2.3}}},
        {{{8, 4}, {8.03125, 4}, {8.03125, 7}, {8, 7}}}};
    const std::array walks{prkos::Path{u"slope", {{-5, 2.01}, {20, 3.81}}},
                           prkos::Path{u"cave", {{12, 6}, {14, 6}}}};
    const WorldGeometry world{terrain, cuts, structures, nullptr, walks};
    const GridMap closeUp{{3.9, 4, 4.1, 4.2}, {16, 16}};
    const auto busy = makeFogMask(world, closeUp, FogEdges::Adaptive);
    require(busy.mode == FogEdges::Native && busy.pages.cells.empty() &&
                busy.pixels.cells == makeFogMask(world, closeUp, FogEdges::Native).pixels.cells,
            "a fully detailed view should use the cheaper dense format");
    const auto dense = makeFogMask(world, map, FogEdges::Native);
    const auto tiled = makeFogMask(world, map, FogEdges::Adaptive);
    const auto sdf = makeFogMask(world, map, FogEdges::Sdf);
    require(tiled.mode == FogEdges::Adaptive && tiled.detailed > 0 &&
                tiled.pixels.size.cells() + tiled.pages.size.cells() * 4 < dense.pixels.size.cells() / 2,
            "allocate high resolution only near contours");
    require(sdf.pixels.size.cells() * 16 == dense.pixels.size.cells(), "quarter resolution distance field");
    const auto at = [&](const FogMask& mask, double x, double y) {
        const auto p = map.toUv({x, y});
        return mask.pixels.at(int(p.x * mask.pixels.size.width), int(p.y * mask.pixels.size.height));
    };
    for (const auto* mask : {&dense, &sdf}) {
        require(at(*mask, 2, 5) == 255 && at(*mask, 13, 5) == 0 && at(*mask, 5, 5) == 0 &&
                    at(*mask, 4.15, 5) > 127,
                "filled rock, hole, building cut and wall");
        const double half = prkos::walkFrontM / 2;
        const double slope = 2 + 7 * 1.8 / 25;
        require(at(*mask, 2, slope + half) < 128 && at(*mask, 2, slope + 3 * half) > 127,
                "fog reaches the front lip of sloped rock");
        require(at(*mask, 13, 4 - half) > 127 && at(*mask, 13, 4 + half) < 128 &&
                    at(*mask, 13, 6 + half) < 128 && at(*mask, 13, 6 + 3 * half) > 127,
                "fog extends over the cave floor without moving the ceiling");
        require(at(*mask, 6, 2 + half) < 128 && at(*mask, 6, 2 + 3 * half) > 127 &&
                    at(*mask, 6, 7.7 + half) < 128 && at(*mask, 6, 7.7 + 3 * half) > 127,
                "fog fills the room to the drawn roof and floor edges");
    }
    // The thin wall sits exactly on a page boundary. Its silhouette must survive the fade.
    const auto nearWall = at(dense, 7.98, 5), middle = at(dense, 7.94, 5), far = at(dense, 7.9, 5);
    require(at(dense, 8.015625, 5) > 127 && nearWall < 128 && nearWall > middle && middle > far && far > 0 &&
                at(dense, 7.8, 5) == 0,
            "a one pixel wall remains visible with a soft transition to full fog");
    for (const auto* mask : {&dense, &sdf}) {
        const auto air = at(*mask, 4.35, 5), wall = at(*mask, 4.23, 5);
        require(air > 0 && air < 128 && wall > 127 && wall < 255,
                "fog crosses the room wall and fades into the obstacle");
    }
    require(at(dense, 6, 8.2) == 255 && at(dense, 6, 8.08) < 255 && at(dense, 6, 8.08) > 127 &&
                at(dense, 6, 8) < 128 && at(dense, 6, 8) > at(dense, 6, 7.96),
            "fog covers part of the floor front and leaves its interior clear");
    for (int i = 0; i < 96; ++i) {
        const double x = i / 32.;
        require(at(dense, x, 2 + (x + 5) * 1.8 / 25) == 0,
                "rounded walk points cannot leave dots in the fog at foot height");
    }
    bool partial = false;
    for (int y = 0; y < tiled.pages.size.height; ++y) {
        for (int x = 0; x < tiled.pages.size.width; ++x) {
            const auto page = tiled.pages.at(x, y);
            for (int j = -1; j <= 16; ++j) {
                for (int i = -1; i <= 16; ++i) {
                    const auto value =
                        page[2] ? tiled.pixels.at(18 * page[0] + 1 + i, 18 * page[1] + 1 + j) : page[3];
                    partial |= value > 0 && value < 255;
                    require(value == dense.pixels.clampedAt(16 * x + i, 16 * y + j),
                            "page or bilinear guard differs");
                }
            }
        }
    }
    require(partial, "diagonal edges have fractional coverage");
    WorldQuality q{};
    FrameContext frame{};
    frame.output = window;
    const auto plan = worldTargets(frame, q);
    for (const auto& choice : fogEdgeModes) {
        q.edges = choice.mode;
        const auto test = worldTargets(frame, q);
        require(test.light.map.size == plan.light.map.size &&
                    test.composite.map.size == plan.composite.map.size &&
                    test.density.map.size == plan.density.map.size,
                "edge quality must not resize the optical solve");
    }
}

void worldMasks() {
    const auto plan = planTargets({.profile = Profile::Low}, {320, 180}, {0, 0, 16, 9}, 1);
    auto rock = std::make_shared<const prkos::SolidRegion>(
        prkos::solidRegion({{0, 3}, {16, 3}, {16, 9}, {0, 9}}, {{{12, 4}, {14, 4}, {14, 6}, {12, 6}}}));
    std::vector<std::shared_ptr<const prkos::SolidRegion>> terrain{rock};
    std::vector<prkos::Ring> cuts{{{4, 2}, {10, 2}, {10, 8}, {4, 8}}};
    std::vector<std::vector<prkos::Ring>> structures{
        {{{4, 2}, {10, 2}, {10, 8}, {4, 8}}, {{4.3, 2.3}, {4.3, 7.7}, {9.7, 7.7}, {9.7, 2.3}}}};
    const std::array walks{prkos::Path{u"walk", {{0, 3}, {4, 3}}}};
    WorldMasks masks({terrain, cuts, structures, nullptr, walks});
    const MaskSettings sky{.towardsSun = {0, -1}, .sunlight = {1, 1, 1}};
    auto room = masks.prepare(plan, 1, {}, sky);
    for (const WorldPoint floor : {WorldPoint{2, 3}, WorldPoint{6, 7.7}}) {
        const WorldPoint lip{floor.x, floor.y + prkos::walkFrontM / 2};
        require(room.front.sample(lip) < .05 && room.front.sample({lip.x, lip.y + prkos::walkFrontM}) > .95 &&
                    room.collision.sample(lip) > .95 && room.light.sample(lip) > .95,
                "low resolution fog covers the walk strip while collision and shadows stay at the feet");
    }
    require(room.validFrame == 1 && room.light.sample({2, 5}) == 1 && room.light.sample({13, 5}) == 0,
            "terrain and holes");
    require(room.front.sample({11, 3.15}) > .95 && room.front.sample({13, 4.15}) < .05,
            "unwalkable rock and the cave ceiling retain their silhouettes");
    require(room.light.sample({5, 5}) == 0 && room.light.sample({4.15, 5}) > .95 &&
                room.front.sample({4.15, 5}) > .95 && room.collision.sample({4.15, 5}) > .95,
            "subtract envelope then restore the building walls");
    require(room.sun.sample({6, 6}) < .01 && room.sun.sample({2, 2}) > .99, "roof shadows in open air");
    // A pane in the roof: light passes, characters and the front of the building stay.
    const std::array panes{prkos::Ring{{6, 2}, {7, 2}, {7, 2.3}, {6, 2.3}}};
    WorldMasks glazed({terrain, cuts, structures, nullptr, walks, panes});
    const auto glass = glazed.prepare(plan, 1, {}, sky);
    require(glass.light.sample({6.5, 2.15}) < .05 && glass.light.sample({5, 2.15}) > .95 &&
                glass.collision.sample({6.5, 2.15}) > .95 &&
                std::ranges::equal(glass.front.values, room.front.values),
            "light passes a pane that is solid otherwise");
    require(glass.sun.sample({6.5, 6}) > .95 && glass.sun.sample({5, 6}) < .05, "the sun shines through it");
    ObstacleShape actor{
        .kind = ObstacleKind::Segment, .centre = {2, .5}, .to = {2, 1.3}, .radius = .2, .collides = false};
    auto active = masks.prepare(plan, 2, {&actor, 1}, sky);
    require(active.light.sample({2, 1}) > .99 && active.sun.sample({2, 2}) < .01 &&
                active.collision.sample({2, 1}) == 0 && active.front.sample({2, 1}) == 0,
            "actor casts without sealing the air");
    actor.centre.x = actor.to.x = 3;
    auto moved = masks.prepare(plan, 3, {&actor, 1}, sky);
    require(moved.sun.sample({2, 2}) > .99 && moved.sun.sample({3, 2}) < .01, "no stale actor shadow");
    auto open = masks.prepare(plan, 4, {}, {.opacity = 0});
    require(open.light.empty() && open.collision.sample({2, 5}) == 1, "disabling shadows preserves walls");
    const auto actorsOnly = masks.prepare(plan, 5, {&actor, 1}, {.level = false});
    require(actorsOnly.light.sample({2, 5}) == 0 && actorsOnly.light.sample({3, 1}) > .99 &&
                actorsOnly.front.sample({2, 5}) == 1 && actorsOnly.collision.sample({2, 5}) == 1,
            "turning off level shadows keeps walls in front of fog and out of particle paths");
    const std::array<prkos::WorldPoint, 2> openings{{{3, 1}, {2, 5}}};
    const auto carried = masks.prepare(plan, 6, {&actor, 1}, {.apertures = openings});
    require(carried.light.sample({3, 1}) == 0 && carried.light.sample({2, 5}) == 1,
            "a carried lamp may open its own silhouette but never a wall");
    const ObstacleShape wall{.centre = {2, 2.8}, .halfSize = {.5, .2}, .hidesMedium = true};
    const auto covered = masks.prepare(plan, 7, {&wall, 1});
    require(covered.front.sample({2, 2.8}) > .95 && covered.front.sample({2, 2.94}) < .95 &&
                covered.front.sample({2, 3.06}) > .05 && covered.front.sample({2, 3.15}) < .05,
            "a preview wall softens across its boundary and stays at the pointer");
    const auto restored = masks.prepare(plan, 8, {});
    const auto soft = restored.front.sample({2, 3 + prkos::walkFrontM - .06});
    const auto inside = restored.front.sample({2, 3 + prkos::walkFrontM + .06});
    require(restored.front.sample({2, 3}) < .05 && soft > .01 && soft < .5 && inside > .5 && inside < 1 &&
                restored.collision.sample({2, 3.25}) == 1,
            "removing a preview wall restores the soft walk strip and keeps the collision hard");
    const MaskSettings deferred{.deferFront = true};
    const auto lazy = masks.prepare(plan, 9, {}, deferred);
    require(lazy.front.empty() && lazy.collision.sample({2, 3.25}) == 1 &&
                masks.frontCover().sample({2, 3 + prkos::walkFrontM - .06}) == soft,
            "deferred front cover changed the physical mask or its fallback");
    const auto moving = masks.prepare(plan, 10, {&wall, 1}, deferred);
    require(moving.front.sample({2, 2.8}) > .95, "deferred cover missed a moving foreground wall");

    // Compare the overlapping rows and both newly exposed strips with a freshly sampled field.
    const prkos::Bounds area{-2, 18, -2, 11};
    const auto field = prkos::geometry::sampleDaylight(
        [](WorldPoint p) { return prkos::geometry::DaylightSample{.25 + .02 * p.x, .6 - .03 * p.y}; },
        {&area, 1});
    const WorldGeometry scene{.daylight = &field};
    WorldMasks scrolling(scene);
    auto travel = plan;
    travel.light.map = {{0, 0, 16, 9}, {64, 36}};
    for (const PlaneRect view : {PlaneRect{0, 0, 16, 9},
                                 {.5, -.25, 16.5, 8.75},
                                 {-.25, .75, 15.75, 9.75},
                                 {-.5, 0, 15.5, 9},
                                 {0, 0, 14, 8}}) {
        travel.light.map.area = view;
        const auto cached = scrolling.prepare(travel, 11, {}, sky);
        WorldMasks fresh(scene);
        const auto reference = fresh.prepare(travel, 11, {}, sky);
        require(std::ranges::equal(cached.sky.values, reference.sky.values) &&
                    std::ranges::equal(cached.sun.values, reference.sun.values),
                "camera movement left stale daylight on the plane");
    }
    require(selectShadows(ShadowMethod::Automatic, true, false) == ShadowMethod::Local &&
                selectShadows(ShadowMethod::Local, false, false) == ShadowMethod::Rhrc &&
                selectShadows(ShadowMethod::Rhrc, true, false) == ShadowMethod::Rhrc &&
                selectShadows(ShadowMethod::Local, true, true) == ShadowMethod::Rhrc,
            "solver selection");
}

/// The GPU's plan lists the passes the plan needs, frees nothing it borrowed and shares memory only
/// between resources whose uses do not overlap.
void gpuPlan() {
    const TargetPlan plan = planTargets({}, {1920, 1080}, {0, 0, 32, 18}, 2);
    const GpuPlan gpu = planGpu(plan, 0);
    const auto has = [&](const std::string& name) {
        return std::any_of(gpu.passes.begin(), gpu.passes.end(),
                           [&](const GpuPass& p) { return p.name == name; });
    };
    require(has("leaves x") && has("down y") && has("layers") && !has("particles"),
            "the passes are not the plan's");
    require(gpu.bytes <= gpu.bytesWithoutAliasing, "aliasing added memory");
    std::uint64_t transferStorage = 0;
    for (const GpuResource& r : gpu.resources) {
        if (r.format == GpuFormat::Buffer && r.name.starts_with("transfer ")) {
            transferStorage += r.bytes;
        }
        if (r.aliasOf >= 0) {
            const GpuResource& o = gpu.resources[std::size_t(r.aliasOf)];
            require(!r.history && !o.history && o.lastPass < r.firstPass,
                    r.name + " shares memory still in use");
        }
        require(!(r.borrowed && r.bytes > 0), "a borrowed resource is counted as Aether's");
    }
    require(transferStorage == plan.transferBytes, "R-HRC GPU buffers disagree with the budget");
    const GpuPlan overlay = planGpu(plan, 0, ShadowMethod::Rhrc, true);
    bool borrowedOutput = false;
    for (const auto& resource : overlay.resources) {
        require(!resource.name.ends_with("bloom"), "overlay allocated an unused bloom target");
        if (resource.name == "composite") {
            borrowedOutput = resource.borrowed && resource.bytes == 0 && resource.aliasOf < 0 &&
                             resource.size == plan.composite.map.size;
        }
    }
    require(borrowedOutput && overlay.bytes < gpu.bytes, "overlay must borrow the final colour target");
    const TargetPlan off = planTargets({}, {1920, 1080}, {0, 0, 32, 18}, 2, qualitySteps - 1);
    const GpuPlan withParticles = planGpu(off, 4096);
    require(!planGpu(off, 0).passes.empty() && withParticles.passes.size() >= 2 &&
                withParticles.passes[0].name == "births" && withParticles.passes[1].name == "particles",
            "the plan without the transfer lost its other passes");

    const ParseResult explosion = parseEffect(readFile(fixtures / "valid/explosion.json"), "explosion.json");
    require(explosion.ok(), "explosion.json was refused");
    require(gpuEligible(*explosion.definition, 2) && !gpuEligible(*explosion.definition, 1),
            "embers may go to the GPU and debris, whose deaths spawn embers, may not");

    RetireQueue<int> retired;
    retired.retire(1, 5);
    retired.retire(2, 6);
    retired.retire(3, 7);
    std::vector<int> released;
    const auto keep = [&](int r) { released.push_back(r); };
    require(retired.collect(5, keep) == 1 && retired.collect(6, keep) == 1 && retired.size() == 1,
            "a resource was released before its frame was done");
    retired.collect(~std::uint64_t{0}, keep);
    require(released == std::vector<int>{1, 2, 3}, "resources were released out of order");
}
} // namespace

// Far layers pass more slowly than near ones, never leave the view upwards, and join where they repeat.
void backdrops() {
    const std::string text = R"({"schema": "prkos.aether.backdrop/1", "viewHeight": 10, "verticalLimit": 0.1,
        "sky": {"zenith": {"day": "#ffffff", "twilight": "#800000", "night": "#000000"}},
        "layers": [
          {"id": "far", "picture": {"kind": "mountains", "seed": 1, "size": [256, 64]}, "parallax": [0.1, 0.05]},
          {"id": "sun", "picture": "sun", "height": 0.05},
          {"id": "near", "picture": {"kind": "mountains", "seed": 2, "size": [256, 64]}, "parallax": [0.2, 0.1],
           "opacity": {"day": 1, "twilight": 0.5, "night": 0}}]})";
    const BackdropFile file = parseBackdrop(text);
    require(file.backdrop.has_value(), listOf(file.problems));
    const BackdropDefinition& backdrop = *file.backdrop;
    const auto moved = [&](std::size_t layer, WorldPoint by) {
        const auto from = placeBackdrop(backdrop, {}).layers[layer];
        const auto to = placeBackdrop(backdrop, {.centre = by}).layers[layer];
        return WorldPoint{(to.map[2] - from.map[2]) / from.map[0], (to.map[3] - from.map[3]) / from.map[1]};
    };
    require(std::abs(moved(0, {5, 0}).x - .05) < 1e-5 && std::abs(moved(2, {5, 0}).x - .1) < 1e-5,
            "a layer does not pass by its share of the camera's movement");
    require(moved(0, {0, 1}).y > 0 && moved(2, {0, 1}).y > moved(0, {0, 1}).y, "layers do not part upwards");
    require(moved(2, {0, 1e5}).y <= .1 + 1e-6, "a deep level loses its horizon");

    // One picture's width further the view is the same again: 4 view heights at a share of 0.1 are 400 m.
    const auto pictures = paintBackdrop(backdrop);
    const auto shown = [&](double x, double day) {
        const BackdropPass pass = placeBackdrop(backdrop, {.centre = {x, 0}, .day = day}, 36);
        return renderBackdrop(backdrop, pass, pictures, {64, 36});
    };
    const Grid<Rgb> here = shown(3, 1), there = shown(403, 1);
    for (std::size_t i = 0; i < here.cells.size(); ++i) {
        require(std::abs(here.cells[i].r - there.cells[i].r) < 1e-3F,
                "the layers do not repeat without a seam");
    }
    const auto hour = [&](double day, double twilight) {
        return placeBackdrop(backdrop, {.day = day, .twilight = twilight});
    };
    require(hour(1, 0).sky[0][0] == 1 && hour(0, 0).sky[0][0] == 0 && hour(0, 0).layers[2].shade[3] == 0 &&
                std::abs(hour(.5, 1).sky[0][0] - 128.F / 255) < 1e-5F,
            "the hour does not choose the colours");
    require(hour(1, 0).layers[1].shade[3] == 0, "a sun under the horizon is shown");

    const auto wrong = [](const std::string& json) { return parseBackdrop(json).problems; };
    require(hasProblemAt(wrong(R"({"schema": "prkos.aether.backdrop/1", "sped": 1})"), "/sped") &&
                hasProblemAt(wrong(R"({"schema": "prkos.aether.backdrop/2"})"), "/schema") &&
                hasProblemAt(
                    wrong(R"({"schema": "prkos.aether.backdrop/1", "sky": {"air": {"day": "#ffffff"}}})"),
                    "/sky/air/night") &&
                hasProblemAt(wrong(R"({"schema": "prkos.aether.backdrop/1",
                                       "layers": [{"id": "a", "picture": {"kind": "moon"}}]})"),
                             "/layers/0/picture") &&
                !wrong("{").empty(),
            "a mistake in a backdrop has no address");
}

int main(int argc, char** argv) {
    const std::map<std::string, void (*)()> rules{{"loader", loader},
                                                  {"lifetime", lifetime},
                                                  {"time", timing},
                                                  {"collisions",
                                                   [] {
                                                       collisions();
                                                       blastBoundaries();
                                                   }},
                                                  {"subemitters", subemitters},
                                                  {"atlas", atlas},
                                                  {"mapping", mapping},
                                                  {"medium", medium},
                                                  {"transmittance", transmittance},
                                                  {"barrier", barrier},
                                                  {"reciprocity", reciprocity},
                                                  {"edges", edges},
                                                  {"gatherScatter", gatherScatter},
                                                  {"memory", memory},
                                                  {"quality", quality},
                                                  {"composition", composition},
                                                  {"housing", housing},
                                                  {"beamMouth", beamMouth},
                                                  {"random", streams},
                                                  {"worldMasks", worldMasks},
                                                  {"fogEdges", fogEdges},
                                                  {"beams", beams},
                                                  {"backdrop", backdrops},
                                                  {"gpuPlan", gpuPlan}};
    try {
        const auto rule = rules.find(argc > 1 ? argv[1] : "");
        require(rule != rules.end() && argc > 2, "usage: aether_tests <rule> <fixtures folder>");
        fixtures = argv[2];
        rule->second();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
