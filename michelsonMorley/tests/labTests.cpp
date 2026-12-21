// Profiles, A/B comparison and the Performance Lab (work order MM_10, MM_11, MM_12, 13.2).
#include "studio/comparison.hpp"
#include "studio/performanceLab.hpp"
#include "studio/qualityProfile.hpp"
#include "tests/testing.hpp"

#include <algorithm>
#include <memory>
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

PreviewScene smallScene() {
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

const RenderRequest smallRequest{.output = {64, 36}, .fog = aether::FogMode::Ambient, .probe = std::nullopt};

Capture captureAt(const RunScenario& scenario, std::int64_t step, const std::string& label) {
    PreviewRun run;
    run.setScenario(std::make_shared<const RunScenario>(scenario));
    run.seek(step);
    const auto frame = run.render(smallRequest);
    return capture(*frame, scenario, smallRequest, {}, run.applied(), {.label = label});
}

bool hasField(const std::vector<InputDifference>& d, const std::string& field, bool logical = true) {
    return std::any_of(d.begin(), d.end(),
                       [&](const InputDifference& x) { return x.field == field && x.logical == logical; });
}
} // namespace

MM_TEST(profileShowsRequestedAndAcceptedWithReason) {
    QualityProfileDocument profile;
    profile.base = aether::Profile::Medium;
    profile.output = {960, 540};
    profile.memoryBytes = 6u << 20; // too little for Medium's images
    const aether::PlaneRect visible = aether::visibleRect(sceneView({}));
    const PlanComparison plan = comparePlan(profile, visible);
    const auto light = std::find_if(plan.rows.begin(), plan.rows.end(),
                                    [](const TargetRow& r) { return r.name == "light"; });
    require(light != plan.rows.end(), "the transfer's light target is listed");
    require(light->requested.cells() > light->accepted.cells(),
            "requested " + std::to_string(light->requested.width) + " x " +
                std::to_string(light->requested.height) + " is larger than accepted " +
                std::to_string(light->accepted.width) + " x " + std::to_string(light->accepted.height));
    require(!light->reason.empty(), "with the reason");
    require(light->reason.find("memory") != std::string::npos, "the memory limit is named: " + light->reason);
    require(!plan.accepted.limitedBy.empty(), "the plan says what limited it");
    // The requested size is Aether's own profile size, not a table of ours.
    require(plan.requested.light.map.size == comparePlan(QualityChoice{.profile = aether::Profile::Medium},
                                                         profile.output, visible, profile.marginM)
                                                 .accepted.light.map.size,
            "the request is the profile without limits");
    // A quality step names itself.
    QualityProfileDocument stepped = profile;
    stepped.memoryBytes.reset();
    stepped.step = 3;
    const PlanComparison lower = comparePlan(stepped, visible);
    const bool named = std::any_of(lower.rows.begin(), lower.rows.end(), [](const TargetRow& r) {
        return r.reason.find("step") != std::string::npos;
    });
    require(named, "a target lowered by the quality step says which step");
    const std::string written = writeProfile(profile);
    const ProfileReadResult read = readProfile(written);
    require(read.problems.empty() && writeProfile(read.profile) == written, "the profile round-trips");
}

MM_TEST(rerunOfAHasEqualLogicalInputs) {
    const RunScenario scenario =
        makeScenario(smallScene(), {fixture("explosion", "explosion")}, {.profile = aether::Profile::Low});
    const Capture a = captureAt(scenario, 6, "A");
    const Capture again = captureAt(scenario, 6, "A again");
    require(sameLogicalInputs(a.inputs, again.inputs), "the same logical inputs");
    const std::vector<InputDifference> d = differences(a.inputs, again.inputs);
    require(d.size() == 1 && d[0].field == "/label" && !d[0].logical, "only the label differs");
    require(rerunMatches(a, again), "and the same linear image");
    const Comparison c = compare(a, again);
    require(c.hdr.comparable && c.hdr.differing == 0 && c.hdr.space.starts_with("linear HDR"),
            "HDR, labelled");
    require(c.display.comparable && c.display.space.starts_with("display"), "display, labelled");
    require(c.complete(), "nothing made it incomplete");
}

MM_TEST(differencesFindSeedAndRevision) {
    const RunScenario scenario =
        makeScenario(smallScene(), {fixture("explosion", "explosion")}, {.profile = aether::Profile::Low});
    const Capture a = captureAt(scenario, 6, "A");

    RunScenario seeded = scenario;
    seeded.scene.seed = 99;
    const Capture b = captureAt(seeded, 6, "B");
    const std::vector<InputDifference> seeds = differences(a.inputs, b.inputs);
    require(hasField(seeds, "/scene/seed"), "the scene seed differs");
    require(hasField(seeds, "/instanceSeeds/boom"), "and so does the instance's derived seed");
    require(seeds.front().logical, "logical differences come first");
    require(!rerunMatches(a, b), "a different seed is not a re-run");

    RunScenario revised = scenario;
    revised.effects[0].text.insert(revised.effects[0].text.rfind('}'), ",\n  \"futureNote\": \"x\"\n");
    revised.effects[0].revision = 0;
    const Capture r = captureAt(revised, 6, "B");
    require(hasField(differences(a.inputs, r.inputs), "/effects/explosion"), "the revision differs");

    // Different grids are not compared pixel by pixel.
    RunScenario larger = scenario;
    PreviewRun run;
    run.setScenario(std::make_shared<const RunScenario>(larger));
    run.seek(6);
    RenderRequest wide = smallRequest;
    wide.output = {80, 45};
    const Capture w = capture(*run.render(wide), larger, wide, {});
    const ImageDifference grid = compareHdr(a, w);
    require(!grid.comparable && grid.reason.find("different grids") != std::string::npos,
            "refused: " + grid.reason);

    // A live revision makes a capture incomplete, and the comparison says which side.
    RunScenario live = scenario;
    live.liveRevisions.push_back({.step = 3, .effect = revised.effects[0]});
    const Capture l = captureAt(live, 6, "B");
    const Comparison c = compare(a, l);
    require(!c.complete() && c.incomplete[0].starts_with("B: effect explosion was replaced"),
            "incomplete: " + (c.incomplete.empty() ? std::string() : c.incomplete[0]));
}

MM_TEST(experimentPresetsAreTheMatrix) {
    const ExperimentBase base{.scenario = makeScenario(smallScene(), {fixture("explosion", "explosion")}),
                              .render = smallRequest,
                              .display = {}};
    const std::vector<ExperimentPreset> presets = experimentPresets(base, {});
    require(presets.size() == 6, "six questions");
    require(presets[0].opticalOnly && presets[0].variants.size() == 4, "R-HRC: four optical variants");
    for (const ExperimentVariant& v : presets[0].variants) {
        require(v.scenario.historyKey() == base.scenario.historyKey(), "one history for optical variants");
    }
    require(presets[1].variants.size() == 3 && !presets[1].variants[0].exact &&
                presets[1].variants[0].note.find("Budget") != std::string::npos,
            "transfer grids: inexact, naming the missing input");
    require(!presets[2].available, "3D shadows: unavailable");
    require(presets[3].variants.size() == 4, "four profiles");
    require(!presets[4].available, "tool revisions need two revisions");
    require(presets[5].variants.size() >= 2, "temporal trail: unchanged and changed");
}

MM_TEST(percentilesOnSyntheticNumbers) {
    std::vector<std::optional<double>> values;
    for (int i = 1; i <= 100; ++i) {
        values.push_back(double(i));
    }
    const Percentiles p = percentiles(values);
    require(p.count == 100 && p.missing == 0, "100 values");
    requireNear(*p.p50, 50, 0, "P50 is the 50th value");
    requireNear(*p.p95, 95, 0, "P95 is the 95th value");
    requireNear(*p.p99, 99, 0, "P99 is the 99th value");
    requireNear(*p.max, 100, 0, "max");
    requireNear(*p.mean, 50.5, 1e-12, "mean");

    const std::vector<double> five = {1, 2, 3, 4, 5};
    requireNear(*percentile(five, .5), 3, 0, "ceil(2.5) = 3");
    requireNear(*percentile(five, .95), 5, 0, "ceil(4.75) = 5");
    const Percentiles shortSeries = percentiles(std::vector<std::optional<double>>{1., 2., 3., 4., 5.});
    require(!shortSeries.warnings.empty(), "a short series warns");

    const Percentiles empty = percentiles(std::vector<std::optional<double>>{});
    require(empty.count == 0 && !empty.p50 && !empty.p95 && !empty.max && !empty.mean, "N = 0: unavailable");

    // Missing GPU readings never become 0.
    const std::vector<std::optional<double>> gpu = {std::nullopt, 2.0, std::nullopt, 4.0};
    const Percentiles g = percentiles(gpu);
    require(g.count == 2 && g.missing == 2, "two readings, two missing");
    requireNear(*g.p50, 2, 0, "the missing ones are not zeros below the real ones");
    LabReport report;
    report.samples.push_back({.series = "s", .count = 1, .cpuStepMs = 1.5});
    report.samples.push_back({.series = "s", .count = 1, .cpuStepMs = 2.5});
    report.summaries = summarize(report.samples);
    require(report.summaries[0].gpuMs.count == 0 && !report.summaries[0].gpuMs.p50, "no GPU percentile");
    const std::string csv = labCsv(report);
    require(csv.find(",N/A,") != std::string::npos && csv.find(",0.0000,") == std::string::npos,
            "CSV writes N/A, never 0");
    const nlohmann::ordered_json json = labJson(report);
    require(json["summaries"][0]["gpuMs"]["p50"].is_null(), "JSON writes null");
    require(json["target"]["status"].get<std::string>().starts_with("N/A"),
            "the 2.3 ms target is not tested");
}

MM_TEST(labSeriesStayApartAndCancelMarksPartial) {
    std::vector<LabSample> samples;
    for (int i = 0; i < 4; ++i) {
        samples.push_back({.series = "a", .count = 5, .repetition = i % 2, .cpuStepMs = 1.0 + i});
        samples.push_back({.series = "b", .count = 5, .repetition = 0, .cpuStepMs = 10.0 + i});
    }
    const std::vector<SeriesSummary> s = summarize(samples);
    require(s.size() == 2 && s[0].series == "a" && s[1].series == "b", "two series, never mixed");
    requireNear(*s[0].cpuStepMs.max, 4, 0, "a's own maximum");
    requireNear(*s[1].cpuStepMs.p50, 11, 0, "b's own median");
    require(s[0].repetitions == 2, "repetitions counted");

    // The layout is prefix-stable: a smaller count uses the first slots of a larger one.
    SeriesDescription series{.label = "sparks",
                             .scene = newScene("lab", "Lab"),
                             .effect = fixture("sparks", "sparks"),
                             .quality = {.profile = aether::Profile::Low}};
    series.scene.marginM = .5;
    series.scene.fog.medium.atmosphere = 0;
    series.counts = {1, 3, 200};
    series.repetitions = 2;
    series.warmUpSteps = 2;
    series.measuredFrames = 3;
    series.render = {.output = {32, 18}, .fog = aether::FogMode::None, .probe = std::nullopt};
    const std::vector<LayoutSlot> three = layoutSlots(series, 3), ten = layoutSlots(series, 10);
    for (int i = 0; i < 3; ++i) {
        require(three[std::size_t(i)].position == ten[std::size_t(i)].position, "the same first slots");
    }
    series.instanceCapacity = 50;
    const PlannedCounts planned = plannedCounts(series);
    require(planned.counts == std::vector<int>({0, 1, 3, 50}), "control first, 200 limited by capacity");
    require(!planned.notes.empty(), "and the limit is noted");

    series.counts = {1, 3};
    int calls = 0;
    const LabReport report = runSeries(series, [&](const LabProgress&) { return ++calls <= 8; });
    require(report.partial && !report.cancelled.empty(), "cancelled: partial, with where");
    require(report.samples.size() == 8, "the samples taken are kept");
    require(std::any_of(report.summaries.begin(), report.summaries.end(),
                        [](const SeriesSummary& x) { return x.partial; }),
            "the interrupted count is marked partial");
    require(std::any_of(report.notes.begin(), report.notes.end(),
                        [](const std::string& n) { return n.starts_with("not measured"); }),
            "the counts not reached are listed");
    require(std::all_of(report.samples.begin(), report.samples.end(),
                        [](const LabSample& x) { return !x.gpuMs && x.cpuRenderMs; }),
            "CPU readings present, GPU missing");
    const LabReport whole = runSeries(series);
    require(!whole.partial && whole.samples.size() == 3 * 2 * 3, "a whole series: 3 counts x 2 x 3 frames");
    require(whole.summaries.size() == 3 && whole.summaries[2].count == 3, "summaries per count");
    require(std::any_of(whole.samples.begin(), whole.samples.end(),
                        [](const LabSample& x) { return x.count == 3 && x.instances == 3; }),
            "three instances run in the 3-count");
}
