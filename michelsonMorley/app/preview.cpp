#include "app/preview.hpp"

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
    time.setStepSeconds(base.stepSeconds);
    changed();
}

void Preview::solo(std::string effectId) {
    if (playing == PreviewMode::Solo && soloId == effectId) {
        return;
    }
    playing = PreviewMode::Solo;
    soloId = std::move(effectId);
    changed();
}

void Preview::playScene() {
    if (playing != PreviewMode::Scene) {
        playing = PreviewMode::Scene;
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
    if (inspectScene != edited) {
        inspectScene = std::move(edited);
        ++inspectSerial;
    }
}

std::uint64_t Preview::scenarioInputs(const DocumentStore& store, const Catalog& catalog,
                                      const EffectSources& sources) const {
    return Hasher{}.add(serial).add(store.activeSerial()).add(catalog.serial()).add(sources.serial()).value();
}

void Preview::rebuildScenario(const DocumentStore& store, const Catalog& catalog, EffectSources& sources) {
    PreviewScene scene;
    switch (playing) {
    case PreviewMode::Empty:
        scene = soloScene(base, "");
        scene.instances.clear();
        break;
    case PreviewMode::Solo:
        scene = soloScene(base, soloId);
        break;
    case PreviewMode::Scene:
        scene = base;
        break;
    }
    scene.seed = seedControl.seed;

    std::vector<std::string> wanted;
    for (const SceneInstance& in : scene.instances) {
        if (std::find(wanted.begin(), wanted.end(), in.effect) == wanted.end()) {
            wanted.push_back(in.effect);
        }
    }
    found = sources.collect(wanted, store, catalog);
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

    // 2. The clock: one accumulator, held near what the worker has reached.
    tick = time.advance(frameSeconds, worker.reachedStep());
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
    if (moving) {
        request.view.picture = config.playingPicture;
    }
    if (inspectScene && !moving) {
        request.inspect = inspectScene;
        request.inspectOnly = true;
    }
    Hasher key;
    key.add(scenarioSerial).add(std::uint64_t(request.targetStep));
    key.add(std::uint64_t(request.view.output.width)).add(std::uint64_t(request.view.output.height));
    key.add(std::uint64_t(request.view.fog)).add(std::uint64_t(request.view.channel));
    key.add(std::uint64_t(view.probe.has_value()));
    if (view.probe) {
        key.add(view.probe->x).add(view.probe->y);
    }
    key.add(std::uint64_t(view.rhrcOcclusion) | std::uint64_t(view.sceneLights) << 1 |
            std::uint64_t(view.effectLights) << 2 | std::uint64_t(view.directParticles) << 3 |
            std::uint64_t(moving) << 4);
    key.add(request.inspect ? inspectSerial : 0).add(pictureStamp);
    if (key.value() != submittedKey) {
        submittedKey = key.value();
        submittedGeneration = worker.submit(std::move(request));
    }

    // 4. The newest result, and its picture once.
    if (std::shared_ptr<const PreviewResult> latest = worker.latest(); latest && latest != shown) {
        shown = std::move(latest);
    }
    Hasher pictureNow;
    pictureNow.add(shown ? shown->generation : 0);
    pictureNow.add(double(display.exposureEv))
        .add(std::uint64_t(display.bloom))
        .add(double(display.bloomStrength));
    pictureNow.add(display.bloomRadiusM)
        .add(std::uint64_t(display.toneMap))
        .add(std::uint64_t(display.standInScene));
    pictureNow.add(std::uint64_t(view.scale.automatic)).add(double(view.scale.scale));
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
    image = frame.channelView == aether::View::Final
                ? displayFinal(frame, display)
                : displayChannel(frame.channel, frame.channelView, view.scale);
    ++imageSerial;
}

bool Preview::current() const {
    return shown && shown->generation == submittedGeneration;
}

bool Preview::settled() const {
    return current() && shown->reachedTarget && shown->frame && !image.empty() && found.reading.empty();
}
} // namespace michelsonMorley
