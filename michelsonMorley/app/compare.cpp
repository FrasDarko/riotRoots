#include "app/compare.hpp"

#include "app/workbench.hpp"
#include "studio/files.hpp"

#include <chrono>
#include <ctime>
#include <system_error>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
std::string timeStamp() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y%m%d-%H%M%S", &local);
    return text;
}

ContentHash revisionOf(const EffectText& e) {
    return e.revision != 0 ? e.revision : contentHash(e.text);
}
} // namespace

CompareBench::CompareBench(SDL_Renderer* renderer)
    : texA(std::make_unique<view::ScreenTexture>(renderer)),
      texB(std::make_unique<view::ScreenTexture>(renderer)),
      texDiff(std::make_unique<view::ScreenTexture>(renderer)) {}

CaptureLabels CompareBench::labels(Workbench& bench, const RunScenario& scenario, std::string label,
                                   const PreviewFrame& frame) const {
    CaptureLabels l;
    l.label = std::move(label);
    if (frame.gpu) {
        l.device = "GPU: " + frame.gpu->device + " (Aether's GPU passes)";
    }
    l.appVersion = bench.setup().appVersion;
    l.engineVersion = bench.setup().runtimeVersion;
    for (const std::string& path : resourcePaths(scenario)) {
        if (const auto stored = bench.pictures().stored(path)) {
            l.resources.emplace_back(path, stored->hash);
        }
    }
    return l;
}

CompareSlot CompareBench::shownSlot(Workbench& bench, std::string name) const {
    const Preview& p = bench.preview();
    const PreviewResult& r = *p.result();
    const PreviewRequest& q = p.submittedRequest();
    CompareSlot s;
    s.name = name;
    s.scenario = q.scenario;
    s.render = q.view;
    s.render.picture.reset(); // paused: the scenario's own quality drew it
    s.display = p.display;
    s.step = r.step;
    s.capture = capture(*r.frame, *q.scenario, q.view, p.display, r.applied,
                        labels(bench, *q.scenario, name, *r.frame));
    for (std::string& reason : shownFrameNotes(*r.frame, *q.scenario)) {
        markIncomplete(s.capture, std::move(reason));
    }
    s.shown = p.picture();
    return s;
}

void CompareBench::changed() {
    ++serial;
    compared.reset();
    if (slotA && slotB) {
        compared = compare(slotA->capture, slotB->capture);
    }
}

std::string CompareBench::pinA(Workbench& bench) {
    const Preview& p = bench.preview();
    if (running()) {
        return "a comparison is running";
    }
    if (p.clock().playing()) {
        return "pause first: A is one paused frame";
    }
    if (!p.settled() || !p.result() || !p.result()->frame || !p.submittedRequest().scenario) {
        return "wait for the picture of this step (it is being updated)";
    }
    slotA = shownSlot(bench, "A");
    again = {};
    bKey = 0; // B is captured again against this A
    changed();
    return {};
}

void CompareBench::clearA() {
    slotA.reset();
    again = {};
    changed();
}

void CompareBench::chooseA(std::size_t run) {
    if (run < ran.size()) {
        slotA = ran[run];
        changed();
    }
}

void CompareBench::chooseB(std::size_t run) {
    if (run < ran.size()) {
        slotB = ran[run];
        followCurrent = false;
        changed();
    }
}

void CompareBench::followPreview() {
    followCurrent = true;
    bKey = 0;
}

void CompareBench::swap() {
    if (slotA && slotB) {
        std::swap(slotA, slotB);
        followCurrent = false;
        changed();
    }
}

std::vector<ExperimentPreset> CompareBench::presets(const Workbench& bench) const {
    const Preview& p = bench.preview();
    const bool fromA = slotA && slotA->scenario;
    if (!fromA && !p.submittedRequest().scenario) {
        return {};
    }
    // Built from a copy in one go (a default RunScenario trips GCC's maybe-uninitialized on its Json extras).
    ExperimentBase base{.scenario = fromA ? *slotA->scenario : *p.submittedRequest().scenario,
                        .render = fromA ? slotA->render : p.submittedRequest().view,
                        .display = fromA ? slotA->display : p.display};
    const std::int64_t step = fromA ? slotA->step : p.clock().step();
    base.render.picture.reset();
    ExperimentSubjects subjects;
    subjects.changeStep = std::max<std::int64_t>(0, step - 3);
    // "What did the tool change?": A's revision of an effect against the preview's newer one.
    if (slotA && slotA->scenario && p.submittedRequest().scenario) {
        for (const EffectText& was : slotA->scenario->effects) {
            for (const EffectText& now : p.submittedRequest().scenario->effects) {
                if (!subjects.revisionA && was.id == now.id && revisionOf(was) != revisionOf(now)) {
                    subjects.revisionA = was;
                    subjects.revisionB = now;
                }
            }
        }
    }
    return experimentPresets(base, subjects);
}

std::string CompareBench::start(Workbench& bench, std::vector<CompareJob> jobs, std::string what, int a,
                                int b, bool rerunOfA) {
    if (running()) {
        return "a comparison is running";
    }
    if (jobs.empty()) {
        return "nothing to run";
    }
    Preview& p = bench.preview();
    saved = {};
    for (const auto& workspace : bench.workspaces()) {
        saved.selections[workspace->name()] = bench.selection(workspace->name()).items;
    }
    saved.playing = p.clock().playing();
    saved.step = p.clock().step();
    saved.inspecting = p.inspecting();
    p.clock().pause();
    queue.assign(jobs.begin(), jobs.end());
    total = queue.size();
    finished.clear();
    title = std::move(what);
    pickA = a;
    pickB = b;
    rerunning = rerunOfA;
    applyLock(bench);
    submitFront(bench);
    return {};
}

void CompareBench::submitFront(Workbench& bench) {
    CompareJob& job = queue.front();
    ++job.attempts;
    bench.preview().runAside(jobRequest(job));
    progress = title + ": " + job.name + " (" + std::to_string(total - queue.size() + 1) + " of " +
               std::to_string(total) + (job.attempts > 1 ? ", again" : "") + ")";
}

std::string CompareBench::runPreset(Workbench& bench, const std::string& id) {
    for (const ExperimentPreset& preset : presets(bench)) {
        if (preset.id != id) {
            continue;
        }
        if (!preset.available) {
            return preset.unavailable;
        }
        const std::int64_t step = slotA ? slotA->step : bench.preview().clock().step();
        const bool rhrc = id == "rhrc-contribution"; // A ambient fog, B the final composition
        return start(bench, presetJobs(preset, step), preset.question, rhrc ? 1 : 0, rhrc ? 3 : 1, false);
    }
    return "no preset '" + id + "'";
}

std::string CompareBench::runFogModes(Workbench& bench) {
    const Preview& p = bench.preview();
    if (!p.submittedRequest().scenario) {
        return "nothing is previewed yet";
    }
    CompareJob base{.name = "",
                    .scenario = p.submittedRequest().scenario,
                    .render = p.submittedRequest().view,
                    .display = p.display,
                    .step = p.clock().step()};
    base.render.picture.reset();
    base.render.channel = aether::View::Final;
    std::vector<CompareJob> jobs;
    for (const auto& [name, fog] : {std::pair{"ambient fog (R-HRC off)", aether::FogMode::Ambient},
                                    std::pair{"R-HRC (light transfer)", aether::FogMode::Transfer},
                                    std::pair{"no medium", aether::FogMode::None}}) {
        CompareJob job = base;
        job.name = name;
        job.render.fog = fog;
        jobs.push_back(std::move(job));
    }
    return start(bench, std::move(jobs), "Ambient fog against R-HRC", 0, 1, false);
}

std::string CompareBench::rerunA(Workbench& bench) {
    if (!slotA) {
        return "pin A first";
    }
    return start(bench, {rerunJob(*slotA, "A again")}, "Re-run A", -1, -1, true);
}

void CompareBench::restore(Workbench& bench) {
    Preview& p = bench.preview();
    p.endAside();
    for (const auto& [name, items] : saved.selections) {
        bench.selection(name).items = items;
    }
    if (p.clock().step() != saved.step) {
        p.clock().seekStep(saved.step);
    }
    if (saved.playing) {
        p.clock().play();
    }
    if (saved.inspecting) {
        bench.note(
            "Inspect Lighting ended: the comparison's runs replaced the kept state, so the history replays "
            "with the edited scene");
    }
    applyLock(bench);
}

void CompareBench::finish(Workbench& bench) {
    ran = std::move(finished);
    finished.clear();
    restore(bench);
    if (rerunning) {
        if (slotA && !ran.empty()) {
            again.done = true;
            again.matches = rerunMatches(slotA->capture, ran.back().capture);
            again.inputs = differences(slotA->capture.inputs, ran.back().capture.inputs);
            again.hdr = compareHdr(slotA->capture, ran.back().capture, 0);
        }
        progress =
            title + ": " + (again.matches ? "the same logical inputs and the same linear image" : "differs");
    } else {
        if (pickA >= 0 && std::size_t(pickA) < ran.size()) {
            slotA = ran[std::size_t(pickA)];
        }
        if (pickB >= 0 && std::size_t(pickB) < ran.size()) {
            slotB = ran[std::size_t(pickB)];
            followCurrent = false;
        }
        progress = title + ": " + std::to_string(ran.size()) + " of " + std::to_string(total) + " captured";
    }
    changed();
}

void CompareBench::cancel(Workbench& bench) {
    if (!running()) {
        return;
    }
    queue.clear();
    finished.clear();
    restore(bench);
    progress = title + ": cancelled";
}

void CompareBench::applyLock(Workbench& bench) {
    const bool want = userLock || !queue.empty();
    if (want && !lockHeld && !bench.store().applyLocked()) {
        bench.store().setApplyLocked(true);
        lockHeld = true;
    } else if (!want && lockHeld) {
        bench.store().setApplyLocked(false); // only the lock this object took
        lockHeld = false;
    }
}

void CompareBench::setLocked(Workbench& bench, bool on) {
    userLock = on;
    applyLock(bench);
}

std::vector<std::string> CompareBench::waiting(const Workbench& bench) const {
    std::vector<std::string> names;
    for (const DocumentId id : bench.store().documents()) {
        if (const Document* d = bench.store().find(id); d && d->prepared()) {
            names.push_back(d->relativePath().empty() ? d->stableId() : d->relativePath());
        }
    }
    return names;
}

std::filesystem::path CompareBench::exportCaptures(Workbench& bench, std::string* error) {
    if (!slotA) {
        *error = "pin A first";
        return {};
    }
    const std::filesystem::path folder = bench.setup().localFolder / "captures";
    std::error_code made;
    std::filesystem::create_directories(folder, made);
    const std::string stamp = timeStamp();
    std::filesystem::path last;
    auto write = [&](const CompareSlot& slot, const std::string& label) -> std::string {
        const std::string stem = exportStem(stamp, label);
        const DisplayImage& picture = slot.capture.display;
        if (std::string e =
                view::saveImage(picture.width, picture.height, picture.rgba, folder / (stem + ".png"));
            !e.empty()) {
            return e;
        }
        last = folder / (stem + ".json");
        return writeOwnFile(last, captureDescription(slot.capture, stem + ".png").dump(2) + "\n");
    };
    if (std::string e = write(*slotA, "A"); !e.empty()) {
        *error = e;
        return {};
    }
    if (slotB) {
        if (std::string e = write(*slotB, "B"); !e.empty()) {
            *error = e;
            return {};
        }
    }
    if (slotA && slotB && compared) {
        last = folder / (exportStem(stamp, "comparison") + ".json");
        const Json description =
            comparisonDescription(*compared, slotA->capture, slotB->capture, exportStem(stamp, "A") + ".png",
                                  exportStem(stamp, "B") + ".png");
        if (std::string e = writeOwnFile(last, description.dump(2) + "\n"); !e.empty()) {
            *error = e;
            return {};
        }
    }
    return last;
}

void CompareBench::update(Workbench& bench) {
    Preview& p = bench.preview();
    if (!queue.empty()) {
        if (const std::shared_ptr<const PreviewResult>& r = p.asideResult()) {
            CompareJob& job = queue.front();
            const ResultCheck check = checkResult(*r, job);
            if (check.use == ResultUse::Retry) {
                bench.note("Comparison: " + job.name + ": " + check.reason +
                               "; running it again with its own inputs",
                           Message::Level::Warning);
                submitFront(bench);
                return;
            }
            if (r->frame) {
                CompareSlot s = slotOf(job, *r, labels(bench, *job.scenario, job.name, *r->frame));
                if (check.use == ResultUse::Incomplete) {
                    markIncomplete(s.capture, check.reason);
                }
                finished.push_back(std::move(s));
            } else {
                bench.note("Comparison: " + job.name + " gave no picture (" + check.reason + ")",
                           Message::Level::Warning);
            }
            queue.pop_front();
            if (queue.empty()) {
                finish(bench);
            } else {
                submitFront(bench);
            }
        }
    } else if (followCurrent && (slotA || open) && !p.clock().playing() && p.settled() && p.result() &&
               p.result()->frame && p.submittedRequest().scenario) {
        // B = current: captured once per new current result or other display settings.
        Hasher h;
        h.add(p.result()->generation).add(p.pictureSerial());
        if (h.value() != bKey) {
            bKey = h.value();
            slotB = shownSlot(bench, "B (current)");
            changed();
        }
    }

    // Textures: when a slot changed, and the difference when it is looked at; all again after a device reset.
    if (textures != bench.textureGeneration()) {
        textures = bench.textureGeneration();
        uploaded = 0;
        diffKey = 0;
    }
    if (uploaded != serial) {
        uploaded = serial;
        auto upload = [](view::ScreenTexture& t, const std::optional<CompareSlot>& slot) {
            if (slot && !slot->shown.empty()) {
                t.upload(slot->shown.width, slot->shown.height, slot->shown.rgba,
                         slot->render.channel != aether::View::Final);
            } else {
                t.clear();
            }
        };
        upload(*texA, slotA);
        upload(*texB, slotB);
    }
    if (mode == Mode::Difference && slotA && slotB) {
        Hasher h;
        h.add(serial).add(std::uint64_t(space)).add(double(differenceGain));
        if (h.value() != diffKey) {
            diffKey = h.value();
            diff = differenceImage(slotA->capture, slotB->capture, space, differenceGain);
            if (diff.empty()) {
                texDiff->clear();
            } else {
                texDiff->upload(diff.width, diff.height, diff.rgba, true);
            }
        }
    }
}
} // namespace michelsonMorley
