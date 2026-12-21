#include "app/preview.hpp"

#include "studio/lighting.hpp"

#include <algorithm>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
const std::set<std::string>& none() {
    static const std::set<std::string> empty;
    return empty;
}
} // namespace

Preview::Preview(PreviewSetup setup)
    : config(std::move(setup)), worker(config.callbacks),
      base(newScene("built-in", "Built-in neutral scene")), played(base) {
    time.setStepSeconds(base.stepSeconds);
}

void Preview::setBaseScene(PreviewScene scene, std::string source) {
    base = std::move(scene);
    baseFrom = std::move(source);
    if (time.stepSeconds() != base.stepSeconds) {
        time.setStepSeconds(base.stepSeconds);
    }
    inspect(nullptr); // another scene: nothing of an inspection carries over
    lastReach = EditReach::None;
    changed();
}

void Preview::editBaseScene(PreviewScene scene, std::string source) {
    const PreviewScene before = playedFrom(base);
    const PreviewScene after = playedFrom(scene);
    lastReach = editReach(before, after, obstaclesOn);
    // Inspect Lighting draws the state the worker keeps: it has to be the one shown at the clock's step.
    const bool kept = shown && shown->frame && shown->reachedTarget && shown->step == time.step();
    PausedEditAction action = pausedEditAction(lastReach, !time.playing(), inspecting(),
                                               pausedChoice == PausedEdits::InspectLighting);
    if (action == PausedEditAction::Inspect && !inspecting() && !kept) {
        action = PausedEditAction::Replay;
    }
    if (action == PausedEditAction::Inspect) {
        inspect(std::make_shared<const PreviewScene>(after));
    } else if (action == PausedEditAction::Replay) {
        inspect(nullptr);
    }
    base = std::move(scene);
    baseFrom = std::move(source);
    if (time.stepSeconds() != base.stepSeconds) {
        time.setStepSeconds(base.stepSeconds);
    }
    changed();
}

void Preview::setPausedEdits(PausedEdits choice) {
    pausedChoice = choice;
    if (choice == PausedEdits::ReplayScene) {
        inspect(nullptr);
    }
}

void Preview::setObstacles(bool on) {
    if (obstaclesOn != on) {
        obstaclesOn = on;
        changed(); // the history key changes: an inspection ends by the rule of rebuildScenario
    }
}

void Preview::useDocument(DocumentId id, double initialSeconds) {
    if (owner == id) {
        return;
    }
    if (owner) {
        parked[owner] = {time, std::move(overrides), std::move(previewEvents), std::move(mutes),
                         std::move(solos)};
    }
    owner = id;
    auto state = parked.extract(id);
    Playback next;
    if (state.empty()) {
        next.clock.setStepSeconds(base.stepSeconds);
        next.clock.seekSeconds(initialSeconds);
    } else {
        next = std::move(state.mapped());
        next.clock.setStepSeconds(base.stepSeconds);
    }
    time = next.clock;
    overrides = std::move(next.values);
    previewEvents = std::move(next.events);
    mutes = std::move(next.muted);
    solos = std::move(next.soloed);
    effects = {};
    clearPlayback();
}

void Preview::forgetDocument(DocumentId id) {
    if (id == owner) {
        useDocument(0);
    }
    parked.erase(id);
}

void Preview::clearPlayback() {
    playing = PreviewMode::Empty;
    soloId.clear();
    inspect(nullptr);
    changed();
}

void Preview::solo(std::string effectId) {
    if (playing == PreviewMode::Solo && soloId == effectId) {
        return;
    }
    playing = PreviewMode::Solo;
    soloId = std::move(effectId);
    inspect(nullptr);
    changed();
}

void Preview::playScene() {
    if (playing != PreviewMode::Scene) {
        playing = PreviewMode::Scene;
        inspect(nullptr);
        changed();
    }
}

void Preview::setSeed(std::uint32_t value) {
    if (seedControl.seed != value) {
        seedControl.seed = value;
        changed();
    }
}

void Preview::setQuality(QualityChoice quality) {
    chosen = quality;
    changed();
}

void Preview::setPausedOutput(aether::GridSize output) {
    if (output.width > 0 && output.height > 0) {
        config.pausedOutput = output;
    }
}

void Preview::setMuted(const std::string& effect, const std::string& emitter, bool on) {
    std::set<std::string>& set = mutes[effect];
    if (on ? set.insert(emitter).second : set.erase(emitter) != 0) {
        changed();
    }
}

void Preview::setSoloEmitters(const std::string& effect, std::set<std::string> emitters) {
    if (solos[effect] != emitters) {
        solos[effect] = std::move(emitters);
        changed();
    }
}

const std::set<std::string>& Preview::muted(const std::string& effect) const {
    const auto at = mutes.find(effect);
    return at != mutes.end() ? at->second : none();
}

const std::set<std::string>& Preview::soloEmitters(const std::string& effect) const {
    const auto at = solos.find(effect);
    return at != solos.end() ? at->second : none();
}

void Preview::setOverride(const std::string& instance, const std::string& parameter,
                          std::optional<double> value) {
    const auto at = std::find_if(overrides.begin(), overrides.end(), [&](const PreviewOverride& o) {
        return o.instance == instance && o.parameter == parameter;
    });
    if (!value) {
        if (at != overrides.end()) {
            overrides.erase(at);
            changed();
        }
        return;
    }
    if (at != overrides.end()) {
        if (at->value == *value) {
            return;
        }
        at->value = *value;
    } else {
        overrides.push_back({instance, parameter, *value});
    }
    changed();
}

std::optional<double> Preview::overrideOf(const std::string& instance, const std::string& parameter) const {
    for (const PreviewOverride& o : overrides) {
        if (o.instance == instance && o.parameter == parameter) {
            return o.value;
        }
    }
    return std::nullopt;
}

void Preview::addEvent(PreviewAction action, const std::string& instance) {
    previewEvents.push_back({.step = time.step(), .action = action, .instance = instance});
    changed();
}

void Preview::resetScene() {
    previewEvents.clear();
    overrides.clear();
    foldLiveRevisions(effects);
    inspect(nullptr);
    time.restart();
    changed();
}

void Preview::replayToCurrentTime() {
    if (foldLiveRevisions(effects)) {
        changed();
    }
}

void Preview::inspect(std::shared_ptr<const PreviewScene> edited) {
    if (inspectScene == edited) {
        return;
    }
    if (edited && !inspectScene) {
        // The history the worker keeps: the scene played until now, under the scenario's key.
        inspectFrom = std::make_shared<const PreviewScene>(played);
        inspectKey = made ? made->historyKey() : 0;
        inspectStep = time.step();
    }
    inspectScene = std::move(edited);
    ++inspectSerial;
}

PreviewScene Preview::playedFrom(const PreviewScene& scene) const {
    PreviewScene out;
    switch (playing) {
    case PreviewMode::Empty:
        out = soloScene(scene, "");
        out.instances.clear();
        break;
    case PreviewMode::Solo:
        out = soloScene(scene, soloId);
        break;
    case PreviewMode::Scene:
        out = scene;
        break;
    }
    out.seed = seedControl.seed;
    return out;
}

std::uint64_t Preview::scenarioInputs(const DocumentStore& store, const Catalog& catalog,
                                      const EffectSources& sources) const {
    return Hasher{}.add(serial).add(store.activeSerial()).add(catalog.serial()).add(sources.serial()).value();
}

void Preview::rebuildScenario(const DocumentStore& store, const Catalog& catalog, EffectSources& sources) {
    PreviewScene scene = playedFrom(base);

    std::vector<std::string> wanted;
    for (const SceneInstance& in : scene.instances) {
        if (std::find(wanted.begin(), wanted.end(), in.effect) == wanted.end()) {
            wanted.push_back(in.effect);
        }
    }
    found = sources.collect(wanted, store, catalog, owner);
    // Temporary mutes make preview variants of the texts; the documents stay as they are.
    std::vector<EffectText> texts = found.effects;
    for (EffectText& e : texts) {
        std::set<std::string> silent = muted(e.id);
        if (!soloEmitters(e.id).empty()) {
            try {
                const std::set<std::string> others = soloMutes(Json::parse(e.text), soloEmitters(e.id));
                silent.insert(others.begin(), others.end());
            } catch (const Json::exception&) {
            }
        }
        if (!silent.empty()) {
            e.text = mutedVariant(e.text, silent);
            e.revision = 0;
        }
    }
    updatePreviewEffects(effects, texts, time.step(), time.playing());

    auto scenario = std::make_shared<RunScenario>(makeScenario(std::move(scene), effects.base, chosen));
    scenario->liveRevisions = effects.live;
    scenario->previewEvents = previewEvents;
    scenario->overrides = overrides;
    scenario->obstacles = obstaclesOn;
    if (inspectScene) {
        // The inspection keeps its history only while nothing but the edited scene's geometry changed.
        RunScenario kept = *scenario;
        kept.scene = inspectFrom ? *inspectFrom : played;
        kept.scene.seed = scenario->scene.seed;
        if (kept.historyKey() != inspectKey) {
            inspect(nullptr);
        }
    }
    played = scenario->scene;
    if (time.stepSeconds() != played.stepSeconds) {
        time.setStepSeconds(played.stepSeconds);
    }
    made = std::move(scenario);
    ++scenarioSerial;
}

void Preview::update(double frameSeconds, const DocumentStore& store, const Catalog& catalog,
                     EffectSources& sources) {
    // 1. The scenario, when what decides it changed.
    if (const std::uint64_t inputs = scenarioInputs(store, catalog, sources); !made || inputs != builtFrom) {
        rebuildScenario(store, catalog, sources);
        builtFrom = scenarioInputs(store, catalog, sources);
    }

    // 2. The clock: one accumulator, held near what the worker has reached. Inspect Lighting belongs to
    // the step it began at: moving or playing replays with the edited scene.
    tick = time.advance(frameSeconds, worker.reachedStep());
    if (inspectScene && (time.playing() || time.step() != inspectStep)) {
        inspect(nullptr);
    }
    if (tick.wrapped && foldLiveRevisions(effects)) {
        changed(); // the next pass starts with the newest texts
        rebuildScenario(store, catalog, sources);
        builtFrom = scenarioInputs(store, catalog, sources);
    }

    // 3. The request, when it differs from the last one.
    const bool moving = time.playing();
    PreviewRequest request;
    request.scenario = made;
    request.targetStep = time.step();
    request.view.output = moving ? config.playingOutput : config.pausedOutput;
    request.view.fog = view.fog;
    request.view.channel = view.channel;
    request.view.probe = view.probe;
    request.view.rhrcOcclusion = view.rhrcOcclusion;
    request.view.sceneLights = view.sceneLights;
    request.view.effectLights = view.effectLights;
    request.view.directParticles = view.directParticles;
    request.view.prerendered = view.prerendered;
    request.view.renderer = view.renderer;
    // Paused on the GPU, every pass and the medium's step are timed on their own as well (the tables).
    request.view.timePasses = request.view.timeMedium = view.renderer == Renderer::Gpu && !moving;
    if (moving) {
        request.view.picture = config.playingPicture;
        request.view.transferLimit = view.playbackLightLimit;
        request.view.reuseLighting = true;
        request.view.localLights = view.playbackLocalLights;
    }
    if (inspectScene && !moving) {
        request.inspect = inspectScene;
        request.inspectOnly = true;
    }
    Hasher displayKey;
    displayKey.add(double(display.exposureEv))
        .add(std::uint64_t(display.bloom))
        .add(double(display.bloomStrength))
        .add(display.bloomRadiusM)
        .add(std::uint64_t(display.toneMap))
        .add(std::uint64_t(display.standInScene));
    Hasher key;
    const bool present = moving && config.gpuDisplay && view.renderer == Renderer::Gpu &&
                         view.channel == aether::View::Final && !view.probe && !view.linearHdr;
    key.add(std::uint64_t(present));
    if (present) {
        key.add(displayKey.value());
    }
    key.add(scenarioSerial).add(std::uint64_t(request.targetStep));
    key.add(std::uint64_t(request.view.output.width)).add(std::uint64_t(request.view.output.height));
    key.add(std::uint64_t(request.view.transferLimit.width))
        .add(std::uint64_t(request.view.transferLimit.height))
        .add(std::uint64_t(request.view.localLights));
    key.add(std::uint64_t(request.view.fog)).add(std::uint64_t(request.view.channel));
    key.add(std::uint64_t(view.probe.has_value()));
    if (view.probe) {
        key.add(view.probe->x).add(view.probe->y);
    }
    key.add(std::uint64_t(view.rhrcOcclusion) | std::uint64_t(view.sceneLights) << 1 |
            std::uint64_t(view.effectLights) << 2 | std::uint64_t(view.directParticles) << 3 |
            std::uint64_t(moving) << 4 | std::uint64_t(view.prerendered) << 5);
    key.add(request.inspect ? inspectSerial : 0).add(pictureStamp).add(std::uint64_t(view.renderer));
    if (asideOut == 0 && key.value() != submittedKey) {
        if (present) {
            request.view.gpuDisplay = std::make_shared<const DisplaySettings>(display);
        }
        submittedKey = key.value();
        lastRequest = request;
        submittedGeneration = worker.submit(std::move(request));
    }

    // 4. The newest result, and its picture once (a comparison's result is never the preview's own).
    if (std::shared_ptr<const PreviewResult> latest = worker.latest(); latest && latest != shown) {
        if (asideGenerations.contains(latest->generation)) {
            if (latest->generation == asideOut) {
                asideDone = std::move(latest);
            }
        } else {
            shown = std::move(latest);
            // Results come in generation order: older comparison results can no longer be the newest.
            std::erase_if(asideGenerations, [&](std::uint64_t g) { return g < shown->generation; });
        }
    }
    Hasher pictureNow;
    pictureNow.add(shown ? shown->generation : 0);
    pictureNow.add(displayKey.value());
    pictureNow.add(std::uint64_t(view.scale.automatic)).add(double(view.scale.scale));
    pictureNow.add(std::uint64_t(view.linearHdr));
    if (pictureNow.value() != pictureKey) {
        pictureKey = pictureNow.value();
        makePicture();
    }
}

void Preview::makePicture() {
    if (!shown || !shown->frame) {
        return; // keep the last picture: a result without a frame (an error) is shown as a note
    }
    const PreviewFrame& frame = *shown->frame;
    if (frame.gpuPicture) {
        image = {};
        image.map = frame.reference.map;
        image.width = image.map.size.width;
        image.height = image.map.size.height;
        image.label = "final: GPU display, sRGB";
    } else if (frame.channelView != aether::View::Final) {
        image = displayChannel(frame.channel, frame.channelView, view.scale);
    } else {
        image = view.linearHdr ? displayLinearHdr(frame, display, view.scale) : displayFinal(frame, display);
    }
    ++imageSerial;
}

std::uint64_t Preview::runAside(PreviewRequest request) {
    inspect(nullptr); // the comparison's run replaces the state an inspection keeps
    asideDone.reset();
    asideOut = worker.submit(std::move(request));
    asideGenerations.insert(asideOut);
    return asideOut;
}

void Preview::endAside() {
    if (asideOut == 0) {
        return;
    }
    asideOut = 0;
    asideDone.reset();
    submittedKey = 0; // the preview's own request again, whatever it is
}

bool Preview::current() const {
    return shown && shown->generation == submittedGeneration;
}

bool Preview::settled() const {
    return current() && shown->reachedTarget && shown->frame &&
           (!image.empty() || (shown->frame->gpuPicture && time.playing())) && found.reading.empty();
}
} // namespace michelsonMorley
