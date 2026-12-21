#include "studio/compareSession.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
using Json = nlohmann::ordered_json;

namespace {
std::string number(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

Json differenceJson(const ImageDifference& d) {
    Json j{{"comparable", d.comparable}};
    if (!d.comparable) {
        j["reason"] = d.reason;
        return j;
    }
    j["space"] = d.space;
    j["maxAbs"] = d.maxAbs;
    j["meanAbs"] = d.meanAbs;
    j["rms"] = d.rms;
    j["differingPixels"] = d.differing;
    j["pixels"] = d.pixels;
    return j;
}
} // namespace

PreviewRequest jobRequest(const CompareJob& job) {
    PreviewRequest r;
    r.scenario = job.scenario;
    r.targetStep = job.step;
    r.render = true;
    r.view = job.render;
    r.view.gpuDisplay.reset(); // a comparison started during playback still needs linear HDR pixels
    return r;
}

std::vector<CompareJob> presetJobs(const ExperimentPreset& preset, std::int64_t step) {
    std::vector<CompareJob> jobs;
    if (!preset.available) {
        return jobs;
    }
    for (const ExperimentVariant& v : preset.variants) {
        jobs.push_back({.name = v.name,
                        .scenario = std::make_shared<const RunScenario>(v.scenario),
                        .render = v.render,
                        .display = v.display,
                        .step = step,
                        .note = v.note,
                        .exact = v.exact});
    }
    return jobs;
}

CompareJob rerunJob(const CompareSlot& slot, std::string name) {
    return {.name = std::move(name),
            .scenario = slot.scenario,
            .render = slot.render,
            .display = slot.display,
            .step = slot.step,
            .note = "run again from an empty world at step 0 with the slot's own inputs",
            .exact = slot.exact};
}

CompareSlot slotOf(const CompareJob& job, const PreviewResult& result, const CaptureLabels& labels) {
    CompareSlot s;
    s.name = job.name;
    s.scenario = job.scenario;
    s.render = job.render;
    s.display = job.display;
    s.step = job.step;
    s.note = job.note;
    s.exact = job.exact;
    if (result.frame && job.scenario) {
        s.capture = capture(*result.frame, *job.scenario, job.render, job.display, result.applied, labels);
        for (std::string& reason : shownFrameNotes(*result.frame, *job.scenario)) {
            markIncomplete(s.capture, std::move(reason));
        }
        s.shown = result.frame->channelView == aether::View::Final
                      ? s.capture.display
                      : displayChannel(result.frame->channel, result.frame->channelView, {});
    }
    return s;
}

ResultCheck checkResult(const PreviewResult& result, const CompareJob& job) {
    std::string why;
    if (!result.error.empty()) {
        why = "the run failed: " + result.error;
    } else if (!result.frame) {
        why = "nothing was drawn";
    } else if (!result.reachedTarget || result.step != job.step || result.frame->step != job.step) {
        why = "the run stopped at step " + std::to_string(result.step) + ", short of step " +
              std::to_string(job.step);
    } else if (!job.scenario || result.historyKey != job.scenario->historyKey() ||
               result.frame->historyKey != job.scenario->historyKey()) {
        why =
            "the drawn history is not the job's own: the seed, an effect revision or the scene changed while "
            "it was being prepared";
    } else if (result.frame->inspected) {
        why = "Inspect Lighting drew an edited scene over a kept history";
    }
    if (why.empty()) {
        return {};
    }
    // A run counts once it has been made: `attempts` runs are behind this result.
    return {.use = job.attempts < compareAttempts ? ResultUse::Retry : ResultUse::Incomplete,
            .reason = std::move(why)};
}

std::vector<std::string> shownFrameNotes(const PreviewFrame& frame, const RunScenario& scenario) {
    std::vector<std::string> notes;
    if (frame.inspected) {
        notes.push_back(
            "Inspect Lighting: the optical inputs of an edited scene over a kept history; a run of "
            "these inputs replays the history with the edited scene");
    } else if (frame.historyKey != scenario.historyKey()) {
        notes.push_back("the frame's history is not its scenario's (the run kept an older one)");
    }
    return notes;
}

DisplayImage differenceImage(const Capture& a, const Capture& b, DifferenceSpace space, float gain) {
    DisplayImage out;
    out.map = a.map;
    const ImageDifference d = space == DifferenceSpace::LinearHdr ? compareHdr(a, b) : compareDisplay(a, b);
    if (!d.comparable) {
        out.label = "no difference image: " + d.reason;
        return out;
    }
    const int width = a.display.width, height = a.display.height;
    const std::size_t pixels = std::size_t(width) * std::size_t(height);
    std::vector<double> most(pixels, 0);
    for (std::size_t p = 0; p < pixels; ++p) {
        if (space == DifferenceSpace::LinearHdr) {
            const aether::Rgb x = a.hdr.cells[p], y = b.hdr.cells[p];
            most[p] = std::max(
                {std::abs(double(x.r) - y.r), std::abs(double(x.g) - y.g), std::abs(double(x.b) - y.b)});
        } else {
            for (std::size_t c = 0; c < 3; ++c) {
                most[p] = std::max(
                    most[p],
                    std::abs(double(a.display.rgba[p * 4 + c]) - double(b.display.rgba[p * 4 + c])) / 255);
            }
        }
    }
    const bool automatic = !(gain > 0);
    const double g = automatic ? (d.maxAbs > 0 ? 1 / d.maxAbs : 1) : double(gain);
    out.width = width;
    out.height = height;
    out.rgba.resize(pixels * 4);
    for (std::size_t p = 0; p < pixels; ++p) {
        const std::uint8_t v = encodeSrgb(float(std::min(1.0, most[p] * g)));
        out.rgba[p * 4 + 0] = v;
        out.rgba[p * 4 + 1] = v;
        out.rgba[p * 4 + 2] = v;
        out.rgba[p * 4 + 3] = 255;
    }
    out.label = "|A - B|, " + d.space + ", x" + number(g) + " (display scale" +
                (automatic ? ", automatic" : "") + "; not a measurement): " + std::to_string(d.differing) +
                " of " + std::to_string(d.pixels) + " pixels differ, largest " + number(d.maxAbs);
    return out;
}

Json captureDescription(const Capture& c, std::string_view imageFile) {
    const Json& display = c.inputs.json.contains("display") ? c.inputs.json["display"] : Json::object();
    std::string conversion = "sRGB 8-bit after the display conversion";
    if (display.is_object() && !display.empty()) {
        conversion += " (exposure " + number(display.value("exposureEv", 0.0)) + " EV, " +
                      (display.value("bloom", false) ? "bloom " + number(display.value("bloomStrength", 0.0))
                                                     : std::string("no bloom")) +
                      ", tone mapping " + display.value("toneMap", std::string("?")) + ")";
    }
    Json j;
    j["schema"] = "michelson-morley.capture/1";
    j["image"] = Json{{"file", std::string(imageFile)},
                      {"size", std::to_string(c.display.width) + "x" + std::to_string(c.display.height)},
                      {"holds", "the clean display picture: " + conversion + ", without overlays"},
                      {"hdr", "not saved: the PNG holds the display conversion, not linear HDR"}};
    j["inputs"] = c.inputs.json;
    j["complete"] = c.incomplete.empty();
    j["incomplete"] = c.incomplete;
    return j;
}

Json comparisonDescription(const Comparison& comparison, const Capture& a, const Capture& b,
                           std::string_view imageA, std::string_view imageB) {
    Json j;
    j["schema"] = "michelson-morley.comparison/1";
    Json differing = Json::array();
    for (const InputDifference& d : comparison.inputs) {
        differing.push_back({{"field", d.field}, {"a", d.a}, {"b", d.b}, {"logical", d.logical}});
    }
    j["sameLogicalInputs"] = sameLogicalInputs(a.inputs, b.inputs);
    j["differences"] = std::move(differing);
    j["hdr"] = differenceJson(comparison.hdr);
    j["display"] = differenceJson(comparison.display);
    j["complete"] = comparison.complete();
    j["incomplete"] = comparison.incomplete;
    j["a"] = captureDescription(a, imageA);
    j["b"] = captureDescription(b, imageB);
    return j;
}

std::string exportStem(std::string_view stamp, std::string_view label) {
    std::string out;
    for (const char c : std::string(stamp) + "-" + std::string(label)) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
        out.push_back(ok ? c : '-');
    }
    return out;
}

std::vector<std::string> resourcePaths(const RunScenario& scenario) {
    std::set<std::string> paths;
    for (const EffectText& e : scenario.effects) {
        const Json effect = Json::parse(e.text, nullptr, false);
        if (!effect.is_object() || !effect.contains("textures") || !effect["textures"].is_array()) {
            continue;
        }
        for (const Json& t : effect["textures"]) {
            for (const char* key : {"path", "emission"}) {
                if (t.is_object() && t.contains(key) && t[key].is_string()) {
                    paths.insert(t[key].get<std::string>());
                }
            }
        }
    }
    return {paths.begin(), paths.end()};
}
} // namespace michelsonMorley
