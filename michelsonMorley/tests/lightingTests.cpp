// The Lighting workspace's rules and the A/B session (work order MM_06, MM_11, 04.2, 13.2): channels kept
// apart from contribution switches, the picture before display, the probe over a kept frame, the full-wall
// check, the first experiment's scenes, and what a comparison run's result is worth.
#include "studio/compareSession.hpp"
#include "studio/display.hpp"
#include "studio/lighting.hpp"
#include "studio/previewWorker.hpp"
#include "studio/sceneEdit.hpp"
#include "tests/testing.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
EffectText fixture(const std::string& name, const std::string& id) {
    return {.id = id,
            .text = readText(aetherFixtures() / "valid" / (name + ".json")),
            .revision = 0,
            .source = "fixtures/valid/" + name + ".json"};
}

std::shared_ptr<const RunScenario> lowScenario(PreviewScene scene, std::vector<EffectText> effects = {}) {
    return std::make_shared<const RunScenario>(
        makeScenario(std::move(scene), std::move(effects), {.profile = aether::Profile::Low}));
}

PreviewScene burstScene() {
    PreviewScene s = newScene("ab", "A/B");
    s.seed = 4821;
    s.marginM = .5;
    s.fog.medium.atmosphere = .1;
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    s.instances.push_back(boom);
    return s;
}

const RenderRequest small{.output = {64, 36}, .fog = aether::FogMode::Ambient, .probe = std::nullopt};
} // namespace

MM_TEST(displayEncodingKeepsSrgbRounding) {
    for (int i = 0; i <= 65536; ++i) {
        const float c = float(i) / 65536;
        const float s = c <= .0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - .055f;
        require(encodeSrgb(c) == std::lround(s * 255), "display conversion changed sRGB rounding");
    }
}

MM_TEST(lightingChannelsStayApartFromSwitches) {
    const auto channels = lightingChannels();
    require(channels.size() == 13, "thirteen channels: Final, HDR, Clean and Aether's ten diagnostic views");
    std::set<std::string> names;
    for (const ChannelInfo& c : channels) {
        names.insert(c.name);
        require(*c.scale != 0 && *c.shows != 0 && *c.grid != 0, std::string("described: ") + c.name);
        require(channelNamed(c.name) == c.channel, std::string("found by its name: ") + c.name);
    }
    require(names.size() == channels.size(), "names are unique");
    require(channelNamed("LIGHT") == LightingChannel::Light, "names ignore case");
    require(channelNamed("Film") == LightingChannel::Film, "Aether's view names work");
    require(!channelNamed("glow"), "unknown names are refused");
    require(channelInfo(LightingChannel::LinearHdr).view == aether::View::Final &&
                channelInfo(LightingChannel::Clean).view == aether::View::Final,
            "HDR before display and Clean ask the run for nothing more than Final");
    require(shownChannel(aether::View::Final, true, false) == LightingChannel::LinearHdr &&
                shownChannel(aether::View::Final, false, true) == LightingChannel::Clean &&
                shownChannel(aether::View::Light, false, false) == LightingChannel::Light,
            "the shown channel follows the view settings");

    // R-HRC on/off is the fog mode Transfer vs Ambient; the fog switch is None.
    require(fogModeFor(true, true) == aether::FogMode::Transfer &&
                fogModeFor(true, false) == aether::FogMode::Ambient &&
                fogModeFor(false, true) == aether::FogMode::None,
            "fog and R-HRC switches make the three fog modes");
    int unavailable = 0;
    for (const ContributionSwitch& s : contributionSwitches()) {
        if (s.available) {
            require(*s.scope != 0 && *s.owner != 0, std::string("scope and owner: ") + s.id);
        } else {
            ++unavailable;
            require(std::string_view(s.reason).size() > 20, std::string("a reason: ") + s.id);
        }
    }
    require(unavailable == 5, "3D shadows, 3D surfaces, temporal filter, upscaling, overdraw");
    require(contributionSwitch("obstacles").replays && !contributionSwitch("bloom").replays &&
                !contributionSwitch("rhrc").replays,
            "only the Obstacles master switch changes the history");
}

MM_TEST(linearHdrComesBeforeExposureAndToneMapping) {
    PreviewRun run;
    run.setScenario(lowScenario(burstScene(), {fixture("explosion", "explosion")}));
    run.seek(6);
    const auto frame = run.render(small);
    const DisplayImage dark = displayLinearHdr(*frame, {.exposureEv = -4}, {});
    const DisplayImage bright = displayLinearHdr(*frame, {.exposureEv = 4}, {});
    require(!dark.empty() && dark.rgba == bright.rgba, "exposure is not applied to the HDR before display");
    require(dark.label.find("display scale") != std::string::npos &&
                dark.label.find("no exposure or tone mapping") != std::string::npos,
            "labelled: " + dark.label);
    const DisplayImage fixed = displayLinearHdr(*frame, {}, {.automatic = false, .scale = 0});
    require(std::all_of(fixed.rgba.begin(), fixed.rgba.end(),
                        [n = 0](std::uint8_t v) mutable { return ++n % 4 == 0 || v == 0; }),
            "a chosen scale of 0 gives black: the scale multiplies the linear values");
}

MM_TEST(probeReadsTheKeptFrameAndSaysWhatIsMissing) {
    PreviewScene scene = experimentScene(1);
    PreviewRun run;
    run.setScenario(lowScenario(scene));
    const auto kept = run.render({.output = {96, 54}, .channel = aether::View::Light});
    const ProbeReading r = probeFrame(*kept, {-3, 0});
    require(r.output.inside && r.outputValue, "the output's cell and value");
    require(r.transfer.inside && r.light && r.coverage && r.transmittance && r.emission,
            "the transfer's cell");
    require(r.light->peak() > 0, "the source lights the medium 2 m away");
    require(!r.mediumDensity && !r.velocity && !r.lightMask, "the run's own values need a click probe");
    const std::vector<ProbeLine> lines = probeLines(r, false);
    const auto line = [&](const std::string& name) {
        return *std::find_if(lines.begin(), lines.end(), [&](const ProbeLine& l) { return l.name == name; });
    };
    require(line("Raw light (R-HRC)").available && line("Raw light (R-HRC)").where.starts_with("transfer "),
            "the raw light with its grid and cell");
    require(!line("Medium density").available &&
                line("Medium density").reason.find("click") != std::string::npos,
            "the medium's density: unavailable, with how to get it");
    require(!line("Sample ID").available &&
                line("Sample ID").reason.find("ReferenceFrame") != std::string::npos,
            "no sample id: the missing input named");

    // A Final frame without a probe keeps no diagnostic images: the transfer's values are missing, said so.
    const auto final = run.render({.output = {96, 54}});
    const std::vector<ProbeLine> bare = probeLines(probeFrame(*final, {-3, 0}), false);
    const auto light =
        std::find_if(bare.begin(), bare.end(), [](const ProbeLine& l) { return l.name == "Emission S"; });
    require(light != bare.end() && !light->available && !light->reason.empty(), "not kept: " + light->reason);

    // A click probe is read by the run: medium and masks too.
    const auto clicked = run.render({.output = {96, 54}, .probe = WorldPoint{-3, 0}});
    require(clicked->probe && clicked->probe->mediumDensity, "the run read the medium");
    const std::vector<ProbeLine> read = probeLines(*clicked->probe, true);
    require(std::any_of(read.begin(), read.end(),
                        [](const ProbeLine& l) { return l.name == "Medium density" && l.available; }),
            "and the lines show it");

    require(!probeUnavailable(true, kept.get(), 0, true).empty(), "playing: unavailable");
    require(!probeUnavailable(false, nullptr, 0, true).empty(), "no frame: unavailable");
    require(!probeUnavailable(false, kept.get(), 0, false).empty(), "an outdated picture: unavailable");
    require(!probeUnavailable(false, kept.get(), 5, true).empty(), "another step: unavailable");
    require(probeUnavailable(false, kept.get(), 0, true).empty(), "paused and current: available");
}

MM_TEST(fullWallCheckPassesOnlyWhenMeasuredAndIsolated) {
    const auto start = std::chrono::steady_clock::now();
    const RenderRequest light{.output = {160, 90}, .channel = aether::View::Light};
    PreviewScene wall = experimentScene(2);
    PreviewRun run;
    run.setScenario(lowScenario(wall));
    const auto frame = run.render(light);
    const OcclusionCheck c = checkFullWall(*frame, wall, experimentLight, experimentWall, light);
    require(c.measured && c.isolated, "measured and isolated: " + c.unavailable);
    require(c.front > 1e-3 && c.frontCells > 10 && c.behindCells > 10, "cells in front and behind");
    require(c.passed, "no direct light behind the full wall: " + std::to_string(c.behind) + " vs " +
                          std::to_string(c.front));
    requireNear(c.tolerance, 1.0 / 1024, 1e-15, "one RGBA16F step");

    // Without the kept raw field nothing is measured, and nothing is passed.
    const RenderRequest final{.output = {160, 90}};
    const OcclusionCheck none =
        checkFullWall(*run.render(final), wall, experimentLight, experimentWall, final);
    require(!none.measured && !none.passed && !none.unavailable.empty(), "not measured: " + none.unavailable);

    // Another light makes it not isolated: measured, but no verdict.
    PreviewScene two = wall;
    addLight(two, {-4, 2});
    run.setScenario(lowScenario(two));
    const OcclusionCheck other =
        checkFullWall(*run.render(light), two, experimentLight, experimentWall, light);
    require(other.measured && !other.isolated && !other.passed, "two sources: no verdict");

    // The slit wall does not close the area: light passes it, and the check says why.
    PreviewScene slits = experimentScene(3);
    run.setScenario(lowScenario(slits));
    const auto open = run.render(light);
    const OcclusionCheck through = checkFullWall(*open, slits, experimentLight, experimentSlits, light);
    require(through.measured && !through.isolated && !through.passed, "openings: not a full wall");
    require(through.behind > c.behind * 100 + 1e-6, "and light does pass the openings");
    require(checkFullWall(*open, slits, experimentLight, experimentWall, light)
                    .unavailable.find("not in the scene") != std::string::npos,
            "the full wall is gone in step 3");
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    require(ms < 6000, "small and fast enough for a test: " + std::to_string(ms) + " ms");
}

MM_TEST(firstExperimentScenesAreBuiltStepByStep) {
    const std::vector<ExperimentStep>& steps = firstExperimentSteps();
    require(steps.size() == 6, "six steps");
    require(steps[1].measuresWall && steps[4].compares, "step 2 measures, step 5 compares");
    require(steps[1].channels.front() == LightingChannel::Coverage &&
                steps[1].channels.back() == LightingChannel::Light,
            "step 2: Occlusion, then raw R-HRC");
    require(steps[5].channels.size() == 7 && steps[5].channels.back() == LightingChannel::Final,
            "step 6: seven channels in order, the final picture last");

    const PreviewScene one = experimentScene(1);
    require(one.id == experimentSceneId && one.fog.visible && one.fog.simulate && one.fog.medium.swirl == 0 &&
                one.fog.medium.atmosphere > 0 && one.fog.look.bloomScale == 0,
            "a uniform, still medium; no bloom share");
    require(one.lights.size() == 1 && one.lights[0].id == experimentLight && one.lights[0].radiusM > 0 &&
                one.lights[0].pose.position.x < 0 && one.obstacles.empty() && one.instances.empty(),
            "one small finite source on the left, nothing else");
    require(writeScene(experimentScene(2)) == writeScene(experimentScene(2)),
            "a step always gives the same scene");

    const PreviewScene two = experimentScene(2);
    const aether::PlaneRect area = extendedArea(two);
    require(two.obstacles.size() == 1 && two.obstacles[0].id == experimentWall &&
                two.obstacles[0].shape.heightM > area.height() && two.obstacles[0].roles.transmission == 0,
            "an opaque wall taller than the extended area");
    require(checkScene(two).empty(), "a valid scene");

    const PreviewScene three = experimentScene(3);
    require(three.obstacles.size() == 1 && three.obstacles[0].id == experimentSlits &&
                three.obstacles[0].shape.slits == 3 && checkScene(three).empty(),
            "the matching slit wall with three openings");
    requireNear(openingCells(three, .05), 10, 1e-9, "0.5 m openings are 10 cells of a 5 cm grid");
    require(editReach(two, three) == EditReach::Geometry,
            "replacing the wall is a geometry edit: Inspect Lighting");

    const PreviewScene four = experimentScene(4);
    require(four.instances.size() == 1 && four.instances[0].effect == experimentEffect &&
                four.instances[0].startSeconds == 0.0 &&
                four.instances[0].pose.position.x == one.lights[0].pose.position.x && !four.lights[0].enabled,
            "furnace-burst at the source's place, the small source off");
    require(editReach(three, four) == EditReach::History, "adding the burst replays");

    ExperimentLocks locks{.camera = one.camera, .seed = 7};
    require(brokenLocks(locks, one.camera, {.bloom = false}, experimentStepIndex, 7).empty(), "held");
    const std::vector<std::string> broken =
        brokenLocks(locks, one.camera, {.exposureEv = 1, .bloom = false}, 3, 8);
    require(broken.size() == 3, "exposure, step and seed broken: " + std::to_string(broken.size()));
}

MM_TEST(prerenderedSwitchLeavesOutTexturedSpritesOnly) {
    PreviewRun run;
    run.setScenario(lowScenario(burstScene(), {fixture("explosion", "explosion")}));
    run.seek(6);
    RenderRequest r = small;
    r.output = {320, 180}; // the debris (5 cm, untextured) covers pixels
    const auto all = run.render(r);
    r.prerendered = false;
    const auto untextured = run.render(r);
    r.directParticles = false;
    const auto none = run.render(r);
    const auto differs = [](const aether::Grid<aether::Paint>& a, const aether::Grid<aether::Paint>& b) {
        for (std::size_t i = 0; i < a.cells.size(); ++i) {
            const aether::Rgba x = a.cells[i].colour, y = b.cells[i].colour;
            if (x.r != y.r || x.g != y.g || x.b != y.b || x.a != y.a) {
                return true;
            }
        }
        return false;
    };
    require(differs(all->reference.output, untextured->reference.output),
            "the fireball's textured sprites go");
    require(differs(untextured->reference.output, none->reference.output), "the untextured sprites stay");
    const Capture c = capture(*untextured, *run.scenario(), r, {});
    require(c.inputs.json["render"]["prerendered"] == false, "the switch is a locked input of a capture");
}

MM_TEST(abResultOfAnotherHistoryIsRunAgainThenMarked) {
    // 13.2, A/B: a seed (or revision) that changed while the run was being prepared.
    const auto scenario = lowScenario(burstScene(), {fixture("explosion", "explosion")});
    CompareJob job{.name = "A", .scenario = scenario, .render = small, .display = {}, .step = 6};
    job.attempts = 1;
    PreviewRun run;
    PreviewScene reseeded = burstScene();
    reseeded.seed = 99;
    run.setScenario(lowScenario(reseeded, {fixture("explosion", "explosion")}));
    run.seek(6);
    PreviewResult wrong{.generation = 1, .step = 6, .reachedTarget = true, .historyKey = run.historyKey()};
    wrong.frame = run.render(small);
    const ResultCheck first = checkResult(wrong, job);
    require(first.use == ResultUse::Retry && first.reason.find("seed") != std::string::npos,
            "repeated with the job's own inputs: " + first.reason);
    job.attempts = compareAttempts;
    const ResultCheck last = checkResult(wrong, job);
    require(last.use == ResultUse::Incomplete, "then kept only as incomplete");
    CompareSlot marked = slotOf(job, wrong, {.label = "A"});
    markIncomplete(marked.capture, last.reason);
    require(!marked.capture.incomplete.empty(), "with the reason");

    PreviewResult shortOf = wrong;
    shortOf.reachedTarget = false;
    job.attempts = 1;
    require(checkResult(shortOf, job).use == ResultUse::Retry, "a step short of the target: again");
    PreviewResult failed{.generation = 2, .error = "boom"};
    require(checkResult(failed, job).reason.find("boom") != std::string::npos, "a failed run says why");

    // Through the worker, the job's own request gives its own state: a capture, equal to a direct one.
    CompareJob fromPlayback = job;
    fromPlayback.render.gpuDisplay = std::make_shared<const DisplaySettings>();
    require(!jobRequest(fromPlayback).view.gpuDisplay, "comparisons always request HDR readback");
    PreviewWorker worker;
    const std::uint64_t g = worker.submit(jobRequest(job));
    const auto result = worker.waitFor(g, std::chrono::seconds(20));
    require(result && checkResult(*result, job).use == ResultUse::Capture,
            "the worker's result is the job's");
    const CompareSlot slot = slotOf(job, *result, {.label = "A"});
    PreviewRun direct;
    direct.setScenario(scenario);
    direct.seek(6);
    const Capture again =
        capture(*direct.render(small), *scenario, small, {}, direct.applied(), {.label = "A again"});
    require(rerunMatches(slot.capture, again), "re-running A gives A");
    require(slot.step == 6 && slot.shown.width == 64, "the slot keeps what made it and its picture");
}

MM_TEST(abPresetsDifferencesAndExport) {
    const RunScenario scenario =
        makeScenario(burstScene(), {fixture("explosion", "explosion")}, {.profile = aether::Profile::Low});
    const std::vector<ExperimentPreset> presets =
        experimentPresets({.scenario = scenario, .render = small, .display = {}}, {});
    const std::vector<CompareJob> rhrc = presetJobs(presets[0], 6);
    require(rhrc.size() == 4 && std::all_of(rhrc.begin(), rhrc.end(),
                                            [&](const CompareJob& j) {
                                                return j.step == 6 &&
                                                       j.scenario->historyKey() == scenario.historyKey();
                                            }),
            "four optical variants at one step and one history");
    require(presetJobs(presets[2], 6).empty(), "an unavailable preset runs nothing");

    PreviewRun run;
    run.setScenario(std::make_shared<const RunScenario>(scenario));
    run.seek(6);
    const auto frame = run.render(small);
    const Capture a = capture(*frame, scenario, small, {}, run.applied(), {.label = "A"});
    RenderRequest transfer = small;
    transfer.fog = aether::FogMode::Transfer;
    const Capture b = capture(*run.render(transfer), scenario, transfer, {}, run.applied(), {.label = "B"});
    const DisplayImage same = differenceImage(a, a, DifferenceSpace::LinearHdr, 0);
    require(!same.empty() && std::all_of(same.rgba.begin(), same.rgba.end(),
                                         [n = 0](std::uint8_t v) mutable { return ++n % 4 == 0 || v == 0; }),
            "A against itself: black");
    const DisplayImage hdr = differenceImage(a, b, DifferenceSpace::LinearHdr, 0);
    require(hdr.label.find("linear HDR") != std::string::npos, "labelled linear HDR: " + hdr.label);
    require(differenceImage(a, b, DifferenceSpace::Display, 0).label.find("display") != std::string::npos,
            "labelled display");
    RenderRequest wide = small;
    wide.output = {80, 45};
    const Capture w = capture(*run.render(wide), scenario, wide, {});
    const DisplayImage refused = differenceImage(a, w, DifferenceSpace::LinearHdr, 0);
    require(refused.empty() && refused.label.find("different grids") != std::string::npos,
            "no difference of different grids: " + refused.label);

    const auto description = captureDescription(a, "x-A.png");
    require(description["image"]["file"] == "x-A.png" &&
                description["image"]["hdr"].get<std::string>().starts_with("not saved"),
            "the description says the PNG is the display conversion");
    require(description["inputs"]["render"]["fog"] == "ambient", "with the locked inputs");
    const Comparison c = compare(a, b);
    const auto both = comparisonDescription(c, a, b, "x-A.png", "x-B.png");
    bool fog = false;
    for (const auto& d : both["differences"]) {
        fog = fog || (d["field"] == "/render/fog" && d["logical"] == true);
    }
    require(both["sameLogicalInputs"] == false && fog && both["hdr"]["comparable"] == true,
            "the differing inputs and the image differences");
    require(exportStem("20261221-120000", "A/B: x") == "20261221-120000-A-B--x", "a safe file stem");

    const RunScenario textured = makeScenario(burstScene(), {fixture("explosion", "explosion")});
    const std::vector<std::string> paths = resourcePaths(textured);
    require(std::find(paths.begin(), paths.end(), "effects/textures/fireball.png") != paths.end(),
            "the effects' pictures are the capture's resources");

    PreviewFrame inspected = *frame;
    inspected.inspected = true;
    require(!shownFrameNotes(inspected, scenario).empty() && shownFrameNotes(*frame, scenario).empty(),
            "Inspect Lighting cannot be repeated from the scenario alone");
}
