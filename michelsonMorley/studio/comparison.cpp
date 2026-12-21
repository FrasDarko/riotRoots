#include "studio/comparison.hpp"

#include "studio/jsonText.hpp"
#include "studio/readFields.hpp"

#include "prkos/aether/quality.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace michelsonMorley {
namespace aether = prkos::aether;
using Json = nlohmann::ordered_json;

namespace {
std::string hex(std::uint64_t value) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(value));
    return text;
}

const char* fogName(aether::FogMode mode) {
    switch (mode) {
    case aether::FogMode::None:
        return "none";
    case aether::FogMode::Ambient:
        return "ambient";
    case aether::FogMode::Transfer:
        return "transfer";
    }
    return "?";
}

Json sizeJson(aether::GridSize size) {
    return std::to_string(size.width) + "x" + std::to_string(size.height);
}

Json planJson(const aether::TargetPlan& plan) {
    Json targets = Json::object();
    for (const aether::Target* t : {&plan.sharp, &plan.soft, &plan.composite, &plan.density, &plan.velocity,
                                    &plan.emission, &plan.occlusion, &plan.light}) {
        targets[t->name] = t->used() ? sizeJson(t->map.size) : Json("unused");
    }
    return Json{{"profile", aether::profileName(plan.profile)},
                {"step", plan.step},
                {"output", sizeJson(plan.output)},
                {"targets", std::move(targets)},
                {"transferCellM", plan.transferCellM},
                {"transferOn", plan.transferOn},
                {"transferOff", plan.transferOff},
                {"limitedBy", plan.limitedBy}};
}

std::uint64_t eventsKey(const RunScenario& scenario, std::int64_t step) {
    Hasher h;
    for (const ScheduledAction& a : sceneSchedule(scenario.scene, step + 1)) {
        h.add(std::uint64_t(a.step))
            .add(std::uint64_t(a.kind))
            .add(std::uint64_t(std::int64_t(a.instance)))
            .add(std::uint64_t(std::int64_t(a.activation)))
            .add(std::string_view(a.source));
    }
    for (const PreviewEvent& e : scenario.previewEvents) {
        h.add(std::uint64_t(e.step)).add(std::uint64_t(e.action)).add(std::string_view(e.instance));
    }
    return h.value();
}

std::uint64_t cameraPathKey(const PreviewScene& scene) {
    const Json j = sceneJson(scene);
    Json path = Json::array();
    for (const Json& t : j["tracks"]) {
        if (valueOr(t, "target", "") == "camera") {
            path.push_back(t);
        }
    }
    for (const Json& e : j["events"]) {
        if (valueOr(e, "kind", "") == "cameraCut") {
            path.push_back(e);
        }
    }
    return contentHash(path.dump());
}

/// Flatten JSON to pointer -> compact text, objects and arrays opened.
void flatten(const Json& j, const std::string& at, std::map<std::string, std::string>& out) {
    if (j.is_object() && !j.empty()) {
        for (const auto& [key, value] : j.items()) {
            flatten(value, at + "/" + fields::escapePointer(key), out);
        }
    } else if (j.is_array() && !j.empty()) {
        for (std::size_t i = 0; i < j.size(); ++i) {
            flatten(j[i], at + "/" + std::to_string(i), out);
        }
    } else {
        out[at] = j.is_string() ? j.get<std::string>() : j.dump();
    }
}

bool logicalField(const std::string& field) {
    return !(field == "/label" || field.starts_with("/label/") || field == "/device" ||
             field.starts_with("/device/"));
}

bool sameGrid(const aether::GridMap& a, const aether::GridMap& b) {
    return a.size == b.size && a.area == b.area;
}

std::string gridText(const aether::GridMap& map) {
    char text[160];
    std::snprintf(text, sizeof text, "%dx%d over [%.3f, %.3f]-[%.3f, %.3f] m", map.size.width,
                  map.size.height, map.area.left, map.area.top, map.area.right, map.area.bottom);
    return text;
}

struct Accumulated {
    double maxAbs = 0, sumAbs = 0, sumSquares = 0;
    std::size_t values = 0, differing = 0;
};

ImageDifference finish(const Accumulated& acc, std::size_t pixels, std::string space) {
    ImageDifference d;
    d.comparable = true;
    d.space = std::move(space);
    d.pixels = pixels;
    d.maxAbs = acc.maxAbs;
    d.differing = acc.differing;
    if (acc.values > 0) {
        d.meanAbs = acc.sumAbs / double(acc.values);
        d.rms = std::sqrt(acc.sumSquares / double(acc.values));
    }
    return d;
}

std::optional<std::string> incomparable(const Capture& a, const Capture& b, std::size_t cellsA,
                                        std::size_t cellsB) {
    if (cellsA == 0 || cellsB == 0) {
        return std::string(cellsA == 0 ? "A" : "B") + " has no image";
    }
    if (!sameGrid(a.map, b.map)) {
        return "different grids: " + gridText(a.map) + " and " + gridText(b.map);
    }
    return std::nullopt;
}

RunScenario withQuality(const RunScenario& base, QualityChoice quality) {
    RunScenario r = makeScenario(base.scene, base.effects, quality);
    r.liveRevisions = base.liveRevisions;
    r.obstacles = base.obstacles;
    r.previewEvents = base.previewEvents;
    r.overrides = base.overrides;
    return r;
}

ExperimentVariant variantOf(const ExperimentBase& base, std::string name) {
    return {
        .name = std::move(name), .scenario = base.scenario, .render = base.render, .display = base.display};
}
} // namespace

Capture capture(const PreviewFrame& frame, const RunScenario& scenario, const RenderRequest& request,
                const DisplaySettings& display, std::span<const AppliedAction> applied,
                const CaptureLabels& labels) {
    Capture c;
    const PreviewScene& scene = scenario.scene;
    Json effects = Json::object();
    for (const EffectText& e : scenario.effects) {
        effects[e.id] = hex(e.revision != 0 ? e.revision : contentHash(e.text));
    }
    Json live = Json::array();
    for (const LiveRevision& l : scenario.liveRevisions) {
        live.push_back(
            {{"step", l.step},
             {"effect", l.effect.id},
             {"revision", hex(l.effect.revision != 0 ? l.effect.revision : contentHash(l.effect.text))}});
    }
    Json resources = Json::object();
    for (const auto& [path, hash] : labels.resources) {
        resources[path] = hex(hash);
    }
    Json seeds = Json::object();
    for (const SceneInstance& i : scene.instances) {
        seeds[i.id] = instanceSeed(scene, i);
    }
    Json overrides = Json::array();
    for (const PreviewOverride& o : scenario.overrides) {
        overrides.push_back({{"instance", o.instance}, {"parameter", o.parameter}, {"value", o.value}});
    }
    Json& j = c.inputs.json;
    j["label"] = labels.label;
    j["appVersion"] = labels.appVersion;
    j["engineVersion"] = labels.engineVersion;
    j["effects"] = std::move(effects);
    j["liveRevisions"] = std::move(live);
    j["resources"] = std::move(resources);
    j["scene"] = Json{{"id", scene.id},
                      {"revision", hex(contentHash(writeScene(scene)))},
                      {"seed", scene.seed},
                      {"stepSeconds", scene.stepSeconds},
                      {"marginM", scene.marginM}};
    j["instanceSeeds"] = std::move(seeds);
    j["step"] = frame.step;
    j["start"] = "empty world at step 0";
    j["warmUpSteps"] = frame.step;
    j["eventsKey"] = hex(eventsKey(scenario, frame.step));
    j["historyKey"] = hex(frame.historyKey);
    j["camera"] = Json{{"centre", fields::pointJson(scene.camera.centre)},
                       {"zoom", scene.camera.zoom},
                       {"viewport", sizeJson({scene.camera.viewportWidth, scene.camera.viewportHeight})}};
    j["cameraPathKey"] = hex(cameraPathKey(scene));
    j["obstacles"] = scenario.obstacles;
    j["overrides"] = std::move(overrides);
    j["display"] = Json{{"exposureEv", fields::floatAsDouble(display.exposureEv)},
                        {"bloom", display.bloom},
                        {"bloomStrength", fields::floatAsDouble(display.bloomStrength)},
                        {"bloomRadiusM", display.bloomRadiusM},
                        {"toneMap", toneMapName(display.toneMap)},
                        {"standInScene", display.standInScene}};
    j["render"] = Json{{"output", sizeJson(request.output)},
                       {"fog", fogName(request.fog)},
                       {"thinKeep", fields::floatAsDouble(request.thinKeep)},
                       {"channel", aether::viewName(request.channel)},
                       {"rhrcOcclusion", request.rhrcOcclusion},
                       {"sceneLights", request.sceneLights},
                       {"effectLights", request.effectLights},
                       {"directParticles", request.directParticles},
                       {"prerendered", request.prerendered},
                       {"renderer", rendererName(frame.renderer)},
                       {"inspected", frame.inspected}};
    j["requested"] = Json{
        {"profile", aether::profileName(scenario.quality.profile)},
        {"step", scenario.quality.step},
        {"transfer", scenario.quality.transfer},
        {"memoryBytes", scenario.quality.memoryBytes ? Json(*scenario.quality.memoryBytes) : Json(nullptr)}};
    j["applied"] = planJson(frame.plan);
    j["device"] = labels.device;

    c.map = frame.reference.map;
    c.hdr = composedHdr(frame.reference, frame.silhouettes, frame.background, display);
    c.display = displayFinal(frame, display);

    // What the inputs cannot repeat.
    if (!frame.plan.limitedBy.empty()) {
        c.incomplete.push_back("the plan was lowered: " + frame.plan.limitedBy);
    }
    if (frame.records.eventsRefused > 0) {
        c.incomplete.push_back(std::to_string(frame.records.eventsRefused) +
                               " effect events refused by Aether");
    }
    for (const AppliedAction& a : applied) {
        if (!a.done && a.step <= frame.step) {
            c.incomplete.push_back("step " + std::to_string(a.step) + ": " + a.source + " was refused");
        }
    }
    for (const LiveRevision& l : scenario.liveRevisions) {
        if (l.step <= frame.step) {
            c.incomplete.push_back("effect " + l.effect.id + " was replaced while the run played (step " +
                                   std::to_string(l.step) + ")");
        }
    }
    return c;
}

void markIncomplete(Capture& capture, std::string reason) {
    capture.incomplete.push_back(std::move(reason));
}

std::vector<InputDifference> differences(const CaptureInputs& a, const CaptureInputs& b) {
    std::map<std::string, std::string> fa, fb;
    flatten(a.json, "", fa);
    flatten(b.json, "", fb);
    std::vector<InputDifference> logical, labels;
    auto add = [&](const std::string& field, std::string va, std::string vb) {
        (logicalField(field) ? logical : labels)
            .push_back(
                {.field = field, .a = std::move(va), .b = std::move(vb), .logical = logicalField(field)});
    };
    for (const auto& [field, value] : fa) {
        const auto other = fb.find(field);
        if (other == fb.end()) {
            add(field, value, "missing");
        } else if (other->second != value) {
            add(field, value, other->second);
        }
    }
    for (const auto& [field, value] : fb) {
        if (!fa.contains(field)) {
            add(field, "missing", value);
        }
    }
    logical.insert(logical.end(), labels.begin(), labels.end());
    return logical;
}

bool sameLogicalInputs(const CaptureInputs& a, const CaptureInputs& b) {
    const std::vector<InputDifference> d = differences(a, b);
    return std::none_of(d.begin(), d.end(), [](const InputDifference& x) { return x.logical; });
}

ImageDifference compareHdr(const Capture& a, const Capture& b, double threshold) {
    if (auto why = incomparable(a, b, a.hdr.cells.size(), b.hdr.cells.size())) {
        return {.comparable = false, .reason = *why};
    }
    Accumulated acc;
    for (std::size_t i = 0; i < a.hdr.cells.size(); ++i) {
        const aether::Rgb x = a.hdr.cells[i], y = b.hdr.cells[i];
        double most = 0;
        for (const double d : {double(x.r) - y.r, double(x.g) - y.g, double(x.b) - y.b}) {
            const double e = std::abs(d);
            most = std::max(most, e);
            acc.sumAbs += e;
            acc.sumSquares += e * e;
            ++acc.values;
        }
        acc.maxAbs = std::max(acc.maxAbs, most);
        acc.differing += most > threshold ? 1 : 0;
    }
    return finish(
        acc, a.hdr.cells.size(),
        "linear HDR (Aether over the stand-in scene, bloom included; before exposure and tone mapping)");
}

ImageDifference compareDisplay(const Capture& a, const Capture& b, double threshold) {
    const std::size_t pixelsA = a.display.rgba.size() / 4, pixelsB = b.display.rgba.size() / 4;
    if (auto why = incomparable(a, b, pixelsA, pixelsB)) {
        return {.comparable = false, .reason = *why};
    }
    if (a.display.width != b.display.width || a.display.height != b.display.height) {
        return {.comparable = false, .reason = "different picture sizes"};
    }
    Accumulated acc;
    for (std::size_t p = 0; p < pixelsA; ++p) {
        double most = 0;
        for (std::size_t c = 0; c < 3; ++c) { // alpha is always opaque
            const double e =
                std::abs(double(a.display.rgba[p * 4 + c]) - double(b.display.rgba[p * 4 + c])) / 255;
            most = std::max(most, e);
            acc.sumAbs += e;
            acc.sumSquares += e * e;
            ++acc.values;
        }
        acc.maxAbs = std::max(acc.maxAbs, most);
        acc.differing += most > threshold ? 1 : 0;
    }
    return finish(acc, pixelsA, "display (sRGB 8-bit, after exposure and tone mapping)");
}

Comparison compare(const Capture& a, const Capture& b) {
    Comparison c;
    c.inputs = differences(a.inputs, b.inputs);
    c.hdr = compareHdr(a, b);
    c.display = compareDisplay(a, b);
    for (const std::string& r : a.incomplete) {
        c.incomplete.push_back("A: " + r);
    }
    for (const std::string& r : b.incomplete) {
        c.incomplete.push_back("B: " + r);
    }
    return c;
}

bool rerunMatches(const Capture& a, const Capture& again) {
    if (!sameLogicalInputs(a.inputs, again.inputs)) {
        return false;
    }
    const ImageDifference d = compareHdr(a, again, 0);
    return d.comparable && d.differing == 0;
}

std::vector<ExperimentPreset> experimentPresets(const ExperimentBase& base,
                                                const ExperimentSubjects& subjects) {
    std::vector<ExperimentPreset> presets;
    const PreviewScene& scene = base.scenario.scene;

    { // What does R-HRC add?
        ExperimentPreset p{.id = "rhrc-contribution",
                           .question = "What does R-HRC add?",
                           .varies = "no visible medium, ambient fog, lit fog, final composition",
                           .heldEqual = "frame, seed, exposure, sources and their direct visibility",
                           .opticalOnly = true};
        ExperimentVariant none = variantOf(base, "no visible medium");
        none.render.fog = aether::FogMode::None;
        none.render.channel = aether::View::Final;
        ExperimentVariant ambient = variantOf(base, "ambient fog");
        ambient.render.fog = aether::FogMode::Ambient;
        ambient.render.channel = aether::View::Final;
        ExperimentVariant lit = variantOf(base, "lit fog");
        lit.render.fog = aether::FogMode::Transfer;
        lit.render.channel = aether::View::Film;
        lit.note = "the Film channel: the lit fog alone";
        ExperimentVariant final = variantOf(base, "final composition");
        final.render.fog = aether::FogMode::Transfer;
        final.render.channel = aether::View::Final;
        p.variants = {none, ambient, lit, final};
        presets.push_back(std::move(p));
    }
    { // Where does a thin shadow edge disappear?
        ExperimentPreset p{.id = "transfer-grid",
                           .question = "Where does the thin shadow edge disappear?",
                           .varies = "only the transfer grids: 256 x 144, 512 x 288, 1024 x 576",
                           .heldEqual =
                               "every other scale, the step, the source, the obstacle and the camera"};
        for (const auto& [size, profile] : {std::pair{aether::GridSize{256, 144}, aether::Profile::Low},
                                            std::pair{aether::GridSize{512, 288}, aether::Profile::Medium},
                                            std::pair{aether::GridSize{1024, 576}, aether::Profile::Ultra}}) {
            QualityChoice q = base.scenario.quality;
            q.profile = profile;
            ExperimentVariant v =
                variantOf(base, std::to_string(size.width) + " x " + std::to_string(size.height));
            v.scenario = withQuality(base.scenario, q);
            v.exact = profile == base.scenario.quality.profile;
            v.note =
                std::string("through the ") + aether::profileName(profile) +
                " profile, which also changes the sprite, density and flow scales and the simulation: Aether "
                "sets the transfer grid by profile only (needs a transfer size in prkos::aether::Budget)";
            p.variants.push_back(std::move(v));
        }
        presets.push_back(std::move(p));
    }
    presets.push_back({.id = "shadow-3d",
                       .question = "Can the 3D shadow be cheaper?",
                       .varies = "only the supported 3D shadow resolution",
                       .heldEqual = "the same R-HRC grid, surface, light position and strength",
                       .available = false,
                       .unavailable =
                           "no 3D renderer is linked to the preview: needs the game renderer's shadow "
                           "resolution input and a scene that alsoIn3D sources light"});
    { // How much does quality matter?
        ExperimentPreset p{.id = "quality",
                           .question = "How much does quality matter?",
                           .varies = "Low, Medium, High, Ultra",
                           .heldEqual =
                               "the same scene layout and events; every setting that really changed is "
                               "listed in the differences (applied plan)"};
        for (const aether::Profile profile :
             {aether::Profile::Low, aether::Profile::Medium, aether::Profile::High, aether::Profile::Ultra}) {
            QualityChoice q = base.scenario.quality;
            q.profile = profile;
            ExperimentVariant v = variantOf(base, aether::profileName(profile));
            v.scenario = withQuality(base.scenario, q);
            p.variants.push_back(std::move(v));
        }
        presets.push_back(std::move(p));
    }
    { // What did the tool change?
        ExperimentPreset p{.id = "tool-revisions",
                           .question = "What did the AI tool change?",
                           .varies = "two revisions of the same effect with their resources",
                           .heldEqual = "the test scene, profile, step, seed and exposure"};
        if (!subjects.revisionA || !subjects.revisionB || subjects.revisionA->id != subjects.revisionB->id) {
            p.available = false;
            p.unavailable = "choose two revisions of one effect";
        } else {
            for (const EffectText* revision : {&*subjects.revisionA, &*subjects.revisionB}) {
                ExperimentVariant v =
                    variantOf(base, revision->source.empty() ? hex(revision->revision) : revision->source);
                bool replaced = false;
                for (EffectText& e : v.scenario.effects) {
                    if (e.id == revision->id) {
                        e = *revision;
                        replaced = true;
                    }
                }
                if (!replaced) {
                    v.scenario.effects.push_back(*revision);
                }
                p.variants.push_back(std::move(v));
            }
        }
        presets.push_back(std::move(p));
    }
    { // Does a temporal trail form?
        ExperimentPreset p{.id = "temporal-trail",
                           .question = "Does a temporal trail form?",
                           .varies = "a source turned off, a wall moved, a camera cut",
                           .heldEqual = "the same course before the change and the same steps after it"};
        const double at = double(subjects.changeStep) * scene.stepSeconds;
        const std::string note =
            "Aether's CPU reference has no temporal filter (prkos::aether::ReferenceSettings "
            "has no history input), so no trail can form here: needs the GPU path with "
            "its filter settings";
        p.variants.push_back(variantOf(base, "unchanged"));
        auto pick = [](const std::string& wanted, const auto& list) -> std::string {
            if (!wanted.empty()) {
                return wanted;
            }
            return list.empty() ? std::string() : list.front().id;
        };
        if (const int index = lightIndex(scene, pick(subjects.light, scene.lights)); index >= 0) {
            const std::string light = scene.lights[std::size_t(index)].id;
            ExperimentVariant v = variantOf(base, "source off");
            const double intensity = scene.lights[std::size_t(index)].intensity;
            v.scenario.scene.tracks.push_back(
                {.id = uniqueId(scene, "experiment-light-off"),
                 .target = TrackTarget::Light,
                 .object = light,
                 .property = TrackProperty::Intensity,
                 .keys = {{.atSeconds = 0, .value = {intensity, 0}, .ease = TrackEase::Step},
                          {.atSeconds = at, .value = {0, 0}, .ease = TrackEase::Step, .jump = true}}});
            v.note = note;
            p.variants.push_back(std::move(v));
        }
        if (const int index = obstacleIndex(scene, pick(subjects.obstacle, scene.obstacles)); index >= 0) {
            const std::string obstacle = scene.obstacles[std::size_t(index)].id;
            ExperimentVariant v = variantOf(base, "wall moved");
            const WorldPoint from = scene.obstacles[std::size_t(index)].pose.position;
            v.scenario.scene.tracks.push_back(
                {.id = uniqueId(scene, "experiment-wall-moved"),
                 .target = TrackTarget::Obstacle,
                 .object = obstacle,
                 .property = TrackProperty::Position,
                 .keys = {{.atSeconds = 0, .value = from, .ease = TrackEase::Step},
                          {.atSeconds = at,
                           .value = {from.x + 1, from.y},
                           .ease = TrackEase::Step,
                           .jump = true}}});
            v.note = note;
            p.variants.push_back(std::move(v));
        }
        ExperimentVariant cut = variantOf(base, "camera cut");
        cut.scenario.scene.events.push_back(
            {.id = uniqueId(scene, "experiment-cut"), .atSeconds = at, .kind = SceneEventKind::CameraCut});
        cut.scenario.scene.tracks.push_back(
            {.id = uniqueId(scene, "experiment-cut-camera"),
             .target = TrackTarget::Camera,
             .property = TrackProperty::Position,
             .keys = {{.atSeconds = 0, .value = scene.camera.centre, .ease = TrackEase::Step},
                      {.atSeconds = at,
                       .value = {scene.camera.centre.x + 2, scene.camera.centre.y},
                       .ease = TrackEase::Step,
                       .jump = true}}});
        cut.note = note;
        p.variants.push_back(std::move(cut));
        presets.push_back(std::move(p));
    }
    return presets;
}
} // namespace michelsonMorley
