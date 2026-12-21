#include "app/gpuReport.hpp"
#include "app/gpuPreview.hpp"

#include "studio/display.hpp"
#include "studio/files.hpp"
#include "studio/performanceLab.hpp"
#include "studio/previewRun.hpp"
#include "view/pictures.hpp"
#include "view/screenTexture.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace michelsonMorley {
namespace {
namespace aether = prkos::aether;
namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

// ---- What is measured
// ---------------------------------------------------------------------------------------

struct Settings {
    std::vector<aether::Profile> profiles;
    aether::GridSize output;
    int cpuFrames = 0, warmUp = 0, gpuFrames = 0, timedFrames = 0;
    std::vector<int> counts;
};
Settings settingsFor(bool quick) {
    using P = aether::Profile;
    if (quick) {
        return {{P::Low, P::Medium}, {640, 360}, 1, 2, 6, 3, {1, 10, 25}};
    }
    return {{P::Low, P::Medium, P::High, P::Ultra}, {1280, 720}, 3, 10, 60, 10, {1, 5, 10, 25, 50, 100}};
}

struct Stat {
    int n = 0;
    double median = 0, p95 = 0, min = 0, max = 0;
};
/// Nearest rank, as the Performance Lab: the sorted value at ceil(p N).
Stat statOf(std::vector<double> values) {
    Stat s;
    if (values.empty()) {
        return s;
    }
    std::sort(values.begin(), values.end());
    const auto rank = [&](double p) {
        const std::size_t r = std::size_t(std::ceil(p * double(values.size())));
        return values[std::clamp<std::size_t>(r, 1, values.size()) - 1];
    };
    s.n = int(values.size());
    s.median = rank(.5);
    s.p95 = rank(.95);
    s.min = values.front();
    s.max = values.back();
    return s;
}
Json statJson(const Stat& s) {
    if (s.n == 0) {
        return nullptr;
    }
    return Json{{"n", s.n}, {"median", s.median}, {"p95", s.p95}, {"min", s.min}, {"max", s.max}};
}

/// The passes in a few groups for the charts, in the frame's order.
const std::vector<std::string>& passGroups() {
    static const std::vector<std::string> groups{
        "uploads", "splats and inputs", "transfer x", "transfer y", "film", "layers", "medium step"};
    return groups;
}
std::string groupOf(const std::string& pass) {
    if (pass == "uploads") {
        return "uploads";
    }
    if (pass == "splats" || pass == "inputs") {
        return "splats and inputs";
    }
    if (pass == "velocity" || pass == "density") {
        return "medium step";
    }
    if (pass.size() > 2 && pass.compare(pass.size() - 2, 2, " x") == 0) {
        return "transfer x";
    }
    if (pass.size() > 2 && pass.compare(pass.size() - 2, 2, " y") == 0) {
        return "transfer y";
    }
    return pass; // film, layers
}

struct Case {
    std::string id, title, scene, profile, kind; ///< kind: "scene" or "series"
    int count = 0;
    std::int64_t step = 0;
    double seconds = 0;
    int particles = 0, sources = 0, instances = 0;
    aether::GridSize output{}, transfer{}, density{}, mediumDensity{};
    std::uint64_t plannedBytes = 0, residentBytes = 0;
    Stat cpuMs, gpuMs, uploadMs, readBackMs, mediumMs;
    std::vector<std::pair<std::string, Stat>> passes; ///< Each pass, in order (the medium's last).
    std::map<std::string, double> groups;             ///< Median ms per pass group.
    std::optional<double> difference;                 ///< Sum |GPU - CPU| over sum |CPU|, RGBA.
    std::string gpuPicture, cpuPicture, diffPicture;
    std::vector<std::string> notes;
    bool gpu = false;
    std::string gpuError;
};

// ---- Pictures --------------------------------------------------------------------------------------------

bool savePng(const fs::path& file, int width, int height, std::vector<std::uint8_t> rgba) {
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, rgba.data(), width * 4);
    if (!surface) {
        return false;
    }
    const bool saved = SDL_SavePNG(surface, file.string().c_str());
    SDL_DestroySurface(surface);
    return saved;
}

/// |GPU - CPU| summed over RGBA per pixel, as a heat picture: 0.05 of HDR (premultiplied) is full.
constexpr double differenceFull = .05;
std::vector<std::uint8_t> differencePicture(const aether::Grid<aether::Paint>& gpu,
                                            const aether::Grid<aether::Paint>& cpu, double& relative) {
    std::vector<std::uint8_t> rgba(gpu.cells.size() * 4, 0);
    double diff = 0, total = 0;
    for (std::size_t k = 0; k < gpu.cells.size(); ++k) {
        const aether::Rgba& a = gpu.cells[k].colour;
        const aether::Rgba& b = cpu.cells[k].colour;
        const double d =
            std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) + std::abs(a.a - b.a);
        diff += d;
        total += std::abs(b.r) + std::abs(b.g) + std::abs(b.b) + std::abs(b.a);
        // One hue, dark to light (yellow), so more is brighter.
        const double v = std::sqrt(std::clamp(d / differenceFull, 0.0, 1.0));
        rgba[4 * k] = std::uint8_t(std::lround(18 + v * (242 - 18)));
        rgba[4 * k + 1] = std::uint8_t(std::lround(18 + v * (166 - 18)));
        rgba[4 * k + 2] = std::uint8_t(std::lround(18 + v * (0 - 18)));
        rgba[4 * k + 3] = 255;
    }
    relative = total > 0 ? diff / total : diff;
    return rgba;
}

// ---- Measuring one case -----------------------------------------------------------------------------------

struct Bench {
    RunCallbacks callbacks;
    const GpuPreview* gpu = nullptr;
    std::vector<EffectText> effects;
    Settings settings;
    fs::path folder;
    bool gpuDead = false; ///< No device: the rest of the cases skip the GPU.
    std::string gpuDeadWhy;
};

/// The busiest of a few moments across the scene: the most particles (half its length when there are none).
std::int64_t busiestStep(PreviewRun& run, const PreviewScene& scene) {
    std::int64_t best = stepOfSeconds(scene.durationSeconds / 2, scene.stepSeconds);
    int most = 0;
    // Effects that start late or build up slowly peak well after the first seconds, so the
    // early moments are followed by twelfths of the whole scene.
    std::vector<double> moments = {.1, .15, .25, .4, .6, 1., 1.5, 2., 3.};
    for (int k = 1; k < 12; ++k) {
        moments.push_back(scene.durationSeconds * k / 12);
    }
    std::sort(moments.begin(), moments.end());
    for (const double seconds : moments) {
        if (seconds >= scene.durationSeconds) {
            break;
        }
        const std::int64_t step = stepOfSeconds(seconds, scene.stepSeconds);
        if (step <= run.step()) {
            continue;
        }
        run.seek(step);
        const int particles = run.lastStepTelemetry().particles;
        if (particles > most) {
            most = particles;
            best = step;
        }
    }
    return best;
}

std::string lastGpuNote(const PreviewFrame& frame) {
    for (auto it = frame.notes.rbegin(); it != frame.notes.rend(); ++it) {
        if (it->find("GPU") != std::string::npos) {
            return *it;
        }
    }
    return "the GPU did not draw the frame";
}

// A deliberately short comparison for shared machines. Keep identical inputs for the first six
// cases, then advance one step per frame at playback resolution. Sleep outside each measured interval.
int comparePlayback(Bench& bench, const std::vector<std::pair<std::string, PreviewScene>>& scenes,
                    const std::string& selected, const GpuRenderer& otherGpu) {
    const bool displayOnly = bool(otherGpu);
    using Clock = std::chrono::steady_clock;
    struct Variant {
        const char* name;
        aether::GridSize limit;
        bool direct, reuse, advance;
        bool resident = false;
    };
    const Variant variants[] = {
        {"low", {}, false, false, false},          {"grid195", {195, 126}, false, false, false},
        {"grid", {128, 84}, false, false, false},  {"grid96", {96, 63}, false, false, false},
        {"direct", {128, 84}, true, false, false}, {"reuse", {128, 84}, true, true, false},
        {"play", {128, 84}, true, true, true},     {"display", {128, 84}, true, true, true, true}};
    constexpr int samples = 3, pauseMs = 250;
    Json rows = Json::array();
    for (const auto& [file, scene] : scenes) {
        if (selected.empty()
                ? (scene.id != "fog-chamber" && scene.id != "crawler-beam" && scene.id != "night-sequence")
                : selected != scene.id) {
            continue;
        }
        const auto scenario = std::make_shared<const RunScenario>(
            makeScenario(scene, bench.effects, {.profile = aether::Profile::Low}));
        PreviewRun run(bench.callbacks);
        run.setScenario(scenario);
        const double seconds = scene.id == "night-sequence" ? 6. : scene.durationSeconds * .5;
        const auto startStep = stepOfSeconds(seconds, scene.stepSeconds);
        run.seek(startStep);
        std::shared_ptr<const PreviewFrame> baseline;
        struct Measurements {
            std::vector<double> gpu, readback, total, display, step, masks, uploads;
            std::shared_ptr<const PreviewFrame> frame;
            DisplayImage image;
            int hits = 0;
        };
        // Use independent simulations, masks and lighting caches. Otherwise the second path
        // could reuse a moving object's masks or light grid from the first render at this step.
        std::unique_ptr<PreviewRun> other;
        if (displayOnly) {
            SDL_Delay(pauseMs);
            RunCallbacks callbacks = bench.callbacks;
            callbacks.gpu = otherGpu;
            other = std::make_unique<PreviewRun>(callbacks);
            other->setScenario(scenario);
            other->seek(startStep);
        }
        const auto settings = std::make_shared<const DisplaySettings>();
        const auto measureOne = [&](PreviewRun& world, const RenderRequest& request, bool advance, int i,
                                    Measurements& m) {
            SDL_Delay(pauseMs);
            const auto begin = Clock::now();
            if (advance && i > 0) {
                world.seek(world.step() + 1);
            }
            m.frame = world.render(request);
            const auto& frame = *m.frame;
            if (!frame.gpu) {
                std::cerr << file << " " << lastGpuNote(frame) << '\n';
                return false;
            }
            const auto drawn = Clock::now();
            if (!request.gpuDisplay) {
                m.image = displayFinal(frame, {});
            }
            const auto end = Clock::now();
            if (request.gpuDisplay && (!frame.gpuPicture || !frame.reference.output.cells.empty())) {
                std::cerr << file << " GPU display unavailable: " << lastGpuNote(frame) << '\n';
                return false;
            }
            if (i > 0) {
                m.hits += int(frame.gpu->lightingReused);
                m.gpu.push_back(frame.gpu->frameMs);
                m.readback.push_back(frame.gpu->readBackMs);
                m.step.push_back(frame.cpu.stepsMs);
                m.masks.push_back(frame.cpu.masksMs);
                m.uploads.push_back(frame.gpu->uploadMs);
                m.display.push_back(std::chrono::duration<double, std::milli>(end - drawn).count());
                m.total.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
            }
            return true;
        };
        Measurements playback, resident;
        std::uint64_t errorSum = 0, channels = 0;
        int maxError = 0;
        for (const Variant& v : variants) {
            if (displayOnly ? !v.advance : v.resident) {
                continue;
            }
            RenderRequest request;
            request.renderer = Renderer::Gpu;
            request.output = v.advance ? aether::GridSize{480, 270} : aether::GridSize{640, 360};
            request.transferLimit = v.limit;
            request.localLights = v.direct;
            request.reuseLighting = v.reuse;
            if (!v.resident) {
                playback = {};
                RenderRequest onDevice = request;
                onDevice.gpuDisplay = settings;
                for (int i = 0; i <= samples; ++i) {
                    // Reverse the order each step so a change in load does not bias a whole series.
                    if (other && i % 2 && !measureOne(*other, onDevice, true, i, resident)) {
                        return 1;
                    }
                    if (!measureOne(run, request, v.advance, i, playback)) {
                        return 1;
                    }
                    if (!other) {
                        continue;
                    }
                    if (i % 2 == 0 && !measureOne(*other, onDevice, true, i, resident)) {
                        return 1;
                    }
                    if (i == 0) {
                        continue;
                    }
                    if (playback.frame->step != resident.frame->step ||
                        playback.frame->gpu->device != resident.frame->gpu->device) {
                        std::cerr << "The two display paths require matching steps and devices\n";
                        return 1;
                    }
                    // Verify pixels only after both intervals have ended.
                    auto& image = resident.image;
                    image.width = request.output.width;
                    image.height = request.output.height;
                    image.rgba = resident.frame->gpuPicture->download();
                    const auto& reference = playback.image.rgba;
                    if (image.rgba.empty() || image.rgba.size() != reference.size()) {
                        std::cerr << "Cannot validate the GPU display: " << SDL_GetError() << '\n';
                        return 1;
                    }
                    for (std::size_t k = 0; k < reference.size(); ++k) {
                        const int delta = std::abs(int(image.rgba[k]) - int(reference[k]));
                        if (k % 4 != 3) {
                            errorSum += std::uint64_t(delta);
                            maxError = std::max(maxError, delta);
                            ++channels;
                        } else if (image.rgba[k] != 255) {
                            std::cerr << "Expected an opaque GPU display\n";
                            return 1;
                        }
                    }
                }
            }
            auto& [gpu, readback, total, display, step, masks, uploads, frame, image, hits] =
                v.resident ? resident : playback;
            if (!baseline) {
                baseline = frame;
            }
            const auto grid = frame->plan.light.map.size;
            const auto& times = *frame->gpu;
            const std::string path = "img/" + fs::path(file).stem().stem().string() + "-" + v.name + ".png";
            if (!savePng(bench.folder / path, image.width, image.height, std::move(image.rgba))) {
                std::cerr << "Cannot save " << path << '\n';
                return 1;
            }
            Json row{{"scene", scene.id},
                     {"mode", v.name},
                     {"lastStep", frame->step},
                     {"particles", frame->renderFrame.particles},
                     {"sources", frame->renderFrame.sources},
                     {"device", times.device},
                     {"output", {request.output.width, request.output.height}},
                     {"lightGrid", {grid.width, grid.height}},
                     {"direct", times.localLights},
                     {"cacheHits", hits},
                     {"residentBytes", times.residentBytes},
                     {"picture", path},
                     {"gpuMs", statOf(gpu).median},
                     {"readBackMs", statOf(readback).median},
                     {"displayMs", statOf(display).median},
                     {"maskMs", statOf(masks).median},
                     {"uploadMs", statOf(uploads).median},
                     {"stepMs", statOf(step).median},
                     {"totalMs", statOf(total).median},
                     {"gpuSamples", gpu},
                     {"totalSamples", total}};
            if (v.resident) {
                row["meanAbsoluteRgb8"] = double(errorSum) / double(channels);
                row["maxAbsoluteRgb8"] = maxError;
                // Isolate the halo at the same step only when it contributes. Keep re-lighting
                // identical for both submissions even if the scene normally reuses a light grid.
                if (std::ranges::any_of(baseline->reference.output.cells,
                                        [](const auto& pixel) { return pixel.bloom != aether::Rgb{}; })) {
                    request.reuseLighting = false;
                    for (bool enabled : {false, true}) {
                        SDL_Delay(pauseMs);
                        request.gpuDisplay =
                            std::make_shared<const DisplaySettings>(DisplaySettings{.bloom = enabled});
                        const auto check = other->render(request);
                        if (!check->gpu || !check->gpuPicture) {
                            std::cerr << file << " cannot isolate bloom\n";
                            return 1;
                        }
                        row[enabled ? "gpuWithBloomMs" : "gpuWithoutBloomMs"] = check->gpu->frameMs;
                    }
                }
            }
            if (!v.advance) {
                double relative = 0;
                differencePicture(frame->reference.output, baseline->reference.output, relative);
                row["relativeRgba"] = relative;
            }
            std::cout << scene.id << " " << v.name << " GPU " << statOf(gpu).median << " ms, image "
                      << statOf(total).median << " ms, cache hits " << hits << std::endl;
            rows.push_back(std::move(row));
        }
    }
    if (rows.empty()) {
        std::cerr << "No matching comparison scene\n";
        return 1;
    }
    const Json report{{"schema", "michelsonMorley.gpuCompare/1"},
                      {"profile", "Low"},
                      {"warmUp", 1},
                      {"samples", samples},
                      {"pauseMs", pauseMs},
                      {"gpuTime", GpuTimes::method},
                      {"results", std::move(rows)}};
    std::ofstream out(bench.folder / "compare.json");
    out << report.dump(2) << '\n';
    out.close();
    return out ? 0 : 1;
}

Case measure(Bench& bench, Case c, const PreviewScene& scene, aether::Profile profile) {
    const Settings& set = bench.settings;
    PreviewRun run(bench.callbacks);
    run.setScenario(
        std::make_shared<const RunScenario>(makeScenario(scene, bench.effects, {.profile = profile})));
    c.profile = aether::profileName(profile);
    c.step = busiestStep(run, scene);
    run.seek(c.step);
    c.seconds = double(c.step) * scene.stepSeconds;
    std::cout << "  " << c.title << " at " << c.profile << ", step " << c.step << std::flush;

    RenderRequest cpuRequest{.output = set.output};
    RenderRequest gpuRequest = cpuRequest;
    gpuRequest.renderer = Renderer::Gpu;
    RenderRequest timedRequest = gpuRequest;
    timedRequest.timePasses = true;
    timedRequest.timeMedium = true;

    // The CPU reference.
    std::vector<double> cpu;
    std::shared_ptr<const PreviewFrame> cpuFrame;
    for (int i = 0; i < set.cpuFrames; ++i) {
        cpuFrame = run.render(cpuRequest);
        cpu.push_back(cpuFrame->cpu.renderMs);
    }
    c.cpuMs = statOf(cpu);
    c.particles = cpuFrame->renderFrame.particles;
    c.sources = cpuFrame->renderFrame.sources;
    c.instances = cpuFrame->renderFrame.instances;
    c.output = cpuFrame->plan.composite.map.size;
    c.transfer = cpuFrame->plan.transferOn ? cpuFrame->plan.light.map.size : aether::GridSize{};
    c.density = cpuFrame->plan.density.map.size;
    c.plannedBytes = cpuFrame->plan.imageBytes + cpuFrame->plan.transferBytes;
    std::cout << ": CPU " << c.cpuMs.median << " ms" << std::flush;

    const DisplaySettings display{};
    {
        const DisplayImage picture = displayFinal(*cpuFrame, display);
        c.cpuPicture = "img/" + c.id + "-cpu.png";
        savePng(bench.folder / c.cpuPicture, picture.width, picture.height, picture.rgba);
    }

    // The GPU: warm-up, whole frames, then pass by pass.
    if (bench.gpuDead) {
        c.gpuError = bench.gpuDeadWhy;
        std::cout << "; GPU skipped\n";
        return c;
    }
    std::shared_ptr<const PreviewFrame> gpuFrame;
    for (int i = 0; i < set.warmUp; ++i) {
        gpuFrame = run.render(gpuRequest);
        if (gpuFrame->renderer != Renderer::Gpu) {
            c.gpuError = lastGpuNote(*gpuFrame);
            if (!bench.gpu->ready()) {
                bench.gpuDead = true;
                bench.gpuDeadWhy = bench.gpu->status();
            }
            std::cout << "; GPU failed: " << c.gpuError << '\n';
            return c;
        }
    }
    std::vector<double> frames, uploads, readBacks;
    for (int i = 0; i < set.gpuFrames; ++i) {
        gpuFrame = run.render(gpuRequest);
        if (!gpuFrame->gpu) {
            c.gpuError = lastGpuNote(*gpuFrame);
            break;
        }
        frames.push_back(gpuFrame->gpu->frameMs);
        uploads.push_back(gpuFrame->gpu->uploadMs);
        readBacks.push_back(gpuFrame->gpu->readBackMs);
    }
    if (frames.empty()) {
        std::cout << "; GPU failed: " << c.gpuError << '\n';
        return c;
    }
    c.gpu = true;
    c.gpuMs = statOf(frames);
    c.uploadMs = statOf(uploads);
    c.readBackMs = statOf(readBacks);
    c.residentBytes = gpuFrame->gpu->residentBytes;
    for (const std::string& note : gpuFrame->notes) {
        if (note.rfind("GPU: ", 0) == 0 && std::find(c.notes.begin(), c.notes.end(), note) == c.notes.end()) {
            c.notes.push_back(note.substr(5));
        }
    }
    {
        const DisplayImage picture = displayFinal(*gpuFrame, display);
        c.gpuPicture = "img/" + c.id + "-gpu.png";
        savePng(bench.folder / c.gpuPicture, picture.width, picture.height, picture.rgba);
        if (gpuFrame->reference.output.size == cpuFrame->reference.output.size) {
            double relative = 0;
            std::vector<std::uint8_t> heat =
                differencePicture(gpuFrame->reference.output, cpuFrame->reference.output, relative);
            c.difference = relative;
            c.diffPicture = "img/" + c.id + "-difference.png";
            savePng(bench.folder / c.diffPicture, gpuFrame->reference.output.size.width,
                    gpuFrame->reference.output.size.height, std::move(heat));
        }
    }

    std::vector<std::string> order;
    std::map<std::string, std::vector<double>> byPass;
    std::vector<double> medium;
    for (int i = 0; i < set.timedFrames; ++i) {
        const std::shared_ptr<const PreviewFrame> f = run.render(timedRequest);
        if (!f->gpu) {
            break;
        }
        for (const std::vector<GpuPassTime>* list : {&f->gpu->passes, &f->gpu->mediumPasses}) {
            for (const GpuPassTime& p : *list) {
                if (!byPass.contains(p.name)) {
                    order.push_back(p.name);
                }
                byPass[p.name].push_back(p.ms);
            }
        }
        if (f->gpu->mediumMs) {
            medium.push_back(*f->gpu->mediumMs);
            c.mediumDensity = f->gpu->mediumDensity;
        }
    }
    c.mediumMs = statOf(medium);
    for (const std::string& name : order) {
        c.passes.push_back({name, statOf(byPass[name])});
        c.groups[groupOf(name)] += c.passes.back().second.median;
    }
    std::cout << ", GPU " << c.gpuMs.median << " ms\n";
    return c;
}

// ---- The page
// ----------------------------------------------------------------------------------------------

std::string esc(const std::string& text) {
    std::string out;
    for (const char ch : text) {
        switch (ch) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += ch;
        }
    }
    return out;
}
std::string num(double value, int decimals = 2) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    return text;
}
std::string ms(const Stat& s, int decimals = 2) {
    return s.n == 0 ? std::string("N/A") : num(s.median, decimals);
}
std::string mib(std::uint64_t bytes) {
    return num(double(bytes) / (1024.0 * 1024.0), 1);
}
std::string sizeText(aether::GridSize size) {
    return size.cells() == 0 ? std::string("off")
                             : std::to_string(size.width) + " &times; " + std::to_string(size.height);
}

/// A round axis end and step for values up to `top`.
std::pair<double, double> niceAxis(double top) {
    top = std::max(top, 1e-3);
    const double raw = top / 4;
    const double power = std::pow(10, std::floor(std::log10(raw)));
    double step = power;
    for (const double m : {1., 2., 2.5, 5., 10.}) {
        if (m * power >= raw) {
            step = m * power;
            break;
        }
    }
    return {std::ceil(top / step) * step, step};
}

struct Bars {
    std::string label;
    std::vector<std::optional<double>> values; ///< One per series; empty: not measured.
};
/// Horizontal bars: grouped (one per series) or stacked (series as segments). Hover: each bar's <title>.
std::string barChart(const std::vector<Bars>& rows, const std::vector<std::string>& series, bool stacked,
                     const std::string& unit, const std::string& caption) {
    const int labelWidth = 230, plotWidth = 560, bar = 12, gap = 2, pad = 12;
    double top = 0;
    for (const Bars& r : rows) {
        double sum = 0;
        for (const auto& v : r.values) {
            if (v) {
                top = std::max(top, *v);
                sum += *v;
            }
        }
        if (stacked) {
            top = std::max(top, sum);
        }
    }
    const std::pair<double, double> axis = niceAxis(top);
    const double end = axis.first, tick = axis.second;
    const int each = stacked ? bar : int(series.size()) * (bar + gap) - gap;
    const int height = int(rows.size()) * (each + pad) + 44; // ticks, then the unit under them
    std::ostringstream svg;
    svg << "<figure class=\"chart\"><figcaption>" << esc(caption) << "</figcaption>";
    if (series.size() > 1) {
        svg << "<div class=\"legend\">";
        for (std::size_t k = 0; k < series.size(); ++k) {
            svg << "<span><i class=\"sw s" << k + 1 << "\"></i>" << esc(series[k]) << "</span>";
        }
        svg << "</div>";
    }
    svg << "<svg viewBox=\"0 0 " << labelWidth + plotWidth + 20 << ' ' << height
        << "\" role=\"img\" aria-label=\"" << esc(caption) << "\">";
    const auto x = [&](double v) { return labelWidth + v / end * plotWidth; };
    for (double t = 0; t <= end + tick / 2; t += tick) {
        svg << "<line class=\"grid\" x1=\"" << x(t) << "\" x2=\"" << x(t) << "\" y1=\"0\" y2=\""
            << height - 38 << "\"/><text class=\"tick\" x=\"" << x(t) << "\" y=\"" << height - 24
            << "\" text-anchor=\"middle\">" << num(t, tick < 1 ? 2 : 0) << "</text>";
    }
    svg << "<text class=\"tick\" x=\"" << labelWidth + plotWidth / 2 << "\" y=\"" << height - 4
        << "\" text-anchor=\"middle\">" << esc(unit) << "</text>";
    int y = 4;
    for (const Bars& r : rows) {
        svg << "<text class=\"label\" x=\"" << labelWidth - 8 << "\" y=\"" << y + each / 2 + 4
            << "\" text-anchor=\"end\">" << esc(r.label) << "</text>";
        double at = 0;
        for (std::size_t k = 0; k < r.values.size(); ++k) {
            const int by = stacked ? y : y + int(k) * (bar + gap);
            if (!r.values[k]) {
                if (!stacked) {
                    svg << "<text class=\"na\" x=\"" << labelWidth + 4 << "\" y=\"" << by + bar - 2 << "\">"
                        << esc(series[k]) << ": N/A</text>";
                }
                continue;
            }
            const double v = *r.values[k];
            const double x0 = stacked ? x(at) : x(0);
            const double w = std::max(1.0, x(stacked ? at + v : v) - x0 - (stacked ? 2 : 0));
            svg << "<rect class=\"s" << k + 1 << "\" x=\"" << x0 << "\" y=\"" << by << "\" width=\"" << w
                << "\" height=\"" << bar << "\" rx=\"2\"><title>" << esc(r.label) << " | " << esc(series[k])
                << ": " << num(v, 3) << ' ' << esc(unit) << "</title></rect>";
            at += v;
        }
        y += each + pad;
    }
    svg << "</svg></figure>";
    return svg.str();
}

/// One measure against the instance count: a line with markers. Hover: each marker's <title>.
std::string lineChart(const std::vector<std::pair<int, double>>& points, const std::string& unit,
                      const std::string& caption) {
    const int left = 56, width = 560, height = 240, plotTop = 24, bottom = 44; // room for both axis titles
    double top = 0;
    int most = 1;
    for (const auto& [n, v] : points) {
        top = std::max(top, v);
        most = std::max(most, n);
    }
    const std::pair<double, double> axis = niceAxis(top);
    const double end = axis.first, tick = axis.second;
    const auto x = [&](double n) { return left + n / most * width; };
    const auto y = [&](double v) { return plotTop + (1 - v / end) * (height - bottom - plotTop); };
    std::ostringstream svg;
    svg << "<figure class=\"chart\"><figcaption>" << esc(caption) << "</figcaption><svg viewBox=\"0 0 "
        << left + width + 30 << ' ' << height << "\" role=\"img\" aria-label=\"" << esc(caption) << "\">";
    for (double t = 0; t <= end + tick / 2; t += tick) {
        svg << "<line class=\"grid\" x1=\"" << left << "\" x2=\"" << left + width << "\" y1=\"" << y(t)
            << "\" y2=\"" << y(t) << "\"/><text class=\"tick\" x=\"" << left - 6 << "\" y=\"" << y(t) + 4
            << "\" text-anchor=\"end\">" << num(t, tick < 1 ? 2 : 0) << "</text>";
    }
    std::string path;
    for (const auto& [n, v] : points) {
        path += (path.empty() ? "M" : " L") + num(x(n), 1) + "," + num(y(v), 1);
        svg << "<text class=\"tick\" x=\"" << x(n) << "\" y=\"" << height - bottom + 16
            << "\" text-anchor=\"middle\">" << n << "</text>";
    }
    svg << "<path class=\"line\" d=\"" << path << "\"/>";
    for (const auto& [n, v] : points) {
        svg << "<circle class=\"dot\" cx=\"" << x(n) << "\" cy=\"" << y(v) << "\" r=\"4\"><title>" << n
            << " instances: " << num(v, 3) << ' ' << esc(unit) << "</title></circle>";
    }
    svg << "<text class=\"tick\" x=\"" << left - 6 << "\" y=\"12\" text-anchor=\"end\">" << esc(unit)
        << "</text><text class=\"tick\" x=\"" << left + width / 2 << "\" y=\"" << height - 4
        << "\" text-anchor=\"middle\">instances</text></svg></figure>";
    return svg.str();
}

const char* pageStyle = R"(
.viz-root{color-scheme:light;--surface-1:#ffffff;--surface-2:#f4f4f2;--text-primary:#191919;
--text-secondary:#666666;--grid:#e4e4e4;--series-1:#257de0;--series-2:#f47230;--series-3:#00b894;
--series-4:#f2a600;--series-5:#ee7fac;--series-6:#008a17;--series-7:#6a4ce2}
@media (prefers-color-scheme:dark){:root:where(:not([data-theme="light"])) .viz-root{color-scheme:dark;
--surface-1:#191919;--surface-2:#222222;--text-primary:#efefef;--text-secondary:#9c9c9c;--grid:#333333;
--series-1:#338ced;--series-2:#e76624;--series-3:#00a888;--series-4:#d28e05;--series-5:#e24d8b;
--series-6:#0aac23;--series-7:#9887ef}}
body{margin:0;background:var(--surface-1);color:var(--text-primary);
font:15px/1.5 system-ui,-apple-system,"Segoe UI",sans-serif}
main{max-width:1180px;margin:0 auto;padding:28px 24px 60px}
h1{font-size:26px;margin:0 0 4px}h2{font-size:19px;margin:36px 0 8px}h3{font-size:16px;margin:20px 0 6px}
.meta,.note,figcaption,.faint{color:var(--text-secondary)}.meta{font-size:13px}
table{border-collapse:collapse;width:100%;font-size:13px;margin:8px 0 16px;font-variant-numeric:tabular-nums}
th,td{padding:4px 8px;border-bottom:1px solid var(--grid);text-align:right;white-space:nowrap}
th:first-child,td:first-child,th.l,td.l{text-align:left}th{color:var(--text-secondary);font-weight:600}
.scroll{overflow-x:auto}.box{background:var(--surface-2);border-radius:8px;padding:12px 16px;margin:12px 0}
.chart{margin:12px 0 20px}.chart svg{width:100%;max-width:820px;height:auto;display:block}
.legend{display:flex;gap:14px;flex-wrap:wrap;font-size:13px;margin:4px 0}
.legend span{display:inline-flex;align-items:center;gap:6px}.sw{width:12px;height:12px;border-radius:3px;display:inline-block}
.grid{stroke:var(--grid);stroke-width:1}.tick{fill:var(--text-secondary);font-size:11px}
.label{fill:var(--text-primary);font-size:12px}.na{fill:var(--text-secondary);font-size:10px}
.line{fill:none;stroke:var(--series-1);stroke-width:2}.dot{fill:var(--series-1);stroke:var(--surface-1);stroke-width:2}
.s1{fill:var(--series-1);background:var(--series-1)}.s2{fill:var(--series-2);background:var(--series-2)}
.s3{fill:var(--series-3);background:var(--series-3)}.s4{fill:var(--series-4);background:var(--series-4)}
.s5{fill:var(--series-5);background:var(--series-5)}.s6{fill:var(--series-6);background:var(--series-6)}
.s7{fill:var(--series-7);background:var(--series-7)}
.pics{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}.pics figure{margin:0}
.pics img{width:100%;height:auto;border-radius:4px;display:block;background:#000}
.pics figcaption{font-size:12px;margin-top:3px}details{margin:8px 0}summary{cursor:pointer;font-weight:600}
code{font-size:13px}
)";

/// The checkout's commit, read from .git without running git ("unknown" outside a checkout).
std::string checkoutCommit(const fs::path& contentRoot) {
    const auto read = [](const fs::path& f) {
        std::ifstream in(f);
        std::string line;
        std::getline(in, line);
        return line;
    };
    fs::path git;
    for (fs::path at = fs::absolute(contentRoot); !at.empty(); at = at.parent_path()) {
        if (fs::exists(at / ".git")) {
            git = at / ".git";
            break;
        }
        if (at == at.root_path()) {
            break;
        }
    }
    if (git.empty()) {
        return "unknown";
    }
    if (fs::is_regular_file(git)) { // a worktree: "gitdir: <path>"
        const std::string line = read(git);
        if (line.rfind("gitdir: ", 0) != 0) {
            return "unknown";
        }
        git = fs::path(line.substr(8));
    }
    fs::path common = git;
    if (fs::exists(git / "commondir")) {
        common = (git / read(git / "commondir")).lexically_normal();
    }
    const std::string head = read(git / "HEAD");
    if (head.rfind("ref: ", 0) != 0) {
        return head.substr(0, 12) + " (detached)";
    }
    const std::string ref = head.substr(5);
    const std::string branch = ref.rfind("refs/heads/", 0) == 0 ? ref.substr(11) : ref;
    for (const fs::path& dir : {git, common}) {
        if (fs::exists(dir / ref)) {
            return read(dir / ref).substr(0, 12) + " (" + branch + ")";
        }
    }
    std::ifstream packed(common / "packed-refs");
    for (std::string line; std::getline(packed, line);) {
        if (line.size() > 41 && line.compare(41, std::string::npos, ref) == 0) {
            return line.substr(0, 12) + " (" + branch + ")";
        }
    }
    return "unknown (" + branch + ")";
}

std::string localTime() {
    SDL_Time now = 0;
    SDL_DateTime t{};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &t, true)) {
        return "unknown time";
    }
    char text[64];
    const int offset = t.utc_offset / 60;
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d (UTC%+03d:%02d)", t.year, t.month, t.day,
                  t.hour, t.minute, offset / 60, std::abs(offset % 60));
    return text;
}

struct Page {
    std::string device, commit, when, mode, command;
    const Settings* settings = nullptr;
    std::vector<Case> scenes, series;
    std::string failure; ///< Why there are no GPU readings at all.
};

std::string caseRow(const Case& c, bool series) {
    std::ostringstream row;
    row << "<tr><td>" << esc(series ? std::to_string(c.count) + " x " + c.scene : c.title)
        << "</td><td class=\"l\">" << esc(c.profile) << "</td><td>" << num(c.seconds, 2) << "</td><td>"
        << c.particles << "</td><td>" << c.sources << "</td><td>" << sizeText(c.transfer) << "</td><td>"
        << ms(c.cpuMs, 1) << "</td><td>" << ms(c.gpuMs) << "</td><td>" << (c.gpu ? num(c.gpuMs.p95) : "N/A")
        << "</td><td>"
        << (c.gpu && c.gpuMs.median > 0 && c.cpuMs.n ? num(c.cpuMs.median / c.gpuMs.median, 0) + "&times;"
                                                     : "N/A")
        << "</td><td>" << ms(c.mediumMs, 3) << "</td><td>" << (c.gpu ? mib(c.residentBytes) : "N/A")
        << "</td><td>" << mib(c.plannedBytes) << "</td><td>"
        << (c.difference ? num(*c.difference * 100, 2) + " %" : "N/A") << "</td></tr>";
    return row.str();
}
const char* caseHead = "<tr><th>case</th><th class=\"l\">profile</th><th>at s</th><th>particles</th>"
                       "<th>sources</th><th>transfer</th><th>CPU ms</th><th>GPU ms</th><th>GPU p95</th>"
                       "<th>CPU / GPU</th><th>medium ms</th><th>GPU holds MiB</th><th>planned MiB</th>"
                       "<th>difference</th></tr>";

std::string caseDetails(const Case& c) {
    std::ostringstream out;
    out << "<details><summary>" << esc(c.title) << " &middot; " << esc(c.profile) << "</summary>";
    if (!c.gpuPicture.empty() || !c.cpuPicture.empty()) {
        out << "<div class=\"pics\">";
        const auto pic = [&](const std::string& file, const std::string& caption) {
            if (file.empty()) {
                out << "<figure><figcaption>" << esc(caption) << ": not drawn</figcaption></figure>";
            } else {
                out << "<figure><a href=\"" << esc(file) << "\"><img loading=\"lazy\" src=\"" << esc(file)
                    << "\" alt=\"" << esc(caption) << "\"></a><figcaption>" << esc(caption)
                    << "</figcaption></figure>";
            }
        };
        pic(c.gpuPicture, "GPU passes");
        pic(c.cpuPicture, "CPU reference");
        pic(c.diffPicture, "|GPU - CPU| over RGBA, black 0, yellow " + num(differenceFull, 2) +
                               " of HDR or more (square root scale)");
        out << "</div>";
    }
    out << "<p class=\"note\">Step " << c.step << " (" << num(c.seconds, 2) << " s), output "
        << sizeText(c.output) << ", transfer " << sizeText(c.transfer) << ", density " << sizeText(c.density)
        << "; the medium's GPU step ran on " << sizeText(c.mediumDensity) << ". " << c.instances
        << " instances, " << c.particles << " particles, " << c.sources << " light sources.</p>";
    if (c.particles == 0) {
        out << "<p class=\"note\">No particles at any of the moments searched (the first seconds and every "
               "twelfth of the scene): its effects make none by themselves, or wait for a start event the "
               "scene does not hold. Its times are those of the scene without particles.</p>";
    }
    if (!c.gpuError.empty()) {
        out << "<p class=\"note\">GPU: " << esc(c.gpuError) << "</p>";
    }
    if (c.gpu) {
        out << "<div class=\"scroll\"><table><tr><th>submission</th><th>median "
               "ms</th><th>p95</th><th>min</th>"
               "<th>max</th><th>n</th></tr>";
        const auto line = [&](const std::string& name, const Stat& s) {
            out << "<tr><td>" << esc(name) << "</td><td>" << num(s.median, 3) << "</td><td>" << num(s.p95, 3)
                << "</td><td>" << num(s.min, 3) << "</td><td>" << num(s.max, 3) << "</td><td>" << s.n
                << "</td></tr>";
        };
        line("whole frame (one submission)", c.gpuMs);
        for (const auto& [name, s] : c.passes) {
            line(name + (name == "velocity" || name == "density" ? " (medium step)" : ""), s);
        }
        if (c.mediumMs.n) {
            line("medium step (one submission)", c.mediumMs);
        }
        out << "</table></div><p class=\"note\">Recording the uploads took " << num(c.uploadMs.median, 2)
            << " ms of CPU time; copying the picture back " << num(c.readBackMs.median, 2)
            << " ms (not part of the frame).</p>";
        for (const std::string& note : c.notes) {
            out << "<p class=\"note\">" << esc(note) << "</p>";
        }
    }
    out << "</details>";
    return out.str();
}

std::string page(const Page& p) {
    const Settings& set = *p.settings;
    std::ostringstream html;
    html << "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" "
            "content=\"width=device-width,initial-scale=1\"><title>Aether on the GPU: "
            "performance</title><style>"
         << pageStyle << "</style></head><body class=\"viz-root\"><main>";
    html << "<h1>Aether on the GPU: performance</h1><p class=\"meta\">" << esc(p.when) << " &middot; "
         << esc(p.device) << "<br>checkout " << esc(p.commit) << " &middot; " << esc(p.mode)
         << " &middot; <code>" << esc(p.command) << "</code></p>";
    if (!p.failure.empty()) {
        html << "<div class=\"box\"><b>No GPU readings.</b> " << esc(p.failure)
             << " Every case below has CPU reference times only.</div>";
    }
    html
        << "<div class=\"box\"><b>How to read it.</b> Each case is one state of a scene (its busiest moment: "
           "the most particles among a few sampled times) drawn twice from the same inputs: by the CPU "
           "reference (<code>renderReference</code>, steady_clock) and by Aether's GPU passes "
           "(<code>prkos::render::AetherGpu</code>). <b>GPU times are fence times</b>: from a submission "
           "until its fence signalled, measured on the CPU. SDL GPU has no timer queries, so this is an "
           "upper "
           "bound of the GPU's work and includes the queue's latency. The whole frame is one submission (its "
           "uploads, every pass, no read-back); the table of each case also has every pass submitted on its "
           "own, which adds a latency per pass, so their sum is above the whole frame. "
        << set.warmUp << " warm-up frames per case are not counted (pipelines are compiled and caches filled "
        << "on first use); then " << set.gpuFrames << " whole frames and " << set.timedFrames
        << " frames pass by pass; " << set.cpuFrames
        << " CPU reference frames. The simulation (particles and the medium) runs on the CPU in every case "
           "and is not in either render time; the medium's step is also run on the GPU from the CPU's state "
           "and timed on its own (on the plan's grid). Pictures go through the preview's display (stand-in "
           "scene, bloom, Reinhard, sRGB) at "
        << sizeText(set.output) << ".</div>";

    // Scenes by profile.
    std::vector<std::string> profiles;
    for (const aether::Profile pr : set.profiles) {
        profiles.push_back(aether::profileName(pr));
    }
    std::vector<std::string> sceneNames;
    for (const Case& c : p.scenes) {
        if (std::find(sceneNames.begin(), sceneNames.end(), c.title) == sceneNames.end()) {
            sceneNames.push_back(c.title);
        }
    }
    const auto find = [&](const std::string& scene, const std::string& profile) -> const Case* {
        for (const Case& c : p.scenes) {
            if (c.title == scene && c.profile == profile) {
                return &c;
            }
        }
        return nullptr;
    };
    std::vector<Bars> gpuRows, cpuRows;
    for (const std::string& scene : sceneNames) {
        Bars g{scene, {}}, c{scene, {}};
        for (const std::string& profile : profiles) {
            const Case* k = find(scene, profile);
            g.values.push_back(k && k->gpu ? std::optional<double>(k->gpuMs.median) : std::nullopt);
            c.values.push_back(k && k->cpuMs.n ? std::optional<double>(k->cpuMs.median) : std::nullopt);
        }
        gpuRows.push_back(std::move(g));
        cpuRows.push_back(std::move(c));
    }
    html << "<h2>Scenes</h2>"
         << barChart(gpuRows, profiles, false, "ms",
                     "GPU: the whole Aether frame, median fence time per profile")
         << barChart(cpuRows, profiles, false, "ms", "CPU reference: median render time per profile");
    std::vector<Bars> passRows;
    for (const Case& c : p.scenes) {
        if (!c.gpu || c.groups.empty()) {
            continue;
        }
        Bars b{c.title + " | " + c.profile, {}};
        for (const std::string& g : passGroups()) {
            const auto it = c.groups.find(g);
            b.values.push_back(it == c.groups.end() ? std::nullopt : std::optional<double>(it->second));
        }
        passRows.push_back(std::move(b));
    }
    if (!passRows.empty()) {
        html << barChart(passRows, passGroups(), true, "ms",
                         "GPU passes, each submitted on its own (median fence time), with the medium's step");
    }
    html << "<div class=\"scroll\"><table>" << caseHead;
    for (const Case& c : p.scenes) {
        html << caseRow(c, false);
    }
    html
        << "</table></div><p class=\"note\">CPU / GPU: how many times faster the GPU's frame is than the CPU "
           "reference's at the same state. Difference: the sum of |GPU - CPU| over the sum of |CPU|, "
           "premultiplied HDR RGBA. GPU holds: the textures and buffers the GPU path made for the plan, as "
           "created (not the driver's allocation); planned: Aether's estimate of its images and the "
           "transfer's levels.</p>";

    // The instance series.
    if (!p.series.empty()) {
        std::vector<std::pair<int, double>> gpu, cpu;
        for (const Case& c : p.series) {
            if (c.gpu) {
                gpu.push_back({c.count, c.gpuMs.median});
            }
            if (c.cpuMs.n) {
                cpu.push_back({c.count, c.cpuMs.median});
            }
        }
        html << "<h2>Instances</h2><p class=\"note\">" << esc(p.series.front().scene) << " at "
             << esc(p.series.front().profile)
             << ": the instances laid out as the Performance Lab does (positions from the layout seed, all "
                "started together), drawn at their busiest moment.</p>";
        if (!gpu.empty()) {
            html << lineChart(gpu, "ms",
                              "GPU: the whole frame against the number of instances (median fence time)");
        }
        html << lineChart(cpu, "ms", "CPU reference: render time against the number of instances (median)");
        html << "<div class=\"scroll\"><table>" << caseHead;
        for (const Case& c : p.series) {
            html << caseRow(c, true);
        }
        html << "</table></div>";
    }

    html << "<h2>Every case</h2><p class=\"note\">Pictures, every pass and what the GPU path left out.</p>";
    for (const Case& c : p.scenes) {
        html << caseDetails(c);
    }
    for (const Case& c : p.series) {
        html << caseDetails(c);
    }
    html << "<h2>Not covered</h2><ul class=\"note\"><li>GPU particles (<code>particleStep.comp</code>): the "
            "particles are simulated on the CPU and drawn by the GPU.</li><li>A medium kept on the GPU from "
            "frame "
            "to frame: the frame reads the CPU medium's density; its GPU step is timed from that state.</li>"
            "<li>Obstacle shapes drawn on the GPU: the scenes give masks.</li><li>The game's own frame: no "
            "game "
            "renderer is connected; these are Aether's frames alone.</li></ul>";
    html << "<p class=\"meta\">Written by <code>michelson-morley --gpu-report</code>. Numbers: "
            "<a href=\"report.json\">report.json</a>.</p></main></body></html>";
    return html.str();
}

Json caseJson(const Case& c) {
    Json passes = Json::array();
    for (const auto& [name, s] : c.passes) {
        passes.push_back({{"name", name}, {"ms", statJson(s)}});
    }
    return Json{{"id", c.id},
                {"case", c.title},
                {"scene", c.scene},
                {"kind", c.kind},
                {"instances", c.count},
                {"profile", c.profile},
                {"step", c.step},
                {"seconds", c.seconds},
                {"particles", c.particles},
                {"sources", c.sources},
                {"output", {c.output.width, c.output.height}},
                {"transfer", {c.transfer.width, c.transfer.height}},
                {"density", {c.density.width, c.density.height}},
                {"mediumGpuDensity", {c.mediumDensity.width, c.mediumDensity.height}},
                {"cpuRenderMs", statJson(c.cpuMs)},
                {"gpuFrameMs", statJson(c.gpuMs)},
                {"gpuUploadRecordMs", statJson(c.uploadMs)},
                {"gpuReadBackMs", statJson(c.readBackMs)},
                {"gpuMediumStepMs", statJson(c.mediumMs)},
                {"gpuPasses", passes},
                {"gpuResidentBytes", c.gpu ? Json(c.residentBytes) : Json(nullptr)},
                {"plannedBytes", c.plannedBytes},
                {"difference", c.difference ? Json(*c.difference) : Json(nullptr)},
                {"gpuError", c.gpuError.empty() ? Json(nullptr) : Json(c.gpuError)},
                {"notes", c.notes},
                {"pictures", {{"gpu", c.gpuPicture}, {"cpu", c.cpuPicture}, {"difference", c.diffPicture}}}};
}

std::vector<EffectText> contentEffects(const fs::path& root, std::vector<std::string>& problems) {
    std::vector<EffectText> effects;
    std::error_code ec;
    std::vector<fs::path> files;
    for (const fs::directory_entry& e : fs::directory_iterator(root / "effects", ec)) {
        if (e.is_regular_file() && e.path().extension() == ".json") {
            files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
        const ReadResult read = readWholeFile(file);
        const Json json = Json::parse(read.bytes, nullptr, false);
        if (!read.ok || json.is_discarded() || !json.contains("id") || !json["id"].is_string()) {
            problems.push_back(file.filename().string() + " is not an effect with an id");
            continue;
        }
        effects.push_back(
            {json["id"].get<std::string>(), read.bytes, 0, "effects/" + file.filename().string()});
    }
    return effects;
}
} // namespace

int runGpuReport(const Options& options) {
    const fs::path folder = fs::absolute(options.gpuReport);
    const fs::path root = normalPath(options.content.empty() ? fs::path(MICHELSON_MORLEY_CONTENT_ROOT)
                                                             : fs::path(options.content));
    std::error_code ec;
    fs::create_directories(folder / "img", ec);
    if (ec) {
        std::cerr << "michelson-morley: cannot make " << folder.string() << ": " << ec.message() << '\n';
        return 1;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "michelson-morley: SDL video is not available (" << SDL_GetError()
                  << "); the GPU report needs a desktop session\n";
        return 77;
    }
    // Everything that holds the GPU device lives in here, so it is released before SDL_Quit.
    const int code = [&] {
        Bench bench;
        bench.settings = settingsFor(options.quick);
        bench.folder = folder;
        view::PictureCache pictures(root);
        const GpuPreview gpu(pictures, fs::path(SDL_GetBasePath()) / "assets" / "shaders" / "aether");
        bench.gpu = &gpu;
        bench.callbacks = {.images = pictures.probe(),
                           .sampler = pictures.sampler(),
                           .contentRoot = root,
                           .gpu = gpu.renderer()};
        std::vector<std::string> problems;
        bench.effects = contentEffects(root, problems);

        std::vector<std::pair<std::string, PreviewScene>> scenes;
        {
            std::vector<fs::path> files;
            for (const fs::directory_entry& e :
                 fs::directory_iterator(root / "michelsonMorley" / "scenes", ec)) {
                if (e.is_regular_file() && e.path().string().ends_with(".scene.json")) {
                    files.push_back(e.path());
                }
            }
            std::sort(files.begin(), files.end());
            for (const fs::path& file : files) {
                const SceneReadResult read = readScene(readWholeFile(file).bytes);
                if (!read.ok()) {
                    problems.push_back(file.filename().string() + " is not a valid scene: left out");
                    continue;
                }
                scenes.push_back({file.filename().string(), read.scene});
            }
        }
        for (const std::string& p : problems) {
            std::cerr << "michelson-morley: " << p << '\n';
        }

        if (options.comparePlayback) {
            GpuRenderer otherGpu;
            if (options.compareDisplay) {
                otherGpu = GpuPreview(pictures, fs::path(SDL_GetBasePath()) / "assets" / "shaders" / "aether")
                               .renderer();
            }
            return comparePlayback(bench, scenes, options.compareScene, otherGpu);
        }
        Page out;
        out.settings = &bench.settings;
        out.commit = checkoutCommit(root);
        out.when = localTime();
        out.mode = options.quick ? "quick (--quick)" : "full";
        out.command =
            "michelson-morley --gpu-report " + options.gpuReport + (options.quick ? " --quick" : "");
        std::cout << "Aether GPU report into " << folder.string() << " (" << out.mode << ")\n";
        for (const auto& [file, scene] : scenes) {
            for (const aether::Profile profile : bench.settings.profiles) {
                Case c;
                c.kind = "scene";
                c.scene = scene.name.empty() ? scene.id : scene.name;
                c.title = c.scene;
                c.id = scene.id + "-" + aether::profileName(profile);
                out.scenes.push_back(measure(bench, std::move(c), scene, profile));
            }
        }
        // The instance series: furnace-burst x N in the neutral scene, laid out as the Performance Lab does.
        const auto neutral = std::find_if(scenes.begin(), scenes.end(),
                                          [](const auto& s) { return s.second.id == "neutral"; });
        const auto furnace = std::find_if(bench.effects.begin(), bench.effects.end(),
                                          [](const EffectText& e) { return e.id == "furnace-burst"; });
        if (neutral != scenes.end() && furnace != bench.effects.end()) {
            SeriesDescription series{
                .label = "furnace-burst x N", .scene = neutral->second, .effect = *furnace};
            series.measuredFrames = 1;
            for (const int count : bench.settings.counts) {
                Case c;
                c.kind = "series";
                c.count = count;
                c.scene = furnace->id + " in " +
                          (neutral->second.name.empty() ? neutral->second.id : neutral->second.name);
                c.title = std::to_string(count) + " x " + furnace->id;
                c.id = "series-" + std::to_string(count);
                out.series.push_back(
                    measure(bench, std::move(c), seriesScene(series, count), aether::Profile::Medium));
            }
        }
        out.device = gpu.ready() ? "GPU: " + gpu.status() : "GPU: none (" + gpu.status() + ")";
        if (!gpu.ready()) {
            out.failure = gpu.status();
        }

        Json json{{"schema", "michelsonMorley.gpuReport/1"},
                  {"written", out.when},
                  {"device", out.device},
                  {"checkout", out.commit},
                  {"mode", out.mode},
                  {"output", {bench.settings.output.width, bench.settings.output.height}},
                  {"frames",
                   {{"cpu", bench.settings.cpuFrames},
                    {"gpuWarmUp", bench.settings.warmUp},
                    {"gpu", bench.settings.gpuFrames},
                    {"gpuPassByPass", bench.settings.timedFrames}}},
                  {"gpuTime", GpuTimes::method},
                  {"cpuTime", "ms, steady_clock, renderReference on this machine"},
                  {"problems", problems}};
        json["scenes"] = Json::array();
        for (const Case& c : out.scenes) {
            json["scenes"].push_back(caseJson(c));
        }
        json["series"] = Json::array();
        for (const Case& c : out.series) {
            json["series"].push_back(caseJson(c));
        }
        const std::string a = writeOwnFile(folder / "report.json", json.dump(2));
        const std::string b = writeOwnFile(folder / "index.html", page(out));
        if (!a.empty() || !b.empty()) {
            std::cerr << "michelson-morley: " << a << b << '\n';
            return 1;
        }
        std::cout << "Written: " << (folder / "index.html").string() << '\n';
        return gpu.ready() ? 0 : 77;
    }();
    SDL_Quit();
    return code;
}
} // namespace michelsonMorley
