// The Performance Lab (work order MM_12): Configure (scene, effect, profile, counts, repetitions, warm-up,
// measured frames, layout), Start on the lab's own thread, Cancel (partial), Export CSV and JSON into the
// user's folder, live graphs of the CPU step, CPU render and GPU frame times per frame (the GPU's when the
// preview draws on the GPU, else empty, never 0), and the percentile table per count. The rules are in
// studio/performanceLab.hpp and studio/labRunner.hpp.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/performance.hpp"
#include "panels/style.hpp"
#include "studio/hashing.hpp"

#include "toolkit/graphEditor.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
std::string sizeText(aether::GridSize s) {
    return std::to_string(s.width) + " x " + std::to_string(s.height);
}

std::string ms(const std::optional<double>& v) {
    if (!v) {
        return "N/A";
    }
    char text[24];
    std::snprintf(text, sizeof text, "%.2f", *v);
    return text;
}

std::string countList(const std::vector<int>& counts) {
    std::string out;
    for (const int c : counts) {
        out += (out.empty() ? "" : ", ") + std::to_string(c);
    }
    return out;
}

const char* profileTitles[] = {"Low", "Medium", "High", "Ultra"};

/// The scene documents open now, in store order.
std::vector<const Document*> openScenes(const Workbench& bench) {
    std::vector<const Document*> scenes;
    for (const DocumentId id : bench.store().documents()) {
        if (const Document* d = bench.store().find(id); d && d->kind() == DocumentKind::Scene) {
            scenes.push_back(d);
        }
    }
    return scenes;
}
} // namespace

LabPanel::LabPanel() : countOn(standardCounts.size(), true) {
    repetitions = 2;
    measuredFrames = 30;
}

void LabPanel::follow(Workbench& bench) {
    if (runner.runSerial() != samplesOf) {
        samples.clear();
        samplesOf = runner.runSerial();
        graphedSamples = ~std::size_t(0);
    }
    for (LabSample& s : runner.samplesFrom(samples.size())) {
        samples.push_back(std::move(s));
    }
    if (restore.pending && runner.running() && bench.preview().clock().playing()) {
        playedDuring = true; // someone pressed Play: the preview's work overlapped the measurement
    }
    if (restore.pending && !runner.running()) {
        // 12.2.6: the measurement is over; the session as it was before (the preview plays again if it did).
        restore.pending = false;
        if (restore.playing && !bench.preview().clock().playing()) {
            bench.preview().clock().play();
        }
        if (const auto report = runner.report()) {
            bench.note("Performance Lab: " + std::to_string(report->samples.size()) + " frames measured" +
                           (report->partial ? " (partial: " + report->cancelled + ")" : "") +
                           "; the preview carries on as before",
                       report->partial ? Message::Level::Warning : Message::Level::Info);
        }
    }
}

const EffectText* LabPanel::effectText(Workbench& bench, std::string* missing) {
    if (effect.empty()) {
        *missing = "choose an effect to measure";
        return nullptr;
    }
    const std::string wanted[] = {effect};
    collected = bench.sources().collect(wanted, bench.store(), bench.catalog());
    const auto text = std::find_if(collected.effects.begin(), collected.effects.end(),
                                   [&](const EffectText& e) { return e.id == effect; });
    if (text == collected.effects.end()) {
        *missing =
            std::find(collected.reading.begin(), collected.reading.end(), effect) != collected.reading.end()
                ? "reading " + effect + "..."
                : "no valid revision of " + effect + " (open it, or fix its problems)";
        return nullptr;
    }
    return &*text;
}

std::vector<int> LabPanel::chosenCounts() const {
    std::vector<int> counts;
    for (std::size_t i = 0; i < standardCounts.size(); ++i) {
        if (countOn[i]) {
            counts.push_back(standardCounts[i]);
        }
    }
    return counts;
}

std::shared_ptr<const SeriesDescription> LabPanel::describe(Workbench& bench, const ProfilePanel& profile,
                                                            std::string* missing) {
    // The scene: its obstacles, lights and fog; its instances are replaced by the layout.
    PreviewScene scene = bench.preview().baseScene();
    const std::vector<const Document*> scenes = openScenes(bench);
    if (sceneChoice > 0 && std::size_t(sceneChoice) <= scenes.size()) {
        SceneReadResult read = readScene(scenes[std::size_t(sceneChoice - 1)]->text());
        if (!read.ok()) {
            *missing = "the scene " + scenes[std::size_t(sceneChoice - 1)]->title() + " has problems";
            return nullptr;
        }
        scene = std::move(read.scene);
    }
    const EffectText* text = effectText(bench, missing);
    if (!text) {
        return nullptr;
    }
    std::vector<int> counts = chosenCounts();
    if (counts.empty() && !control) {
        *missing = "choose at least one instance count";
        return nullptr;
    }
    const QualityProfileDocument& applied = profile.applied();
    return std::make_shared<const SeriesDescription>(SeriesDescription{
        .label = label.empty() ? std::string("lab series") : label,
        .scene = std::move(scene),
        .effect = *text,
        .quality = profileChoice == 0 ? applied.choice()
                                      : QualityChoice{.profile = aether::Profile(profileChoice - 1)},
        .counts = std::move(counts),
        .control = control,
        .repetitions = std::max(repetitions, 1),
        .warmUpSteps = std::max(warmUpSteps, 0),
        .measuredFrames = std::max(measuredFrames, 1),
        .layoutSeed = std::uint32_t(layoutSeed),
        .activation = staggered ? LabActivation::Staggered : LabActivation::Simultaneous,
        .staggerSeconds = staggerSeconds,
        .spread = spread,
        // 12.2.4: no A/B, no captures, no debug copies, no probe: the Final picture as the game draws it.
        .render = {.output = useProfileOutput ? applied.output : output,
                   .fog = bench.preview().view.fog,
                   .channel = aether::View::Final,
                   .probe = std::nullopt,
                   .keepViews = false,
                   .renderer = bench.preview().view.renderer},
        .instanceCapacity = std::max(instanceCapacity, 1),
        .particleCapacity = std::max(particleCapacity, 1)});
}

bool LabPanel::start(Workbench& bench, const ProfilePanel& profile) {
    std::string missing;
    const std::shared_ptr<const SeriesDescription> series = describe(bench, profile, &missing);
    if (!series) {
        bench.note("Performance Lab: " + missing, Message::Level::Warning);
        return false;
    }
    pausePreview(bench);
    Preview& preview = bench.preview();
    if (!runner.start(series, preview.setup().callbacks,
                      {.app = bench.setup().appVersion, .engine = bench.setup().runtimeVersion})) {
        restore.pending = false;
        return false;
    }
    bench.note("Performance Lab: measuring '" + series->label +
               "' on its own thread (the preview is paused)");
    return true;
}

void LabPanel::pausePreview(Workbench& bench) {
    // 12.2.1: the session as it is before the measurement is kept, and the preview pauses so that it does
    // not share the machine with the series.
    bench.writeSession();
    Preview& preview = bench.preview();
    restore = {.pending = true, .playing = preview.clock().playing()};
    playedDuring = false;
    preview.clock().pause();
    exported.clear();
}

bool LabPanel::resume(Workbench& bench) {
    if (!runner.resumable()) {
        return false;
    }
    const std::string stoppedAt = runner.report()->cancelled;
    pausePreview(bench);
    if (!runner.resume(bench.preview().setup().callbacks,
                       {.app = bench.setup().appVersion, .engine = bench.setup().runtimeVersion})) {
        restore.pending = false;
        return false;
    }
    bench.note("Performance Lab: continuing '" + runner.series()->label + "' (it was " + stoppedAt +
               "; that count is measured again from its first repetition)");
    return true;
}

bool LabPanel::startShort(Workbench& bench, const ProfilePanel& profile, const std::string& effectId,
                          std::vector<int> counts, int frames) {
    if (runner.running()) {
        return false;
    }
    effect = effectId;
    label = "demo: " + effectId + " x " + countList(counts);
    for (std::size_t i = 0; i < standardCounts.size(); ++i) {
        countOn[i] = std::find(counts.begin(), counts.end(), standardCounts[i]) != counts.end();
    }
    profileChoice = 1; // Low
    useProfileOutput = false;
    output = {320, 180};
    repetitions = 1;
    warmUpSteps = 5;
    measuredFrames = frames;
    control = true;
    return start(bench, profile);
}

void LabPanel::exportReport(Workbench& bench) {
    const std::shared_ptr<const LabReport> done = runner.report();
    if (!done) {
        return;
    }
    LabReport report = *done;
    report.target = fogTarget; // the target as the user set it now
    if (playedDuring) {
        report.notes.push_back(
            "the preview played during the measurement: its CPU work overlapped the series");
    }
    const std::shared_ptr<const SeriesDescription> series = runner.series();
    const LabFiles files =
        writeLabReport(bench.setup().localFolder / "reports",
                       labReportStem(report.series, std::chrono::system_clock::now()), report, series.get());
    if (!files.error.empty()) {
        bench.note("Export failed: " + files.error, Message::Level::Error);
        return;
    }
    exported = files.csv.filename().string() + " and " + files.json.filename().string();
    bench.note("Performance Lab: wrote " + files.csv.string() + " and " + files.json.filename().string());
}

// ---- Configure --------------------------------------------------------------------------------------------

void LabPanel::setup(Workbench& bench, const ProfilePanel& profile) {
    style::heading("Performance Lab");
    ImGui::SameLine();
    const bool onGpu = bench.preview().view.renderer == Renderer::Gpu;
    style::faintText(onGpu ? "GPU" : "CPU reference");
    style::tip(onGpu
                   ? "Frames are drawn by Aether's GPU passes (View > Draw on the CPU Reference to change): "
                     "GPU ms is the whole frame's " +
                         std::string(GpuTimes::method) + "; the CPU simulation is timed with steady_clock"
                   : std::string("Every time is measured with steady_clock on this machine: the CPU "
                                 "simulation and the CPU reference renderer. GPU times need View > Draw on "
                                 "the GPU"));
    const bool locked = runner.running();
    if (locked) {
        style::badge("~", "measuring: the inputs are fixed until it ends", style::warning);
    }
    ImGui::BeginDisabled(locked);
    ImGui::SetNextItemWidth(-60);
    style::inputString("Label", label);
    style::tip("The series' name in the table and the exported files");

    // Scene.
    const std::vector<const Document*> scenes = openScenes(bench);
    if (std::size_t(sceneChoice) > scenes.size()) {
        sceneChoice = 0;
    }
    const std::string base = "the preview's scene: " + bench.preview().baseScene().name;
    ImGui::SetNextItemWidth(-60);
    if (ImGui::BeginCombo("Scene", sceneChoice == 0
                                       ? base.c_str()
                                       : scenes[std::size_t(sceneChoice - 1)]->title().c_str())) {
        if (ImGui::Selectable(base.c_str(), sceneChoice == 0)) {
            sceneChoice = 0;
        }
        for (std::size_t i = 0; i < scenes.size(); ++i) {
            if (ImGui::Selectable((scenes[i]->title() + "##" + std::to_string(i)).c_str(),
                                  sceneChoice == int(i) + 1)) {
                sceneChoice = int(i) + 1;
            }
        }
        ImGui::EndCombo();
    }
    style::tip("Its obstacles, lights, fog and camera; its own instances are replaced by the layout. Open a "
               "scene document (Scene workspace) to measure it");

    // Effect.
    CatalogQuery query;
    query.kind = DocumentKind::Effect;
    const std::vector<const CatalogEntry*> effects = bench.catalog().search(query);
    if (effect.empty()) {
        if (const Document* d = bench.store().find(bench.activeDocument(DocumentKind::Effect))) {
            effect = d->stableId();
        } else if (!effects.empty()) {
            effect = effects.front()->id;
        }
    }
    ImGui::SetNextItemWidth(-60);
    if (ImGui::BeginCombo("Effect", effect.empty() ? "choose..." : effect.c_str())) {
        for (const CatalogEntry* e : effects) {
            if (ImGui::Selectable((e->id + "  (" + e->relativePath + ")").c_str(), e->id == effect)) {
                effect = e->id;
            }
        }
        ImGui::EndCombo();
    }
    style::tip("The effect's active valid revision (an open document's, else its file)");

    // Profile and output.
    const QualityProfileDocument& applied = profile.applied();
    const std::string appliedText = "the applied profile: " + applied.name + " (" +
                                    aether::profileName(applied.base) + ", step " +
                                    std::to_string(applied.step) + ")";
    ImGui::SetNextItemWidth(-60);
    if (ImGui::BeginCombo("Profile", profileChoice == 0
                                         ? appliedText.c_str()
                                         : profileTitles[std::clamp(profileChoice - 1, 0, 3)])) {
        if (ImGui::Selectable(appliedText.c_str(), profileChoice == 0)) {
            profileChoice = 0;
        }
        for (int i = 0; i < 4; ++i) {
            if (ImGui::Selectable((std::string("Aether's ") + profileTitles[i]).c_str(),
                                  profileChoice == i + 1)) {
                profileChoice = i + 1;
            }
        }
        ImGui::EndCombo();
    }
    style::tip("Fixed for the whole series. A count whose plan ran below it (memory, capacity) is kept apart "
               "and marked in the table");
    ImGui::Checkbox(("the profile's output " + sizeText(applied.output)).c_str(), &useProfileOutput);
    if (!useProfileOutput) {
        int size[2] = {output.width, output.height};
        ImGui::SetNextItemWidth(-60);
        if (ImGui::InputInt2("Output", size)) {
            output = {std::clamp(size[0], 16, 4096), std::clamp(size[1], 9, 4096)};
        }
    }
    style::tip("The size each measured frame is rendered at (by the CPU reference or the GPU, as the preview "
               "draws: View menu)");

    // Counts.
    ImGui::TextUnformatted("Instances");
    for (std::size_t i = 0; i < standardCounts.size(); ++i) {
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < ImGui::GetFrameHeight() + ImGui::CalcTextSize("100").x + 4) {
            ImGui::NewLine();
        }
        bool on = countOn[i];
        if (ImGui::Checkbox(("##count" + std::to_string(i)).c_str(), &on)) {
            countOn[i] = on;
        }
        ImGui::SameLine(0, 2);
        ImGui::TextUnformatted(std::to_string(standardCounts[i]).c_str());
    }
    ImGui::Checkbox("Control: the same scene without the effect first", &control);
    ImGui::SetNextItemWidth(110);
    ImGui::InputInt("Repetitions", &repetitions);
    repetitions = std::clamp(repetitions, 1, 50);
    ImGui::SetNextItemWidth(110);
    ImGui::InputInt("Warm-up steps", &warmUpSteps);
    warmUpSteps = std::clamp(warmUpSteps, 0, 10000);
    style::tip(
        "Run before the instances start (the path warmed without the effect, so a short explosion is not "
        "spent in the warm-up)");
    ImGui::SetNextItemWidth(110);
    ImGui::InputInt("Measured frames", &measuredFrames);
    measuredFrames = std::clamp(measuredFrames, 1, 100000);
    ImGui::SetNextItemWidth(110);
    ImGui::InputInt("Layout seed", &layoutSeed);
    style::tip(
        "Positions and start times come from it slot by slot: a smaller count uses the first slots of a "
        "larger one");
    if (ImGui::RadioButton("Simultaneous (peak flash)", !staggered)) {
        staggered = false;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Staggered", staggered)) {
        staggered = true;
    }
    if (staggered) {
        float s = float(staggerSeconds);
        ImGui::SetNextItemWidth(110);
        if (ImGui::DragFloat("s apart", &s, .005f, 0, 5, "%.3f")) {
            staggerSeconds = double(s);
        }
    }
    float share = float(spread);
    ImGui::SetNextItemWidth(110);
    if (ImGui::SliderFloat("Spread", &share, .05f, 1, "%.2f of the view")) {
        spread = double(share);
    }
    style::tip("Share of the camera's view the positions are drawn from: small values overlap the large "
               "transparent elements, large ones scatter them");
    if (ImGui::TreeNode("Aether's capacities of the run")) {
        ImGui::SetNextItemWidth(110);
        ImGui::InputInt("Instances", &instanceCapacity);
        ImGui::SetNextItemWidth(110);
        ImGui::InputInt("Particles", &particleCapacity);
        ImGui::TreePop();
    }
    ImGui::EndDisabled();

    // What will run (planned anew only when its inputs change: it reads the effect).
    std::string missing;
    const EffectText* text = locked ? nullptr : effectText(bench, &missing);
    Hasher key;
    key.add(text ? (text->revision != 0 ? text->revision : contentHash(text->text)) : 0);
    key.add(std::uint64_t(control)).add(std::uint64_t(locked ? runner.runSerial() : 0));
    key.add(std::uint64_t(instanceCapacity)).add(std::uint64_t(particleCapacity));
    for (const int c : chosenCounts()) {
        key.add(std::uint64_t(c));
    }
    if (key.value() != plannedKey) {
        plannedKey = key.value();
        const std::shared_ptr<const SeriesDescription> series =
            locked ? runner.series() : (text ? describe(bench, profile, &missing) : nullptr);
        planned = series ? plannedCounts(*series) : PlannedCounts{};
        plannedMissing = series ? std::string() : missing;
    }
    if (!plannedMissing.empty() || (!locked && !text)) {
        style::badge("~", missing.empty() ? plannedMissing : missing, style::faint);
    } else {
        const std::size_t frames = planned.counts.size() * std::size_t(std::max(repetitions, 1)) *
                                   std::size_t(std::max(measuredFrames, 1));
        const aether::GridSize size = useProfileOutput ? profile.applied().output : output;
        style::note("Runs " + countList(planned.counts) + " instances: " + std::to_string(frames) +
                    " measured frames, each one step and one " +
                    (bench.preview().view.renderer == Renderer::Gpu ? "GPU" : "CPU reference") +
                    " render at " + sizeText(size));
        for (const std::string& n : planned.notes) {
            style::badge("!", n, style::warning);
        }
    }
    commands(bench, profile, false);
    ImGui::Separator();
    target(bench);
    style::note("Editor times are not proof of the game's performance: these are CPU times of the preview's "
                "simulation and reference renderer on this machine, while the editor's window runs.");
}

void LabPanel::commands(Workbench& bench, const ProfilePanel& profile, bool compact) {
    if (runner.running()) {
        if (style::buttonOr("Cancel", !runner.cancelling(), "Cancelling...")) {
            runner.cancel();
        }
        style::tip(
            "Stop before the next measured frame; the samples taken stay, the report is marked partial");
        ImGui::SameLine();
        const LabProgress p = runner.progress();
        char text[96];
        std::snprintf(text, sizeof text, "%d instances, repetition %d, frame %d", p.count, p.repetition + 1,
                      p.frame + 1);
        ImGui::ProgressBar(p.total ? float(p.done) / float(p.total) : 0.f, {compact ? 260.f : -FLT_MIN, 0},
                           text);
    } else {
        std::string missing;
        const bool ready = effectText(bench, &missing) != nullptr && (control || !chosenCounts().empty());
        if (missing.empty() && !ready) {
            missing = "choose at least one instance count";
        }
        if (style::buttonOr("Start", ready, missing.c_str())) {
            start(bench, profile);
        }
        style::tip(
            "Measure the series on the lab's own thread (never the UI's or the preview's): the session "
            "is written and the preview paused first, and carries on afterwards");
        if (runner.resumable()) {
            ImGui::SameLine();
            if (ImGui::Button("Continue")) {
                resume(bench);
            }
            style::tip("Measure what the cancelled series left: the count it was stopped in, again from its "
                       "first repetition, and the counts after it, with the same description; one report of "
                       "both");
        }
        ImGui::SameLine();
        if (style::buttonOr("Export CSV + JSON", runner.report() != nullptr, "Nothing measured yet")) {
            exportReport(bench);
        }
        style::tip("The samples (CSV) and the summary with its method, units and marks (JSON), into the "
                   "reports folder of your local folder");
        if (!exported.empty() && !compact) {
            style::faintText("exported " + exported);
        }
    }
}

void LabPanel::target(Workbench& bench) {
    (void)bench;
    style::heading("Fog-and-transfer target");
    float total = float(fogTarget.totalMs);
    ImGui::SetNextItemWidth(110);
    if (ImGui::DragFloat("ms in all", &total, .01f, 0, 100, "%.2f")) {
        fogTarget.totalMs = double(total);
    }
    style::faintText("density | inputs | R-HRC | upsample + merge (ms)");
    float shares[4] = {float(fogTarget.densityMs), float(fogTarget.inputsMs), float(fogTarget.rhrcMs),
                       float(fogTarget.upsampleMergeMs)};
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::DragFloat4("##shares", shares, .01f, 0, 100, "%.2f")) {
        fogTarget.densityMs = double(shares[0]);
        fogTarget.inputsMs = double(shares[1]);
        fogTarget.rhrcMs = double(shares[2]);
        fogTarget.upsampleMergeMs = double(shares[3]);
    }
    style::tip("density, inputs, R-HRC, upsampling and merge (ms)");
    style::note(std::string("A ") + FogTransferTarget::label + ".");
    Percentiles gpu;
    if (const auto report = runner.report()) {
        for (const SeriesSummary& s : report->summaries) {
            if (s.gpuMs.count > gpu.count) {
                gpu = s.gpuMs;
            }
        }
    }
    style::note("~ " + targetStatus(fogTarget, gpu));
}

// ---- Results ----------------------------------------------------------------------------------------------

void LabPanel::results(Workbench& bench) {
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float graphWidth = std::floor(room.x * .5f);
    if (ImGui::BeginChild("lab-graphs", {graphWidth, room.y}, ImGuiChildFlags_None)) {
        graphs(bench, graphWidth - 8, room.y);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("lab-table", {0, room.y}, ImGuiChildFlags_None)) {
        table(bench);
    }
    ImGui::EndChild();
}

void LabPanel::graphs(Workbench& bench, float width, float height) {
    (void)bench;
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float each = std::max(48.f, (height - 3 * line) / 3 - 4);
    if (graphedSamples != samples.size() || graphedTarget != fogTarget.totalMs) {
        graphedSamples = samples.size();
        graphedTarget = fogTarget.totalMs;
        double stepMax = .1, renderMax = 1, gpuMax = fogTarget.totalMs * 1.4;
        bool anyGpu = false;
        for (const LabSample& s : samples) {
            stepMax = std::max(stepMax, s.cpuStepMs.value_or(0));
            renderMax = std::max(renderMax, s.cpuRenderMs.value_or(0));
            gpuMax = std::max(gpuMax, s.gpuMs.value_or(0));
            anyGpu = anyGpu || s.gpuMs.has_value();
        }
        const double n = std::max<double>(double(samples.size()), 10);
        auto base = [&](toolkit::Graph& g, double top, std::string_view unit) {
            g = toolkit::Graph{};
            g.x = {.minimum = 0, .maximum = n, .unit = "frame", .decimals = 0};
            g.y = {.minimum = 0, .maximum = top * 1.15, .unit = unit};
            g.margins.left = 40;
        };
        base(stepGraph, stepMax, "ms");
        base(renderGraph, renderMax, "ms");
        base(gpuGraph, gpuMax, "ms");
        toolkit::GraphTrace step{.points = {}, .colour = toolkit::Rgba::hex(0x2ec4b6), .readout = "CPU step"};
        toolkit::GraphTrace render{
            .points = {}, .colour = toolkit::Rgba::hex(0x7fb0c8), .readout = "CPU render"};
        toolkit::GraphTrace gpu{.points = {}, .colour = toolkit::Rgba::hex(0xc8a0e8), .readout = "GPU frame"};
        int lastCount = -1;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const LabSample& s = samples[i];
            // A missing reading leaves a gap's worth of nothing: it is never drawn as 0.
            if (s.cpuStepMs) {
                step.points.push_back({double(i), *s.cpuStepMs});
            }
            if (s.cpuRenderMs) {
                render.points.push_back({double(i), *s.cpuRenderMs});
            }
            if (s.gpuMs) {
                gpu.points.push_back({double(i), *s.gpuMs});
            }
            if (s.count != lastCount) {
                lastCount = s.count;
                for (toolkit::Graph* g : {&stepGraph, &renderGraph, &gpuGraph}) {
                    g->rules.push_back({.vertical = true, .at = double(i)});
                    g->labels.push_back(
                        {.at = {double(i), g->y.maximum},
                         .offsetX = 3,
                         .offsetY = 2,
                         .text = s.count == 0 ? std::string("control") : std::to_string(s.count) + " inst."});
                }
            }
        }
        stepGraph.traces.push_back(std::move(step));
        renderGraph.traces.push_back(std::move(render));
        gpuGraph.traces.push_back(std::move(gpu));
        gpuGraph.rules.push_back({.vertical = false,
                                  .at = fogTarget.totalMs,
                                  .colour = toolkit::Rgba::hex(0xe8a33a),
                                  .stroke = toolkit::Stroke::Dashed});
        gpuGraph.labels.push_back({.at = {0, fogTarget.totalMs},
                                   .offsetX = 4,
                                   .offsetY = -14,
                                   .text = "target (a hypothesis, GPU only)",
                                   .colour = toolkit::Rgba::hex(0xe8a33a)});
        if (!anyGpu) {
            gpuGraph.labels.push_back({.at = {n / 2, fogTarget.totalMs * .5},
                                       .offsetX = -80,
                                       .text = "N/A: drawn by the CPU reference",
                                       .colour = toolkit::Rgba::hex(0x96a5aa)});
        }
    }
    style::faintText("CPU step ms per frame: one fixed step of Aether's simulation (steady_clock)");
    toolkit::graphEditor("lab-step", stepGraph, stepDrag, width, each);
    style::faintText("CPU render ms per frame: the CPU reference renderer (renderReference)");
    toolkit::graphEditor("lab-render", renderGraph, renderDrag, width, each);
    style::faintText("GPU ms per frame: the whole Aether frame, fence time (an upper bound; SDL GPU has no "
                     "timer queries); empty when the CPU reference drew it, never 0");
    toolkit::graphEditor("lab-gpu", gpuGraph, gpuDrag, width, each);
}

void LabPanel::table(Workbench& bench) {
    (void)bench;
    const std::shared_ptr<const LabReport> report = runner.report();
    const bool live = runner.running();
    if (!report && samples.empty()) {
        style::note(
            "No series measured yet. Configure it on the left and Start: the table gives P50, P95, P99, "
            "the maximum and the number of valid samples per instance count.");
        return;
    }
    const std::vector<SeriesSummary> summaries =
        report && !live ? report->summaries : summarize(samples); // live: what is measured so far
    if (live) {
        style::badge("~", "measuring: the rows grow as frames are taken", style::warning);
    } else if (report && report->partial) {
        style::badge("!", "partial: " + report->cancelled, style::warning);
    }
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                      ImGuiTableFlags_SizingFixedFit;
    const char* columns[] = {"Instances",
                             "N",
                             "Step P50",
                             "P95",
                             "P99",
                             "max",
                             "Render P50",
                             "P95",
                             "P99",
                             "max",
                             "GPU",
                             "Particles P50",
                             "Born / thinned / refused",
                             "Profile",
                             "Marks"};
    const float tableHeight =
        std::max(ImGui::GetFrameHeight() * 3,
                 ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing() * 3.2f);
    std::vector<std::string> warnings;
    if (ImGui::BeginTable("lab-summaries", int(std::size(columns)), flags, {0, tableHeight})) {
        ImGui::TableSetupScrollFreeze(1, 1);
        for (const char* c : columns) {
            ImGui::TableSetupColumn(c);
        }
        ImGui::TableHeadersRow();
        for (const SeriesSummary& s : summaries) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s", s.count == 0 ? "0 (control)" : std::to_string(s.count).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%zu", s.cpuRenderMs.count);
            style::tip(std::to_string(s.cpuRenderMs.count) + " valid samples over " +
                       std::to_string(s.repetitions) + " repetitions; " +
                       std::to_string(s.cpuStepMs.missing) + " steps without a reading (not counted as 0)");
            for (const Percentiles* p : {&s.cpuStepMs, &s.cpuRenderMs}) {
                for (const std::optional<double>* v : {&p->p50, &p->p95, &p->p99, &p->max}) {
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(ms(*v).c_str());
                }
            }
            ImGui::TableNextColumn();
            style::faintText(s.gpuMs.count == 0 ? "N/A" : ms(s.gpuMs.p95));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.particles.p50 ? std::to_string(int(*s.particles.p50)).c_str() : "N/A");
            ImGui::TableNextColumn();
            ImGui::Text("%d / %d / %d", s.born, s.thinned, s.rejected);
            ImGui::TableNextColumn();
            std::string profiles;
            for (const std::string& p : s.profiles) {
                profiles += (profiles.empty() ? "" : ", ") + p;
            }
            ImGui::TextUnformatted(profiles.c_str());
            ImGui::TableNextColumn();
            std::string marks;
            if (s.partial) {
                marks += "partial ";
            }
            if (s.profileChanged) {
                marks += "below the profile ";
            }
            if (!s.cpuRenderMs.warnings.empty()) {
                marks += "! short";
                for (const std::string& w : s.cpuRenderMs.warnings) {
                    if (std::find(warnings.begin(), warnings.end(), w) == warnings.end()) {
                        warnings.push_back(w);
                    }
                }
            }
            ImGui::TextColored(style::toVec(marks.empty() ? style::faint : style::warning), "%s",
                               marks.empty() ? "-" : marks.c_str());
            if (!s.cpuRenderMs.warnings.empty()) {
                std::string tip;
                for (const std::string& w : s.cpuRenderMs.warnings) {
                    tip += (tip.empty() ? "" : "\n") + w;
                }
                style::tip(tip);
            }
        }
        ImGui::EndTable();
    }
    const Percentiles method;
    style::note("ms, " + method.method +
                "; N = valid samples (missing readings are not 0); GPU: N/A (no "
                "readings). " +
                (warnings.empty() ? std::string() : warnings.front() + "."));
    if (report && !live) {
        std::string notes;
        for (const std::string& n : report->notes) {
            notes += (notes.empty() ? "" : "  |  ") + n;
        }
        style::note(notes);
    }
}
} // namespace michelsonMorley
