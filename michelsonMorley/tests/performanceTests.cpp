// The Profile panel's rules and the Performance Lab's thread and files (work order MM_10, MM_12, 13.2 rows
// "Profil" and "Mjerenje").
#include "studio/labRunner.hpp"
#include "studio/profilePasses.hpp"
#include "tests/testing.hpp"

#include "prkos/aether/library.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
const TargetPass& passOf(const std::vector<TargetPass>& passes, const std::string& target) {
    const auto found =
        std::find_if(passes.begin(), passes.end(), [&](const TargetPass& p) { return p.target == target; });
    require(found != passes.end(), "a pass entry for " + target);
    return *found;
}

bool has(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

bool anyContains(const std::vector<std::string>& list, const std::string& part) {
    return std::any_of(list.begin(), list.end(),
                       [&](const std::string& s) { return s.find(part) != std::string::npos; });
}

SeriesDescription tinySeries() {
    SeriesDescription series{.label = "sparks tiny",
                             .scene = newScene("lab", "Lab"),
                             .effect = {.id = "sparks",
                                        .text = readText(aetherFixtures() / "valid" / "sparks.json"),
                                        .revision = 0,
                                        .source = "fixtures/valid/sparks.json"},
                             .quality = {.profile = aether::Profile::Low}};
    series.scene.marginM = .5;
    series.scene.fog.medium.atmosphere = 0;
    series.counts = {1, 2};
    series.repetitions = 1;
    series.warmUpSteps = 2;
    series.measuredFrames = 3;
    series.render = {.output = {32, 18}, .fog = aether::FogMode::None, .probe = std::nullopt};
    return series;
}

void waitUntilEnded(const LabRunner& lab) {
    for (int i = 0; i < 6000 && lab.running(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    require(!lab.running(), "the series ended within half a minute");
}
} // namespace

MM_TEST(profilePassesComeFromTheGpuPlan) {
    const aether::PlaneRect visible = aether::visibleRect(sceneView({}));
    const aether::TargetPlan plan =
        aether::planTargets({.profile = aether::Profile::Medium}, {960, 540}, visible, 2.0);
    const std::vector<TargetPass> passes = targetPasses(plan);
    require(passes.size() == 8, "one entry per planned target");

    const TargetPass& light = passOf(passes, "light");
    require(has(light.owners, "resolve x") && has(light.owners, "resolve y"),
            "R-HRC resolves write the light");
    require(light.format == "RGBA16F" && !light.history, "the light is RGBA16F, drawn anew each frame");
    require(light.gpuTime == "N/A", "GPU time is never measured: N/A, not 0");
    const TargetPass& emission = passOf(passes, "emission");
    require(has(emission.owners, "splats") && has(emission.owners, "inputs"), "splats and inputs write it");
    require(has(emission.reads, "density") && has(emission.reads, "light mask"), "and what inputs read");
    const TargetPass& density = passOf(passes, "density");
    require(density.history && has(density.reads, "density (last)"), "density steps from its own last state");
    require(density.format == "R16F", "density is R16F as planned");
    const TargetPass& sharp = passOf(passes, "sharp");
    require(sharp.note.find("straight onto the composite") != std::string::npos,
            "Medium's sharp share is the output: no image of its own (" + sharp.note + ")");

    const aether::TargetPlan off = aether::planTargets(
        {.profile = aether::Profile::Medium, .transfer = false}, {960, 540}, visible, 2.0);
    const std::vector<TargetPass> withoutTransfer = targetPasses(off);
    const TargetPass& noLight = passOf(withoutTransfer, "light");
    require(noLight.owners.empty() && noLight.note.starts_with("not planned"),
            "with the transfer off the light has no pass, and says why: " + noLight.note);

    const PlannedMemory memory = plannedMemory(plan);
    require(memory.images == plan.imageBytes && memory.transferLevels == plan.transferBytes,
            "the plan's bytes");
    require(memory.gpu > 0 && memory.gpuWithoutSharing >= memory.gpu && memory.history > 0,
            "the GPU plan's memory, after sharing, with its history");
}

MM_TEST(profileRequestLargerThanAcceptedKeepsTheRequest) {
    // 13.2 "Profil": a requested grid larger than the accepted one: both sizes, the reason, and the
    // requested setting kept as asked.
    ProfileEdit edit{QualityProfileDocument{}};
    edit.proposed.memoryBytes = 24u << 20; // a smaller transfer fits, Medium's does not
    const ProfileApply done = applyProposal(edit);
    require(done.applied && done.refused.empty(), "a valid proposal is applied");
    const aether::PlaneRect visible = aether::visibleRect(sceneView({}));
    const PlanComparison plan = comparePlan(edit.applied, visible);
    const std::vector<std::string> below = acceptedBelowRequest(plan);
    const TargetRow& light = plan.rows.back();
    require(light.name == "light" && light.acceptedUsed && light.accepted.cells() < light.requested.cells(),
            "the transfer runs, smaller than asked");
    const std::string sizes =
        std::to_string(light.requested.width) + " x " + std::to_string(light.requested.height) + " -> " +
        std::to_string(light.accepted.width) + " x " + std::to_string(light.accepted.height);
    require(anyContains(below, "light " + sizes + ": memory"),
            "the light's requested and accepted sizes with the memory reason, " + sizes);
    require(plan.requested.light.map.size == aether::planTargets({}, {960, 540}, visible, 2.0).light.map.size,
            "the request is Aether's own Medium plan");
    require(edit.applied.memoryBytes == (24u << 20) && edit.applied.base == aether::Profile::Medium,
            "the request stays as asked (not rewritten to what Aether accepted)");
    require(readProfile(writeProfile(edit.applied)).profile == edit.applied, "and is saved as asked");

    // A refusal keeps the last valid profile and says why; the proposal stays for the user to fix.
    edit.proposed.output = {0, 540};
    edit.proposed.marginM = 80;
    const ProfileApply refused = applyProposal(edit);
    require(!refused.applied && refused.refused.size() == 2, "two reasons: output and margin");
    require(edit.applied.output == aether::GridSize{960, 540} && edit.applied.marginM == 2,
            "the last valid profile stays applied");
    require(edit.proposed.output.width == 0 && edit.pending(), "the refused proposal is kept, pending");
    edit.revert();
    require(!edit.pending(), "Revert drops it");
    edit.resetToProfile();
    require(!edit.proposed.memoryBytes, "Reset to Profile goes back to the preset as opened");

    require(budgetOriginLabel("local").find("not SOKRAT") != std::string::npos, "the budget's origin");
    require(budgetOriginLabel("sokrat (simulated)").find("simulated") != std::string::npos, "simulated");
}

MM_TEST(profileProposalShowsGroupsAndReplays) {
    const PreviewScene scene = newScene("p", "P");
    const aether::PlaneRect visible = aether::visibleRect(sceneView(scene.camera));
    QualityProfileDocument applied;
    QualityProfileDocument proposed = applied;
    proposed.memoryBytes = 24u << 20;
    const PlanComparison now = comparePlan(applied, visible);
    const ProposalEffect memory =
        proposalEffect(now, comparePlan(proposed, visible), scene, applied.choice(), proposed.choice());
    const aether::GridSize transfer = now.accepted.light.map.size;
    require(anyContains(memory.lines, "emission + occlusion + light: " + std::to_string(transfer.width) +
                                          " x " + std::to_string(transfer.height) + " -> "),
            "the transfer's grid changes as one group");
    require(memory.targets.size() >= 3, "every target of the group is listed");

    QualityProfileDocument bigger = applied;
    bigger.output = {1920, 1080};
    const ProposalEffect output = proposalEffect(comparePlan(applied, visible), comparePlan(bigger, visible),
                                                 scene, applied.choice(), bigger.choice());
    require(!output.replays, "a new output size never replays the history");
    require(anyContains(output.lines, "composite: 960 x 540 -> 1920 x 1080"), "the composite grows");

    QualityProfileDocument stepped = applied;
    stepped.step = 3;
    require(qualityReplaysHistory(scene, applied.choice(), stepped.choice()),
            "a quality step changes the simulation: the history replays to the same step");
}

MM_TEST(profileComponentsOfAnEffect) {
    const aether::ParseResult parsed =
        aether::parseEffect(readText(aetherFixtures() / "valid" / "explosion.json"), "explosion.json");
    require(parsed.ok(), "the explosion fixture reads");
    const std::vector<TargetComponents> parts = targetComponents(*parsed.definition);
    auto partsOf = [&](const std::string& target) {
        const auto found = std::find_if(parts.begin(), parts.end(),
                                        [&](const TargetComponents& c) { return c.target == target; });
        return found == parts.end() ? std::vector<std::string>{} : found->parts;
    };
    require(has(partsOf("soft"), "emitter fire"), "fire is a soft element");
    require(has(partsOf("sharp"), "emitter debris") && has(partsOf("sharp"), "emitter embers"), "sharp ones");
    require(has(partsOf("emission"), "light flash"), "the flash lights the plane");
    require(has(partsOf("occlusion"), "emitter debris"), "debris blocks light");
    require(anyContains(partsOf("density"), "puff") && anyContains(partsOf("velocity"), "shockwave"),
            "medium events go to the fields");
}

MM_TEST(labRunnerMeasuresOnItsOwnThread) {
    const auto series = std::make_shared<const SeriesDescription>(tinySeries());
    LabRunner lab;
    require(lab.start(series, {}, {.app = "test app", .engine = "test engine"}), "a series starts");
    require(!lab.start(series), "a second one is refused while it runs");
    waitUntilEnded(lab);
    const std::shared_ptr<const LabReport> report = lab.report();
    require(report != nullptr && !report->partial, "a whole report");
    require(report->samples.size() == 3 * 3 && lab.sampleCount() == report->samples.size(),
            "control, 1 and 2 instances, 3 frames each, all seen live");
    require(lab.samplesFrom(7).size() == 2 && lab.samplesFrom(20).empty(), "only the new samples");
    require(report->appVersion == "test app" && report->engineVersion == "test engine", "versions written");
    require(std::all_of(report->samples.begin(), report->samples.end(),
                        [](const LabSample& s) { return s.cpuRenderMs && !s.gpuMs; }),
            "CPU readings present, GPU missing (never 0)");

    // Cancelled before its first measured frame: partial, with where it stopped.
    require(lab.start(series), "the runner starts again once ended");
    lab.cancel();
    waitUntilEnded(lab);
    require(lab.report() && lab.report()->partial && !lab.report()->cancelled.empty(),
            "cancel marks partial");
    require(lab.report()->samples.size() < 9, "and stops the measurement");
}

MM_TEST(gpuRequestsUseTheRunsRendererOrSayWhyNot) {
    // A stand-in GPU renderer: the CPU reference's picture with fixed fence times.
    int calls = 0;
    const RunCallbacks onGpu{.gpu = [&](const GpuFrameJob& job) {
        ++calls;
        GpuFrameResult r;
        r.ok = true;
        r.reference = aether::renderReference(job.plan, job.products, job.obstacles, &job.system.medium(),
                                              job.settings);
        r.times.device = "test device";
        r.times.frameMs = 1.5;
        r.times.passes = {{"splats", .25, 1}, {"inputs", .5, 1}};
        r.notes = {"a test note"};
        return r;
    }};
    SeriesDescription series = tinySeries();
    const auto scenario = std::make_shared<const RunScenario>(
        makeScenario(seriesScene(series, 1), {series.effect}, series.quality));
    PreviewRun run(onGpu);
    run.setScenario(scenario);
    run.seek(4);
    RenderRequest request = series.render;
    request.renderer = Renderer::Gpu;
    std::shared_ptr<const PreviewFrame> frame = run.render(request);
    require(frame->renderer == Renderer::Gpu && frame->gpu && frame->gpu->frameMs == 1.5 &&
                frame->cpu.renderMs == 0 && calls == 1,
            "the GPU drew it, with its times and no CPU render time");
    require(anyContains(frame->notes, "GPU: a test note"), "the GPU path's notes are the frame's");
    TargetPass pass;
    pass.owners = {"splats", "inputs", "film"};
    require(measuredGpuTime(pass, frame.get()) == "0.75 ms (fence: splats + inputs)",
            "the passes table sums the passes that write a target, labelled as fence times");
    require(measuredGpuTime(pass, nullptr).rfind("N/A", 0) == 0, "no frame: N/A, never 0");

    request.channel = aether::View::Sharp;
    frame = run.render(request);
    require(frame->renderer == Renderer::Cpu && !frame->gpu && anyContains(frame->notes, "does not keep") &&
                calls == 1,
            "a channel the GPU path does not keep is drawn by the CPU reference, saying so");

    PreviewRun failing({.gpu = [](const GpuFrameJob&) {
        GpuFrameResult r;
        r.error = "no device here";
        return r;
    }});
    failing.setScenario(scenario);
    frame = failing.render({.output = {32, 18}, .renderer = Renderer::Gpu});
    require(frame->renderer == Renderer::Cpu && anyContains(frame->notes, "no device here") &&
                frame->reference.output.size.cells() == 32 * 18,
            "a failed GPU frame is drawn by the CPU reference with the reason");
    PreviewRun without;
    without.setScenario(scenario);
    frame = without.render({.output = {32, 18}, .renderer = Renderer::Gpu});
    require(frame->renderer == Renderer::Cpu && anyContains(frame->notes, "no GPU renderer"),
            "a run without a GPU renderer says so");

    series.render.renderer = Renderer::Gpu;
    const LabReport report = runSeries(series, {}, onGpu);
    require(!report.samples.empty() &&
                std::all_of(report.samples.begin(), report.samples.end(),
                            [](const LabSample& s) { return s.gpuMs && *s.gpuMs == 1.5 && !s.cpuRenderMs; }),
            "the lab takes the GPU's frame time, and no CPU render time it did not measure");
    require(report.device.find("test device") != std::string::npos &&
                labJson(report)["units"]["gpuMs"].get<std::string>().find("fence") != std::string::npos,
            "the report names the device and the kind of time");
}

MM_TEST(cancelledSeriesContinuesWhereItStopped) {
    // 14.2 P11: a series stopped inside one configuration, then continued: the stopped count is measured
    // again from its first repetition, and the joined report is the same series as one run without a stop.
    const SeriesDescription series = tinySeries();
    int calls = 0;
    const LabReport stopped = runSeries(series, [&](const LabProgress&) { return ++calls <= 5; });
    require(stopped.partial && stopped.stoppedCount == 1, "stopped inside the 1-instance count");
    require(stopped.samples.size() == 5, "3 control frames and 2 of the 1-instance count kept");
    const std::optional<SeriesDescription> rest = remainingSeries(series, stopped);
    require(rest && !rest->control && rest->counts == std::vector<int>({1, 2}),
            "what is left: the stopped count again and the one after it, without the control");
    require(!remainingSeries(series, runSeries(series)), "a whole series leaves nothing");

    const LabReport joined = joinReports(stopped, runSeries(*rest));
    const LabReport whole = runSeries(series);
    require(!joined.partial && !joined.stoppedCount, "continued to the end: not partial");
    require(joined.samples.size() == whole.samples.size(), "as many frames as one whole run");
    for (std::size_t i = 0; i < whole.samples.size(); ++i) {
        const LabSample &a = joined.samples[i], &b = whole.samples[i];
        require(a.count == b.count && a.repetition == b.repetition && a.frame == b.frame &&
                    a.step == b.step && a.instances == b.instances && a.particles == b.particles &&
                    a.born == b.born,
                "frame " + std::to_string(i) + " is the uninterrupted run's");
    }
    require(joined.summaries.size() == 3 && std::none_of(joined.summaries.begin(), joined.summaries.end(),
                                                         [](const SeriesSummary& s) { return s.partial; }),
            "three summaries, none partial");
    require(std::any_of(joined.notes.begin(), joined.notes.end(),
                        [](const std::string& n) { return n.starts_with("continued after"); }) &&
                std::none_of(joined.notes.begin(), joined.notes.end(),
                             [](const std::string& n) { return n.starts_with("not measured"); }),
            "the notes say where it was continued and list nothing as missing");

    // The same through the runner: stopped before its first frame, then continued on its thread.
    LabRunner lab;
    require(!lab.resume(), "nothing to continue before a run");
    require(lab.start(std::make_shared<const SeriesDescription>(series)), "a series starts");
    lab.cancel();
    waitUntilEnded(lab);
    require(lab.resumable(), "a cancelled run can be continued");
    require(lab.resume(), "and continues");
    waitUntilEnded(lab);
    require(lab.report() && !lab.report()->partial && lab.report()->samples.size() == 3 * 3,
            "one whole report: control, 1 and 2 instances, 3 frames each");
    require(lab.series() && lab.series()->control && lab.series()->counts == series.counts,
            "the runner still holds the whole description");
    require(!lab.resumable(), "a whole report is not continued again");
}

MM_TEST(labReportFilesStayInTheLocalFolder) {
    using namespace std::chrono;
    const system_clock::time_point at =
        sys_days{year{2026} / 12 / 21} + hours{15} + minutes{30} + seconds{12};
    require(labReportStem("Furnace x N!", at) == "lab-furnace-x-n-20261221-153012", "a plain stem with UTC");
    require(labReportStem("", at) == "lab-series-20261221-153012", "an empty label still names the file");

    LabReport report;
    report.series = "s";
    report.samples.push_back({.series = "s", .count = 1, .cpuStepMs = 1.5, .cpuRenderMs = 9.0});
    report.summaries = summarize(report.samples);
    const LabFiles files = writeLabReport(scratchFolder() / "reports", "lab-s", report, nullptr);
    require(files.error.empty(), "written: " + files.error);
    require(readText(files.csv).starts_with("series,count,"), "the samples as CSV");
    require(readText(files.csv).find(",N/A,") != std::string::npos, "the missing GPU reading as N/A");
    const nlohmann::ordered_json json = nlohmann::ordered_json::parse(readText(files.json));
    require(json["schema"] == "michelson-morley.lab/1" && json["summaries"].size() == 1, "the summary JSON");

#if defined(__linux__)
    const std::optional<std::uint64_t> resident = processResidentBytes();
    require(resident && *resident > 0, "the process's resident memory is a real reading on Linux");
#endif
}

MM_TEST(startingProfilesAreAethersFour) {
    const std::filesystem::path folder =
        aetherFixtures() / ".." / ".." / ".." / ".." / "assets" / "michelsonMorley" / "profiles";
    for (const ProfileRow& row : profileTable()) {
        const std::string text = readCanonicalText(folder / (row.name + ".profile.json"));
        const ProfileReadResult read = readProfile(text);
        require(read.ok() && checkProfile(read.profile).empty(), row.name + ".profile.json reads");
        require(read.profile.base == row.profile && read.profile.id == row.name, "one per Aether profile");
        require(writeProfile(read.profile) == text, row.name + " is written as the profile writer writes it");
    }
}
