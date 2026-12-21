/// @file
/// @brief Performance Lab: an immutable series description, its seeded layout, a head-less runner on the
/// CPU reference, samples, percentiles that never invent a value, partial and cancelled marks, CSV and JSON.
/// @details A series (work order 12.2) is fixed before it runs: scene, effect, quality, the instance counts
/// (1, 5, 10, 25, 50, 100 by default, each limited by Aether's capacities), repetitions, warm-up steps,
/// measured frames, the layout seed and simultaneous or staggered activation. Positions and start times
/// come from the layout seed slot by slot, so a smaller count uses the first slots of a larger one. Every
/// repetition starts an empty world at step 0, runs the warm-up without the effect, then starts the
/// instances (a short explosion is not spent in the warm-up). A control series of 0 instances comes first.
///
/// Samples are per measured frame: CPU step, CPU inputs (masks and the paused frame) and CPU reference
/// render in milliseconds (steady_clock on this machine), the counts of the step (instances, particles,
/// sources, born, thinned, rejected, refused events) and the plan's profile, limit and transfer size. A
/// series whose render asks for the GPU (`RenderRequest::renderer`) and runs with a `GpuRenderer` has the
/// GPU's fence time of the whole frame (`GpuTimes::method`) instead of the CPU render time; the report's
/// device names the adapter. A missing reading stays missing: it is not 0 in any statistic or export.
///
/// Percentiles: the sorted value at rank `ceil(p N)` (1-based); N = 0 gives no value. A short series warns
/// when a percentile is just the maximum. Two series never mix: summaries are per series label and count.
/// The 2.3 ms fog-and-transfer figure is a hypothesis from Aether's plan, an editable target of an
/// experiment and GPU only; it is never compared with CPU times.
///
/// CPU time of the preview is not the game's frame time; the report says so.
///
/// @code
///   using namespace michelsonMorley;
///   auto series = std::make_shared<const SeriesDescription>(SeriesDescription{
///       .label = "furnace x N", .scene = scene, .effect = effect, .quality = {.profile = Profile::Medium}});
///   LabReport report = runSeries(*series, [&](const LabProgress& p) { return !cancelRequested; });
///   for (const SeriesSummary& s : report.summaries) row(s.count, s.cpuStepMs.p95, s.cpuRenderMs.p95);
///   writeText("lab.csv", labCsv(report));
///   writeText("lab.json", labJson(report).dump(2));
/// @endcode
#pragma once
#include "studio/previewRun.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
enum class LabActivation {
    Simultaneous, ///< Every instance starts at the same step: the peak flash.
    Staggered     ///< One after the other, `staggerSeconds` apart.
};

/// @brief A series as fixed before it runs. Hold it as `std::shared_ptr<const SeriesDescription>`.
struct SeriesDescription {
    std::string label = "series";
    PreviewScene scene{}; ///< Its obstacles, lights and fog; its instances are replaced by the layout.
    EffectText effect{};
    QualityChoice quality{};
    std::vector<int> counts{1, 5, 10, 25, 50, 100};
    bool control = true; ///< A first series of 0 instances: the same scene without the effect.
    int repetitions = 3;
    std::int64_t warmUpSteps = 30;
    int measuredFrames = 60;
    std::uint32_t layoutSeed = 1;
    LabActivation activation = LabActivation::Simultaneous;
    double staggerSeconds = .05;
    double spread = .8; ///< Share of the camera's view the positions are drawn from (centred).
    RenderRequest render{.output = {960, 540}};
    int instanceCapacity = 4096; ///< Aether's SystemSettings of the run.
    int particleCapacity = 65536;
};

/// @brief One position and start of the layout.
struct LayoutSlot {
    WorldPoint position{};
    double startSeconds = 0;
};
/// @return The first `count` slots: slot i is the same for every count above i.
std::vector<LayoutSlot> layoutSlots(const SeriesDescription& series, int count);
/// @return The scene of one count: the description's scene with the layout's instances.
PreviewScene seriesScene(const SeriesDescription& series, int count);

/// @brief The counts that will run, limited by capacity, and what was changed.
struct PlannedCounts {
    std::vector<int> counts{}; ///< In order, the control 0 first when asked; duplicates removed.
    std::vector<std::string> notes{};
};
PlannedCounts plannedCounts(const SeriesDescription& series);

/// @brief One measured frame.
struct LabSample {
    std::string series{};
    int count = 0, repetition = 0, frame = 0;
    std::int64_t step = 0;
    std::optional<double> cpuStepMs{}, cpuInputsMs{}, cpuRenderMs{};
    std::optional<double> gpuMs{}; ///< Fence time of the GPU frame, when the GPU drew it.
    int instances = 0, particles = 0, sources = 0;
    int born = 0, thinned = 0, rejected = 0, eventsRefused = 0, capacityOverflows = 0;
    std::string profile{}, limitedBy{};
    prkos::aether::GridSize transfer{};
};

/// @brief Order statistics of one reading. Empty optionals: not available.
struct Percentiles {
    std::size_t count = 0;   ///< Valid samples.
    std::size_t missing = 0; ///< Samples without this reading (not counted as 0).
    std::optional<double> p50{}, p95{}, p99{}, max{}, mean{};
    std::string unit = "ms";
    std::string method = "nearest rank: sorted value at ceil(p N), 1-based";
    std::vector<std::string> warnings{};
};
/// @return The value at rank ceil(p N) of the sorted values; empty for no values. @param p In (0, 1].
std::optional<double> percentile(std::span<const double> sorted, double p);
Percentiles percentiles(std::span<const std::optional<double>> values, std::string unit = "ms");

/// @brief One count of one series.
struct SeriesSummary {
    std::string series{};
    int count = 0;
    int repetitions = 0;
    Percentiles cpuStepMs{}, cpuInputsMs{}, cpuRenderMs{}, gpuMs{};
    Percentiles particles{}, sources{};
    int born = 0, thinned = 0, rejected = 0, eventsRefused = 0, capacityOverflows = 0;
    std::vector<std::string> profiles{}; ///< Actual profiles seen ("medium", or "low (memory)").
    bool profileChanged = false;         ///< The plan ran below what was asked: keep apart.
    bool partial = false;
};
/// @return Summaries per (series, count), in the order the samples first name them.
std::vector<SeriesSummary> summarize(std::span<const LabSample> samples);

/// @brief The 2.3 ms fog-and-transfer hypothesis of Aether's plan (12.1): an editable target, GPU only.
struct FogTransferTarget {
    double totalMs = 2.3;
    double densityMs = .2, inputsMs = .3, rhrcMs = 1.5, upsampleMergeMs = .3;
    static constexpr const char* label = "hypothesis from Aether's plan, a user-editable target of an "
                                         "experiment; GPU only; other 3D lighting, "
                                         "all particles and shadows are not covered";
};
/// @return What can be said about the target with these GPU readings ("N/A: ..." without any).
std::string targetStatus(const FogTransferTarget& target, const Percentiles& gpuMs);

struct LabReport {
    std::string series{};
    std::vector<LabSample> samples{};
    std::vector<SeriesSummary> summaries{};
    PlannedCounts planned{};
    bool partial = false;
    std::string cancelled{};           ///< Where it was stopped, when it was.
    std::optional<int> stoppedCount{}; ///< The instance count it was stopped in, when it was.
    std::vector<std::string> notes{};
    FogTransferTarget target{};
    std::string device = "CPU reference (renderReference) on this machine; GPU: N/A";
    std::string appVersion = "unknown", engineVersion = "unknown";
};
/// @brief Where a run is; return false from the callback to cancel.
struct LabProgress {
    int count = 0, repetition = 0, frame = 0;
    std::size_t done = 0, total = 0; ///< Measured frames.
};
using LabCallback = std::function<bool(const LabProgress&)>;
/// @brief Each measured frame as soon as it is taken (live graphs); called on the run's thread.
using LabSampleCallback = std::function<void(const LabSample&)>;
/// @brief Run a series on this thread (the app runs it on a thread of its own, labRunner.hpp). Cancelling
/// stops the next activation, keeps the samples and marks the report partial.
LabReport runSeries(const SeriesDescription& series, const LabCallback& progress = {},
                    const RunCallbacks& callbacks = {}, const LabSampleCallback& sampled = {});

/// @brief What a cancelled series has left to measure: the count it was stopped in, again from its first
/// repetition (every repetition is a run of its own from step 0, so nothing of the stopped one is reused),
/// and the counts after it. @return Empty when `report` is not partial.
std::optional<SeriesDescription> remainingSeries(const SeriesDescription& series, const LabReport& report);
/// @brief A cancelled report and the report of its `remainingSeries`, as one: the earlier samples of the
/// stopped count are dropped (the rest measured that count again), the summaries are made again, and the
/// marks are the rest's. The notes say that it was continued and where it had been stopped.
LabReport joinReports(const LabReport& earlier, const LabReport& rest);

/// @return The samples as CSV, one row per measured frame; "N/A" where a reading is missing.
std::string labCsv(const LabReport& report);
/// @return The description, summaries, marks and units as JSON (12.2.7).
nlohmann::ordered_json labJson(const LabReport& report, const SeriesDescription* series = nullptr);
} // namespace michelsonMorley
