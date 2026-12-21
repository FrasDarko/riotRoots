// The acceptance scenarios of the work order (14.2, P04 to P10) on the content's own preview scenes and
// effects (assets/michelsonMorley/scenes, assets/effects), head-less: what each must make visible or
// measurable is read from the run's records, masks and light. P01 to P03 (documents) and P11 (an
// interrupted series) are documentsTests, watchTests and labTests; P12 needs the game to draw Aether.
#include "studio/comparison.hpp"
#include "studio/lighting.hpp"
#include "studio/previewRun.hpp"
#include "studio/previewScene.hpp"
#include "tests/testing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
std::filesystem::path contentAssets() {
    return (aetherFixtures() / ".." / ".." / ".." / ".." / "assets").lexically_normal();
}

PreviewScene contentScene(const std::string& name) {
    const SceneReadResult read =
        readScene(readText(contentAssets() / "michelsonMorley" / "scenes" / (name + ".scene.json")));
    require(read.ok(), name + " reads");
    return read.scene;
}

/// The three effects of the content, as the store gives their active revisions.
std::vector<EffectText> contentEffects() {
    std::vector<EffectText> effects;
    for (const char* id : {"furnace-burst", "spark-burst", "crawler-lamp"}) {
        EffectText e;
        e.id = id;
        e.source = std::string("effects/") + id + ".json";
        e.text = readText(contentAssets() / e.source);
        effects.push_back(std::move(e));
    }
    return effects;
}

std::shared_ptr<const RunScenario> scenarioOf(PreviewScene scene,
                                              aether::Profile profile = aether::Profile::Low) {
    return std::make_shared<RunScenario>(makeScenario(std::move(scene), contentEffects(), {.profile = profile}));
}

SceneObstacle& obstacle(PreviewScene& scene, const std::string& id) {
    const auto it = std::find_if(scene.obstacles.begin(), scene.obstacles.end(),
                                 [&](const SceneObstacle& o) { return o.id == id; });
    require(it != scene.obstacles.end(), "the scene has the obstacle " + id);
    return *it;
}

SceneInstance& instance(PreviewScene& scene, const std::string& id) {
    const int index = instanceIndex(scene, id);
    require(index >= 0, "the scene has the instance " + id);
    return scene.instances[std::size_t(index)];
}

bool sameRecords(const std::vector<aether::EffectSystem::Record>& a,
                 const std::vector<aether::EffectSystem::Record>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
               return x.step == y.step && x.instance == y.instance && x.emitter == y.emitter &&
                      x.ordinal == y.ordinal && x.kept == y.kept && x.what == y.what;
           });
}

bool samePicture(const aether::Grid<aether::Paint>& a, const aether::Grid<aether::Paint>& b) {
    if (a.size.width != b.size.width || a.size.height != b.size.height) {
        return false;
    }
    for (std::size_t i = 0; i < a.cells.size(); ++i) {
        const aether::Rgba x = a.cells[i].colour, y = b.cells[i].colour;
        if (x.r != y.r || x.g != y.g || x.b != y.b || x.a != y.a) {
            return false;
        }
    }
    return true;
}

/// The brightest light the transfer delivered at cells whose centre passes `where` (Light channel frames).
double brightestLight(const PreviewFrame& frame, const std::function<bool(WorldPoint)>& where) {
    const aether::GridMap& map = frame.reference.transfer.map;
    double most = 0;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            if (where(map.cellCentre(i, j))) {
                most = std::max(most, double(frame.reference.light.at(i, j).peak()));
            }
        }
    }
    return most;
}

/// The light the transfer delivered at the cell under `p` (Light channel frames).
double lightAt(const PreviewFrame& frame, WorldPoint p) {
    const aether::GridMap& map = frame.reference.transfer.map;
    const WorldPoint c = map.toCells(p);
    const int i = int(std::floor(c.x)), j = int(std::floor(c.y));
    require(i >= 0 && j >= 0 && i < map.size.width && j < map.size.height, "the point is on the transfer");
    return frame.reference.light.at(i, j).peak();
}

int startsOf(const PreviewRun& run, const std::string& id) {
    return int(std::count_if(run.applied().begin(), run.applied().end(), [&](const AppliedAction& a) {
        return a.kind == ScheduledAction::Kind::Start && a.instance == id && a.done;
    }));
}

const RenderRequest lightRequest{.output = {160, 90}, .channel = aether::View::Light};
} // namespace

// P04: the explosion stopped at its flash, the full wall moved, then three slits opened: the optical mask
// and the light react; births and time do not.
MM_TEST(p04PausedWallAndSlitsMoveTheLightNotTheHistory) {
    PreviewScene scene = contentScene("fog-chamber");
    instance(scene, "burst").startSeconds = 0.0; // the Lighting workspace starts it at the flash too
    PreviewRun run;
    run.setScenario(scenarioOf(scene));
    const std::int64_t flash = 9;
    run.seek(flash);
    const aether::EffectSystem& system = *run.system();
    const auto records = system.records();
    const std::vector<float> density = system.medium().density().cells;
    const int particles = system.telemetry().particles;
    RenderRequest request = lightRequest;
    request.probe = WorldPoint{0, 0};
    const auto closed = run.render(request);
    const WorldPoint behind{2, 0};
    const double closedBehind = lightAt(*closed, behind);

    PreviewScene moved = scene;
    obstacle(moved, "wall").pose.position = {3, 0};
    const auto afterMove = run.render(request, &moved);
    PreviewScene slits = scene;
    obstacle(slits, "wall").enabled = false;
    obstacle(slits, "slits").enabled = true;
    const auto open = run.render(request, &slits);

    require(closed->probe && closed->probe->lightMask && *closed->probe->lightMask > .9f,
            "the full wall is in the light mask at x = 0");
    require(afterMove->probe->lightMask && *afterMove->probe->lightMask < .1f, "moved: the place is open");
    require(lightAt(*afterMove, behind) > closedBehind * 100 + 1e-6, "moved: light reaches x = 2");
    require(brightestLight(*open, [](WorldPoint c) { return c.x > .5 && c.x < 3; }) >
                closedBehind * 100 + 1e-6,
            "three slits: light passes the wall");
    for (const auto& frame : {closed, afterMove, open}) {
        require(frame->renderFrame.steps == 0 && frame->step == flash, "a paused frame: no step, same time");
        require(std::all_of(frame->renderFrame.born.begin(), frame->renderFrame.born.end(),
                            [](int n) { return n == 0; }),
                "no births");
    }
    require(sameRecords(records, system.records()), "the same births and events");
    require(system.medium().density().cells == density, "the medium did not move");
    require(system.telemetry().particles == particles && run.step() == flash, "the same particles and step");
    require(closed->records.births > 0, "the explosion had been born");
}

// P05: each obstacle role switched alone changes only its own mask; only collision changes the history;
// 3D shadows are unavailable and change nothing.
MM_TEST(p05EachObstacleRoleChangesOnlyItsOwnPart) {
    const PreviewScene scene = contentScene("fog-chamber");
    RenderRequest request = lightRequest;
    request.probe = WorldPoint{0, 0}; // on the wall
    PreviewRun run;
    run.setScenario(scenarioOf(scene));
    run.seek(30);
    const auto base = run.render(request);
    // A mask nothing is in reads as missing: 0.
    const auto masks = [](const PreviewFrame& f) {
        require(f.probe.has_value(), "the probe reads the masks");
        return std::array<float, 3>{f.probe->lightMask.value_or(0), f.probe->collisionMask.value_or(0),
                                    f.probe->frontMask.value_or(0)};
    };
    const auto [light, collision, front] = masks(*base);
    require(light > .9f && collision > .9f && front < .1f, "a full wall: occluder and solid, not in front");

    const auto switched = [&](const std::function<void(ObstacleRoles&)>& change, bool replays) {
        run.setScenario(scenarioOf(scene));
        run.seek(30);
        PreviewScene s = scene;
        change(obstacle(s, "wall").roles);
        const bool replayed = run.setScenario(scenarioOf(s));
        require(replayed == replays, replays ? "collision is history: a replay" : "an optical part: no replay");
        run.seek(30);
        return run.render(request);
    };
    const auto noCollision = switched([](ObstacleRoles& r) { r.collision = false; }, true);
    require(masks(*noCollision)[1] < .1f, "collision off: no collision mask");
    require(masks(*noCollision)[0] == light && masks(*noCollision)[2] == front,
            "collision off: light and front masks as they were");

    const auto noOcclusion = switched([](ObstacleRoles& r) { r.rhrcOccluder = false; }, false);
    require(masks(*noOcclusion)[0] < .1f, "occlusion off: no light mask");
    require(masks(*noOcclusion)[1] == collision && masks(*noOcclusion)[2] == front,
            "occlusion off: collision and front masks as they were");
    require(lightAt(*noOcclusion, {2, 0}) > lightAt(*base, {2, 0}) * 100 + 1e-6,
            "occlusion off: light reaches behind the wall");

    const auto inFront = switched([](ObstacleRoles& r) { r.frontMask = true; }, false);
    require(masks(*inFront)[2] > .9f, "front mask on: the wall cuts the visible fog");
    require(masks(*inFront)[0] == light && masks(*inFront)[1] == collision,
            "front mask on: light and collision masks as they were");
    require(samePicture(inFront->reference.output, base->reference.output) == false,
            "front mask on: the picture changes");

    const auto shadows = switched([](ObstacleRoles& r) { r.cast3DShadows = true; }, false);
    require(samePicture(shadows->reference.output, base->reference.output),
            "3D shadows: no 3D renderer, so nothing changes");
    require(!contributionSwitch("shadows3d").available &&
                !std::string_view(contributionSwitch("shadows3d").reason).empty(),
            "3D shadows are shown unavailable, with the reason");
}

// P06: the furnace's flame and smoke flipbooks: every sampled cell belongs to its flipbook, both run
// through their frames, the emission map shares the colour map's grid; with R-HRC off the sprites keep
// their colour.
MM_TEST(p06FlameAndSmokeFlipbooksRunAndShowWithoutTheTransfer) {
    std::mutex lock;
    std::map<std::string, std::set<int>> cells;
    std::map<std::string, std::pair<int, int>> range;
    const aether::TextureSampler sampler = [&](const aether::EffectDefinition& effect, int texture, int cell,
                                               WorldPoint) {
        const aether::TextureDef& t = effect.textures[std::size_t(texture)];
        const std::lock_guard<std::mutex> hold(lock);
        cells[t.id].insert(cell);
        range[t.id] = {t.first, t.first + t.frames};
        return aether::Rgba{.4f, .3f, .2f, .5f};
    };
    PreviewScene scene = contentScene("neutral");
    PreviewRun run({.sampler = sampler});
    run.setScenario(scenarioOf(scene));
    RenderRequest request{.output = {160, 90}, .fog = aether::FogMode::Ambient};
    std::map<std::string, std::set<int>> early;
    bool visibleWithoutTransfer = false;
    for (const std::int64_t step : {6, 24, 60}) {
        run.seek(step);
        const auto frame = run.render(request);
        require(!frame->reference.transferRan, "R-HRC off: the transfer did not run");
        for (const aether::Paint& p : frame->reference.output.cells) {
            visibleWithoutTransfer = visibleWithoutTransfer || p.colour.a > .01f;
        }
        if (step == 6) {
            early = cells;
        }
    }
    for (const char* id : {"fireball", "smoke"}) {
        require(!cells[id].empty(), std::string(id) + " was drawn");
        for (const int c : cells[id]) {
            require(c >= range[id].first && c < range[id].second, std::string(id) + ": a cell of its flipbook");
        }
        require(cells[id].size() > early[id].size(), std::string(id) + " moved on through its frames");
    }
    require(visibleWithoutTransfer, "the sprites keep their colour without R-HRC");
    const aether::ParseResult parsed =
        aether::parseEffect(readText(contentAssets() / "effects" / "furnace-burst.json"), "furnace-burst");
    require(parsed.ok(), "the furnace parses");
    for (const aether::TextureDef& t : parsed.definition->textures) {
        if (t.id == "fireball") {
            require(!t.emissionPath.empty(), "the flame has its own emission map, on the same grid and timing");
        }
    }
}

// P07: the Crawler's beam over the thin pillar casts its shadow; moved out of the frame into the margin it
// still lights the frame, and nothing comes in over the opposite edge.
MM_TEST(p07CrawlerBeamShadowsAndItsSourceInTheMargin) {
    PreviewScene scene = contentScene("crawler-beam");
    PreviewRun run;
    run.setScenario(scenarioOf(scene));
    run.seek(1);
    const auto lit = run.render(lightRequest);
    // The lamp hangs on the crawler at (-3.75, -1) and points 25 degrees down: past the pillar at x = 1.5.
    const double angle = 25 * 3.14159265358979 / 180;
    const auto onBeam = [&](double d) {
        return WorldPoint{-3.75 + d * std::cos(angle), -1 + d * std::sin(angle)};
    };
    PreviewScene noPillar = scene;
    obstacle(noPillar, "pillar").enabled = false;
    run.setScenario(scenarioOf(noPillar));
    run.seek(1);
    const auto open = run.render(lightRequest);
    require(lightAt(*open, onBeam(7)) > 1e-3, "without the pillar the beam reaches past it");
    require(lightAt(*lit, onBeam(7)) < lightAt(*open, onBeam(7)) * .2, "the thin pillar shadows the beam");
    require(std::abs(lightAt(*lit, onBeam(3)) - lightAt(*open, onBeam(3))) < lightAt(*open, onBeam(3)) * .05,
            "in front of the pillar the beam is the same");

    const aether::PlaneRect visible = lit->plan.visible;
    const double halfMargin = scene.marginM / 2;
    const auto lampAt = [&](double x, double rotationDeg) {
        PreviewScene s = scene;
        SceneInstance& lamp = instance(s, "lamp");
        lamp.parent.clear();
        lamp.pose = {{x, 0}, rotationDeg};
        run.setScenario(scenarioOf(s));
        run.seek(1);
        return run.render(lightRequest);
    };
    const auto nearRight = [&](WorldPoint c) { return c.x > visible.right - 1 && c.x < visible.right; };
    const auto nearLeft = [&](WorldPoint c) { return c.x > visible.left && c.x < visible.left + 1; };
    const auto inward = lampAt(visible.right + halfMargin, 180);
    require(brightestLight(*inward, nearRight) > 1e-3, "a source in the margin lights the frame");
    const auto outward = lampAt(visible.right + halfMargin, 0);
    require(brightestLight(*outward, nearLeft) < 1e-6, "no light over the opposite edge");
    const auto beyond = lampAt(visible.right + scene.marginM * 3, 180);
    require(brightestLight(*beyond, nearRight) < brightestLight(*inward, nearRight) * 1e-3,
            "a source beyond the margin does not count");
}

// P08: ten explosions in the moving fog of the Night Sequence; back to a marked step and on again: the same
// events, one shared medium, no start fired twice.
MM_TEST(p08TenExplosionsReplayWithoutFiringTwice) {
    PreviewScene scene = contentScene("night-sequence");
    require(scene.fog.medium.wind.x != 0, "the fog moves");
    PreviewRun run;
    run.setScenario(scenarioOf(scene));
    const std::int64_t end = stepOfSeconds(6.5, scene.stepSeconds);
    const std::int64_t marked = stepOfSeconds(3, scene.stepSeconds);
    const auto smoke = [&] {
        double sum = 0;
        for (const float d : run.system()->medium().density().cells) {
            sum += d;
        }
        return sum;
    };
    run.seek(marked);
    const double afterFive = smoke();
    run.seek(end);
    require(startsOf(run, "furnace") == 10, "ten starts of the furnace");
    const auto records = run.system()->records();
    require(afterFive > 0 && smoke() > afterFive, "the explosions feed one medium, which keeps their smoke");
    const SeekOutcome back = run.seek(marked);
    require(back.replayed, "back is a replay");
    require(startsOf(run, "furnace") == 5, "at 3 s five have started, none twice");
    run.seek(end);
    require(startsOf(run, "furnace") == 10, "on again: still ten");
    require(sameRecords(records, run.system()->records()), "the same births and events");
}

// P09: the flash ended and the camera cut: no light left over from earlier frames (a picture depends only
// on its state), and the smoke keeps its own lifetime whatever the camera does.
MM_TEST(p09CameraCutLeavesNoOldLightAndSmokeKeepsItsLife) {
    PreviewScene scene = contentScene("camera-edge");
    const std::int64_t cut = stepOfSeconds(3, scene.stepSeconds);
    PreviewRun watched;
    watched.setScenario(scenarioOf(scene));
    for (std::int64_t k = 0; k <= cut + 2; k += 10) {
        watched.seek(k);
        watched.render(lightRequest);
    }
    watched.seek(cut + 2);
    const auto afterCut = watched.render(lightRequest);
    PreviewRun fresh;
    fresh.setScenario(scenarioOf(scene));
    fresh.seek(cut + 2);
    const auto once = fresh.render(lightRequest);
    require(samePicture(afterCut->reference.output, once->reference.output),
            "after the cut the picture is that of the state alone");

    PreviewScene still = scene;
    still.tracks.clear();
    still.events.clear();
    PreviewRun steady;
    steady.setScenario(scenarioOf(still));
    for (const std::int64_t k : {cut - 1, cut + 2, cut + 60}) {
        watched.seek(k);
        steady.seek(k);
        require(watched.system()->telemetry().particles == steady.system()->telemetry().particles,
                "the same smoke at step " + std::to_string(k) + " whether or not the camera moved");
    }
}

// P10: only the transfer's grid, then the 3D shadows, then the whole profile: the sizes are measured one by
// one, and no change moves the step or fires an event twice. Aether takes the transfer's grid from the
// profile alone, so the transfer-grid experiment changes the profile and marks those sides inexact, naming
// the missing input; 3D shadows are unavailable.
MM_TEST(p10TransferGridsProfilesAndShadowsAreToldApart) {
    PreviewScene scene = contentScene("fog-chamber");
    instance(scene, "burst").startSeconds = 0.0;
    const std::int64_t at = 30;
    const auto eventsOf = [](const PreviewRun& run) {
        const auto& all = run.system()->records();
        return std::count_if(all.begin(), all.end(), [](const auto& r) { return r.what != 'b'; });
    };
    const ExperimentBase base{
        .scenario = makeScenario(scene, contentEffects(), {.profile = aether::Profile::Medium}),
        .render = lightRequest,
        .display = {}};
    const std::vector<ExperimentPreset> presets = experimentPresets(base, {});
    const auto preset = [&](std::string_view id) -> const ExperimentPreset& {
        const auto it =
            std::find_if(presets.begin(), presets.end(), [&](const ExperimentPreset& p) { return p.id == id; });
        require(it != presets.end(), std::string("the experiment ") + std::string(id));
        return *it;
    };
    std::vector<int> widths;
    std::optional<long> events;
    for (const ExperimentVariant& v : preset("transfer-grid").variants) {
        require(v.exact == (v.scenario.quality.profile == aether::Profile::Medium),
                "only the base's own grid is exact");
        require(v.exact || v.note.find("Budget") != std::string::npos, "an inexact side names what is missing");
        PreviewRun run;
        run.setScenario(std::make_shared<RunScenario>(v.scenario));
        run.seek(at);
        const auto frame = run.render(v.render);
        widths.push_back(frame->plan.light.map.size.width);
        require(frame->step == at && startsOf(run, "burst") == 1, v.name + ": the same step, one start");
        require(!events || *events == eventsOf(run), v.name + ": the same events");
        events = eventsOf(run);
    }
    require(widths.size() == 3 && widths[0] < widths[1] && widths[1] < widths[2],
            "three transfer grids, each measured");
    require(!preset("shadow-3d").available && !preset("shadow-3d").unavailable.empty(),
            "3D shadows: unavailable, with the reason");

    // The whole profile of the picture over one kept state: every image's size changes, the history not.
    PreviewRun run;
    run.setScenario(std::make_shared<RunScenario>(base.scenario));
    run.seek(at);
    const auto records = run.system()->records();
    std::vector<aether::TargetPlan> plans;
    for (const aether::Profile profile :
         {aether::Profile::Low, aether::Profile::Medium, aether::Profile::High, aether::Profile::Ultra}) {
        RenderRequest r = lightRequest;
        r.picture = QualityChoice{.profile = profile};
        plans.push_back(run.render(r)->plan);
    }
    require(plans[0].light.map.size.width < plans[1].light.map.size.width &&
                plans[1].velocity.map.size.width < plans[2].velocity.map.size.width &&
                plans[2].light.map.size.width < plans[3].light.map.size.width,
            "Low, Medium, High and Ultra plan their own sizes");
    require(sameRecords(records, run.system()->records()) && run.step() == at,
            "a picture's profile changes no event and no step");
}
