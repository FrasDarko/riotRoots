#include "studio/performanceLab.hpp"

#include "studio/hashing.hpp"

#include "prkos/aether/library.hpp"
#include "prkos/aether/quality.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
using Json = nlohmann::ordered_json;

namespace {
Json optionalJson(const std::optional<double>& value) {
    return value ? Json(*value) : Json(nullptr);
}

Json percentilesJson(const Percentiles& p) {
    return Json{{"count", p.count},
                {"missing", p.missing},
                {"p50", optionalJson(p.p50)},
                {"p95", optionalJson(p.p95)},
                {"p99", optionalJson(p.p99)},
                {"max", optionalJson(p.max)},
                {"mean", optionalJson(p.mean)},
                {"unit", p.unit},
                {"method", p.method},
                {"warnings", p.warnings}};
}

std::string csvNumber(const std::optional<double>& value) {
    if (!value) {
        return "N/A";
    }
    char text[32];
    std::snprintf(text, sizeof text, "%.4f", *value);
    return text;
}

std::string csvText(const std::string& text) {
    if (text.find_first_of(",\"\n") == std::string::npos) {
        return text;
    }
    std::string quoted = "\"";
    for (const char c : text) {
        quoted += c == '"' ? std::string("\"\"") : std::string(1, c);
    }
    return quoted + "\"";
}

int sum(const std::array<int, 4>& counts) {
    return counts[0] + counts[1] + counts[2] + counts[3];
}

std::string hex(std::uint64_t value) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(value));
    return text;
}
} // namespace

std::vector<LayoutSlot> layoutSlots(const SeriesDescription& series, int count) {
    std::vector<LayoutSlot> slots;
    const aether::PlaneRect view = aether::visibleRect(sceneView(series.scene.camera));
    const double cx = (view.left + view.right) / 2, cy = (view.top + view.bottom) / 2;
    const double hw = view.width() / 2 * series.spread, hh = view.height() / 2 * series.spread;
    const double start = double(series.warmUpSteps) * series.scene.stepSeconds;
    for (int i = 0; i < count; ++i) {
        const std::uint64_t h = Hasher{}
                                    .add(std::uint64_t(series.layoutSeed))
                                    .add(std::string_view("slot"))
                                    .add(std::uint64_t(i))
                                    .value();
        const double u = double(h & 0xffffffffu) / 4294967296.0, v = double(h >> 32) / 4294967296.0;
        slots.push_back({.position = {cx + (2 * u - 1) * hw, cy + (2 * v - 1) * hh},
                         .startSeconds = start + (series.activation == LabActivation::Staggered
                                                      ? double(i) * series.staggerSeconds
                                                      : 0)});
    }
    return slots;
}

PreviewScene seriesScene(const SeriesDescription& series, int count) {
    PreviewScene scene = series.scene;
    scene.instances.clear();
    std::erase_if(scene.tracks, [](const SceneTrack& t) { return t.target == TrackTarget::Instance; });
    std::erase_if(scene.events, [](const SceneEvent& e) { return e.kind != SceneEventKind::CameraCut; });
    const std::vector<LayoutSlot> slots = layoutSlots(series, count);
    for (int i = 0; i < count; ++i) {
        SceneInstance instance;
        instance.id = "lab-" + std::to_string(i + 1);
        instance.effect = series.effect.id;
        instance.pose.position = slots[std::size_t(i)].position;
        instance.startSeconds = slots[std::size_t(i)].startSeconds;
        scene.instances.push_back(std::move(instance));
    }
    const double last = slots.empty() ? 0 : slots.back().startSeconds;
    scene.durationSeconds =
        std::max(scene.durationSeconds,
                 last + double(series.warmUpSteps + series.measuredFrames + 1) * scene.stepSeconds);
    return scene;
}

PlannedCounts plannedCounts(const SeriesDescription& series) {
    PlannedCounts planned;
    int limit = series.instanceCapacity;
    std::string why = "instanceCapacity " + std::to_string(series.instanceCapacity);
    const aether::ParseResult parsed = aether::parseEffect(series.effect.text, series.effect.source);
    if (!parsed.ok()) {
        planned.notes.push_back("effect " + series.effect.id +
                                " is not readable: its starts will be refused");
    } else if (const int most = parsed.definition->cost.maxParticles; most > 0) {
        if (series.particleCapacity / most < limit) {
            limit = series.particleCapacity / most;
            why = "particleCapacity " + std::to_string(series.particleCapacity) + " / maxParticles " +
                  std::to_string(most) + " of " + series.effect.id;
        }
    }
    if (series.control) {
        planned.counts.push_back(0);
    }
    std::set<int> seen(planned.counts.begin(), planned.counts.end());
    for (const int requested : series.counts) {
        if (requested <= 0) {
            continue;
        }
        const int count = std::min(requested, std::max(limit, 1));
        if (count != requested) {
            planned.notes.push_back(std::to_string(requested) + " instances limited to " +
                                    std::to_string(count) + " by " + why);
        }
        if (seen.insert(count).second) {
            planned.counts.push_back(count);
        }
    }
    return planned;
}

std::optional<double> percentile(std::span<const double> sorted, double p) {
    if (sorted.empty()) {
        return std::nullopt;
    }
    const double n = double(sorted.size());
    const auto rank = std::size_t(std::clamp(std::ceil(p * n - 1e-9), 1.0, n));
    return sorted[rank - 1];
}

Percentiles percentiles(std::span<const std::optional<double>> values, std::string unit) {
    Percentiles p;
    p.unit = std::move(unit);
    std::vector<double> sorted;
    for (const std::optional<double>& v : values) {
        if (v) {
            sorted.push_back(*v);
        } else {
            ++p.missing;
        }
    }
    std::sort(sorted.begin(), sorted.end());
    p.count = sorted.size();
    if (sorted.empty()) {
        p.warnings.push_back("no samples: not available");
        return p;
    }
    p.p50 = percentile(sorted, .5);
    p.p95 = percentile(sorted, .95);
    p.p99 = percentile(sorted, .99);
    p.max = sorted.back();
    double total = 0;
    for (const double v : sorted) {
        total += v;
    }
    p.mean = total / double(sorted.size());
    const std::string n = std::to_string(sorted.size());
    if (sorted.size() < 20) {
        p.warnings.push_back("short series (N = " + n + "): high percentiles have little confidence");
    }
    for (const auto& [name, q] : {std::pair{"P95", .95}, std::pair{"P99", .99}}) {
        if (std::size_t(std::ceil(q * double(sorted.size()) - 1e-9)) >= sorted.size()) {
            p.warnings.push_back(std::string(name) + " is the maximum at N = " + n);
        }
    }
    return p;
}

std::vector<SeriesSummary> summarize(std::span<const LabSample> samples) {
    std::vector<SeriesSummary> summaries;
    std::vector<std::vector<const LabSample*>> groups;
    for (const LabSample& s : samples) {
        auto it = std::find_if(summaries.begin(), summaries.end(), [&](const SeriesSummary& x) {
            return x.series == s.series && x.count == s.count;
        });
        if (it == summaries.end()) {
            summaries.push_back({.series = s.series, .count = s.count});
            groups.emplace_back();
            it = summaries.end() - 1;
        }
        groups[std::size_t(it - summaries.begin())].push_back(&s);
    }
    for (std::size_t g = 0; g < summaries.size(); ++g) {
        SeriesSummary& summary = summaries[g];
        std::vector<std::optional<double>> step, inputs, render, gpu, particles, sources;
        std::set<int> repetitions;
        for (const LabSample* s : groups[g]) {
            step.push_back(s->cpuStepMs);
            inputs.push_back(s->cpuInputsMs);
            render.push_back(s->cpuRenderMs);
            gpu.push_back(s->gpuMs);
            particles.push_back(double(s->particles));
            sources.push_back(double(s->sources));
            repetitions.insert(s->repetition);
            summary.born += s->born;
            summary.thinned += s->thinned;
            summary.rejected += s->rejected;
            summary.eventsRefused += s->eventsRefused;
            summary.capacityOverflows += s->capacityOverflows;
            const std::string profile =
                s->limitedBy.empty() ? s->profile : s->profile + " (" + s->limitedBy + ")";
            if (std::find(summary.profiles.begin(), summary.profiles.end(), profile) ==
                summary.profiles.end()) {
                summary.profiles.push_back(profile);
            }
            summary.profileChanged = summary.profileChanged || !s->limitedBy.empty();
        }
        summary.repetitions = int(repetitions.size());
        summary.cpuStepMs = percentiles(step);
        summary.cpuInputsMs = percentiles(inputs);
        summary.cpuRenderMs = percentiles(render);
        summary.gpuMs = percentiles(gpu);
        summary.particles = percentiles(particles, "particles");
        summary.sources = percentiles(sources, "sources");
    }
    return summaries;
}

std::string targetStatus(const FogTransferTarget& target, const Percentiles& gpuMs) {
    char text[200];
    if (gpuMs.count == 0 || !gpuMs.p95) {
        std::snprintf(
            text, sizeof text,
            "N/A: no GPU timings (the series was drawn by the CPU reference); the %.2f ms hypothesis is "
            "not tested",
            target.totalMs);
        return text;
    }
    std::snprintf(text, sizeof text,
                  "GPU P95 %.3f ms (the whole Aether frame, fence time) against the %.2f ms target for fog "
                  "and transfer (a hypothesis): %s",
                  *gpuMs.p95, target.totalMs, *gpuMs.p95 <= target.totalMs ? "within" : "above");
    return text;
}

LabReport runSeries(const SeriesDescription& series, const LabCallback& progress,
                    const RunCallbacks& callbacks, const LabSampleCallback& sampled) {
    LabReport report;
    report.series = series.label;
    report.planned = plannedCounts(series);
    report.notes = report.planned.notes;
    report.notes.push_back("CPU times of the preview's reference renderer: not the game's frame time");
    const std::size_t total = report.planned.counts.size() * std::size_t(std::max(series.repetitions, 0)) *
                              std::size_t(std::max(series.measuredFrames, 0));
    std::size_t done = 0;
    int stoppedAt = -1;
    for (const int count : report.planned.counts) {
        const auto scenario = std::make_shared<const RunScenario>(
            makeScenario(seriesScene(series, count), {series.effect}, series.quality));
        for (int repetition = 0; repetition < series.repetitions && stoppedAt < 0; ++repetition) {
            PreviewRun run(callbacks);
            run.setScenario(scenario);
            run.seek(series.warmUpSteps); // warm-up: the path without the effect
            run.render(series.render);    // warms the render path; not measured
            for (int f = 0; f < series.measuredFrames; ++f) {
                if (progress && !progress({.count = count,
                                           .repetition = repetition,
                                           .frame = f,
                                           .done = done,
                                           .total = total})) {
                    stoppedAt = count;
                    report.stoppedCount = count;
                    report.cancelled = "cancelled at " + std::to_string(count) + " instances, repetition " +
                                       std::to_string(repetition + 1) + ", frame " + std::to_string(f + 1);
                    break;
                }
                const SeekOutcome outcome = run.seek(run.step() + 1);
                const std::shared_ptr<const PreviewFrame> frame = run.render(series.render);
                const aether::SimulationTelemetry& stepped = run.lastStepTelemetry();
                LabSample s;
                s.series = series.label;
                s.count = count;
                s.repetition = repetition;
                s.frame = f;
                s.step = run.step();
                if (outcome.steps == 1) {
                    s.cpuStepMs = outcome.cpuMs;
                }
                s.cpuInputsMs = frame->cpu.masksMs + frame->cpu.frameMs;
                if (frame->renderer == Renderer::Gpu && frame->gpu) {
                    s.gpuMs = frame->gpu->frameMs;
                    if (report.device.rfind("GPU", 0) != 0) {
                        report.device = "GPU: " + frame->gpu->device + "; " + GpuTimes::method;
                    }
                } else {
                    s.cpuRenderMs = frame->cpu.renderMs;
                    if (series.render.renderer == Renderer::Gpu && report.notes.empty()) {
                        report.notes.push_back("asked for the GPU, drawn by the CPU reference: " +
                                               (frame->notes.empty() ? std::string("no reason given")
                                                                     : frame->notes.back()));
                    }
                }
                s.instances = frame->renderFrame.instances;
                s.particles = frame->renderFrame.particles;
                s.sources = frame->renderFrame.sources;
                s.born = sum(stepped.born);
                s.thinned = sum(stepped.thinned);
                s.rejected = sum(stepped.rejected);
                s.eventsRefused = stepped.eventsRefused;
                s.capacityOverflows = stepped.capacityOverflows;
                s.profile = aether::profileName(frame->plan.profile);
                s.limitedBy = frame->plan.limitedBy;
                s.transfer = frame->plan.transferOn ? frame->plan.light.map.size : aether::GridSize{};
                if (sampled) {
                    sampled(s);
                }
                report.samples.push_back(std::move(s));
                ++done;
            }
        }
        if (stoppedAt >= 0) {
            break;
        }
    }
    report.summaries = summarize(report.samples);
    if (stoppedAt >= 0) {
        report.partial = true;
        std::vector<std::string> missing;
        for (const int count : report.planned.counts) {
            if (count > stoppedAt) {
                missing.push_back(std::to_string(count));
            }
        }
        for (SeriesSummary& s : report.summaries) {
            s.partial = s.partial || s.count == stoppedAt;
        }
        if (!missing.empty()) {
            std::string list;
            for (const std::string& m : missing) {
                list += (list.empty() ? "" : ", ") + m;
            }
            report.notes.push_back("not measured: " + list + " instances");
        }
    }
    for (const SeriesSummary& s : report.summaries) {
        if (s.capacityOverflows > 0) {
            report.notes.push_back(std::to_string(s.count) + " instances: a capacity was full " +
                                   std::to_string(s.capacityOverflows) + " times (" +
                                   std::to_string(s.rejected) + " births refused)");
        }
        if (s.profileChanged) {
            report.notes.push_back(std::to_string(s.count) +
                                   " instances ran below the requested profile: kept apart from the others");
        }
    }
    return report;
}

std::optional<SeriesDescription> remainingSeries(const SeriesDescription& series, const LabReport& report) {
    if (!report.partial || !report.stoppedCount) {
        return std::nullopt;
    }
    const int stopped = *report.stoppedCount;
    SeriesDescription rest = series;
    rest.control = stopped == 0;
    rest.counts.clear();
    bool reached = false;
    for (const int count : report.planned.counts) {
        reached = reached || count == stopped;
        if (reached && count > 0) {
            rest.counts.push_back(count);
        }
    }
    return rest;
}

LabReport joinReports(const LabReport& earlier, const LabReport& rest) {
    LabReport joined = rest;
    joined.samples.clear();
    for (const LabSample& s : earlier.samples) {
        if (!earlier.stoppedCount || s.count != *earlier.stoppedCount) {
            joined.samples.push_back(s);
        }
    }
    joined.samples.insert(joined.samples.end(), rest.samples.begin(), rest.samples.end());
    joined.summaries = summarize(joined.samples);
    for (SeriesSummary& s : joined.summaries) {
        s.partial = rest.stoppedCount && s.count == *rest.stoppedCount;
    }
    joined.planned = earlier.planned;
    joined.notes.clear();
    const auto add = [&](const std::string& note) {
        if (note.rfind("not measured:", 0) != 0 &&
            std::find(joined.notes.begin(), joined.notes.end(), note) == joined.notes.end()) {
            joined.notes.push_back(note);
        }
    };
    for (const std::string& note : earlier.notes) {
        add(note);
    }
    joined.notes.push_back("continued after it was " + earlier.cancelled + ": that count was measured again " +
                           "from its first repetition");
    for (const std::string& note : rest.notes) {
        if (note.rfind("not measured:", 0) == 0) {
            joined.notes.push_back(note);
        } else {
            add(note);
        }
    }
    return joined;
}

std::string labCsv(const LabReport& report) {
    std::string csv =
        "series,count,repetition,frame,step,cpuStepMs,cpuInputsMs,cpuRenderMs,gpuMs,instances,"
        "particles,sources,born,thinned,rejected,eventsRefused,capacityOverflows,profile,limitedBy,"
        "transfer\n";
    for (const LabSample& s : report.samples) {
        csv +=
            csvText(s.series) + "," + std::to_string(s.count) + "," + std::to_string(s.repetition) + "," +
            std::to_string(s.frame) + "," + std::to_string(s.step) + "," + csvNumber(s.cpuStepMs) + "," +
            csvNumber(s.cpuInputsMs) + "," + csvNumber(s.cpuRenderMs) + "," + csvNumber(s.gpuMs) + "," +
            std::to_string(s.instances) + "," + std::to_string(s.particles) + "," +
            std::to_string(s.sources) + "," + std::to_string(s.born) + "," + std::to_string(s.thinned) + "," +
            std::to_string(s.rejected) + "," + std::to_string(s.eventsRefused) + "," +
            std::to_string(s.capacityOverflows) + "," + csvText(s.profile) + "," + csvText(s.limitedBy) +
            "," +
            (s.transfer.cells() ? std::to_string(s.transfer.width) + "x" + std::to_string(s.transfer.height)
                                : std::string("off")) +
            "\n";
    }
    return csv;
}

Json labJson(const LabReport& report, const SeriesDescription* series) {
    Json j;
    j["schema"] = "michelson-morley.lab/1";
    j["series"] = report.series;
    if (series) {
        j["description"] = Json{
            {"scene", series->scene.id},
            {"effect", series->effect.id},
            {"effectRevision",
             hex(series->effect.revision != 0 ? series->effect.revision : contentHash(series->effect.text))},
            {"profile", aether::profileName(series->quality.profile)},
            {"qualityStep", series->quality.step},
            {"transfer", series->quality.transfer},
            {"memoryBytes", series->quality.memoryBytes ? Json(*series->quality.memoryBytes) : Json(nullptr)},
            {"counts", series->counts},
            {"control", series->control},
            {"repetitions", series->repetitions},
            {"warmUpSteps", series->warmUpSteps},
            {"measuredFrames", series->measuredFrames},
            {"layoutSeed", series->layoutSeed},
            {"activation", series->activation == LabActivation::Staggered ? "staggered" : "simultaneous"},
            {"staggerSeconds", series->staggerSeconds},
            {"stepSeconds", series->scene.stepSeconds},
            {"output", std::to_string(series->render.output.width) + "x" +
                           std::to_string(series->render.output.height)}};
    }
    j["plannedCounts"] = report.planned.counts;
    j["device"] = report.device;
    j["appVersion"] = report.appVersion;
    j["engineVersion"] = report.engineVersion;
    j["fpsLimit"] = "none: head-less frames run back to back";
    j["vsync"] = "not applicable";
    j["units"] = Json{{"cpuStepMs", "ms, steady_clock, one fixed step of the CPU simulation"},
                      {"cpuInputsMs", "ms, steady_clock, masks and the paused frame"},
                      {"cpuRenderMs", "ms, steady_clock, renderReference (CPU)"},
                      {"gpuMs", report.device.rfind("GPU", 0) == 0
                                    ? std::string("ms, ") + GpuTimes::method + ", the whole Aether frame"
                                    : std::string("N/A: drawn by the CPU reference")}};
    j["samples"] = report.samples.size();
    j["droppedSamples"] = 0;
    j["droppedReasons"] = Json::array();
    j["partial"] = report.partial;
    j["cancelled"] = report.cancelled.empty() ? Json(nullptr) : Json(report.cancelled);
    j["notes"] = report.notes;
    Json summaries = Json::array();
    for (const SeriesSummary& s : report.summaries) {
        summaries.push_back({{"series", s.series},
                             {"count", s.count},
                             {"repetitions", s.repetitions},
                             {"cpuStepMs", percentilesJson(s.cpuStepMs)},
                             {"cpuInputsMs", percentilesJson(s.cpuInputsMs)},
                             {"cpuRenderMs", percentilesJson(s.cpuRenderMs)},
                             {"gpuMs", percentilesJson(s.gpuMs)},
                             {"particles", percentilesJson(s.particles)},
                             {"sources", percentilesJson(s.sources)},
                             {"born", s.born},
                             {"thinned", s.thinned},
                             {"rejected", s.rejected},
                             {"eventsRefused", s.eventsRefused},
                             {"capacityOverflows", s.capacityOverflows},
                             {"profiles", s.profiles},
                             {"profileChanged", s.profileChanged},
                             {"partial", s.partial}});
    }
    j["summaries"] = std::move(summaries);
    Percentiles gpu;
    for (const SeriesSummary& s : report.summaries) {
        if (s.gpuMs.count > gpu.count) {
            gpu = s.gpuMs;
        }
    }
    j["target"] = Json{{"label", FogTransferTarget::label},
                       {"totalMs", report.target.totalMs},
                       {"densityMs", report.target.densityMs},
                       {"inputsMs", report.target.inputsMs},
                       {"rhrcMs", report.target.rhrcMs},
                       {"upsampleMergeMs", report.target.upsampleMergeMs},
                       {"status", targetStatus(report.target, gpu)}};
    return j;
}
} // namespace michelsonMorley
