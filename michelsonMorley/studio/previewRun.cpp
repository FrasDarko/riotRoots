#include "studio/previewRun.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
using Json = nlohmann::ordered_json;

namespace {
constexpr double pi = 3.141592653589793;
constexpr double degree = pi / 180;

double millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

bool sameTransform(const aether::Transform& a, const aether::Transform& b) {
    return a.position == b.position && a.rotationRad == b.rotationRad && a.scale == b.scale;
}

bool sameMedium(const aether::MediumSettings& a, const aether::MediumSettings& b) {
    return a.wind == b.wind && a.swirl == b.swirl && a.swirlSizeM == b.swirlSizeM &&
           a.swirlSeconds == b.swirlSeconds && a.pushFade == b.pushFade && a.decay == b.decay &&
           a.maxDensity == b.maxDensity && a.atmosphere == b.atmosphere &&
           a.atmosphereGradient == b.atmosphereGradient && a.atmosphereReferenceY == b.atmosphereReferenceY &&
           a.seed == b.seed;
}

/// Whether any track of the object (or of the camera, with an empty id) jumps within (from, to].
bool jumps(const PreviewScene& scene, TrackTarget target, std::string_view object, double from, double to) {
    for (const SceneTrack& t : scene.tracks) {
        if (t.target == target && (target == TrackTarget::Camera || t.object == object) &&
            trackJumps(t, from, to)) {
            return true;
        }
    }
    return false;
}

std::optional<ProbeCell> cellOf(const aether::GridMap& map, WorldPoint p) {
    if (!map.valid()) {
        return std::nullopt;
    }
    const WorldPoint c = map.toCells(p);
    ProbeCell cell;
    cell.map = map;
    cell.i = int(std::floor(c.x));
    cell.j = int(std::floor(c.y));
    cell.inside = cell.i >= 0 && cell.j >= 0 && cell.i < map.size.width && cell.j < map.size.height;
    return cell;
}
} // namespace

aether::ViewState sceneView(const SceneCamera& camera) {
    aether::ViewState view;
    view.camera.center = camera.centre;
    view.camera.zoom = camera.zoom;
    view.viewport = {camera.viewportWidth, camera.viewportHeight, camera.viewportWidth,
                     camera.viewportHeight};
    return view;
}

std::uint64_t sceneLightId(std::string_view lightId) {
    return contentHash(lightId) & ~(std::uint64_t{1} << 63);
}

Json historyJson(const PreviewScene& scene, bool obstaclesOn) {
    // What Aether simulates depends on: instances and everything they hang on, colliding obstacles and
    // everything they hang on, the camera (the simulated area), the medium's settings, events, seeds, dt.
    PreviewScene h = scene;
    h.name.clear();
    h.scaleNote.clear();
    h.background = {};
    h.durationSeconds = 0;
    h.extras = Json::object();
    h.fog.visible = true;
    h.fog.look = {};
    h.fog.extras = Json::object();

    std::set<std::string, std::less<>> keep;
    for (const SceneInstance& in : scene.instances) {
        keep.insert(in.id);
    }
    for (const SceneObstacle& o : scene.obstacles) {
        if (obstaclesOn && o.enabled && o.roles.collision) {
            keep.insert(o.id);
        }
    }
    // Parents of what is kept are kept (their poses move it).
    for (bool grew = true; grew;) {
        grew = false;
        auto addParent = [&](const std::string& id, const std::string& parent) {
            if (keep.count(id) != 0 && !parent.empty() && keep.insert(parent).second) {
                grew = true;
            }
        };
        for (const SceneInstance& in : scene.instances) {
            addParent(in.id, in.parent);
        }
        for (const SceneObstacle& o : scene.obstacles) {
            addParent(o.id, o.parent);
        }
        for (const SceneLight& l : scene.lights) {
            addParent(l.id, l.parent);
        }
    }
    h.obstacles.clear();
    for (const SceneObstacle& o : scene.obstacles) {
        if (keep.count(o.id) == 0) {
            continue;
        }
        SceneObstacle kept;
        kept.id = o.id;
        kept.pose = o.pose;
        kept.parent = o.parent;
        kept.enabled = o.enabled;
        kept.roles = {.rhrcOccluder = false,
                      .transmission = 0,
                      .collision = o.roles.collision && obstaclesOn,
                      .frontMask = false,
                      .cast3DShadows = false};
        kept.colour = {};
        if (kept.roles.collision && o.enabled) {
            kept.shape = o.shape;
        }
        h.obstacles.push_back(std::move(kept));
    }
    h.lights.clear();
    for (const SceneLight& l : scene.lights) {
        if (keep.count(l.id) == 0) {
            continue;
        }
        SceneLight kept;
        kept.id = l.id;
        kept.pose = l.pose;
        kept.parent = l.parent;
        h.lights.push_back(std::move(kept));
    }
    for (SceneInstance& in : h.instances) {
        in.extras = Json::object();
    }
    h.tracks.clear();
    for (const SceneTrack& t : scene.tracks) {
        const bool pose = t.property == TrackProperty::Position || t.property == TrackProperty::RotationDeg;
        const bool counts = t.target == TrackTarget::Camera || t.target == TrackTarget::Fog ||
                            t.target == TrackTarget::Instance || (pose && keep.count(t.object) != 0);
        if (counts) {
            SceneTrack kept = t;
            kept.extras = Json::object();
            for (TrackKey& key : kept.keys) {
                key.extras = Json::object();
            }
            h.tracks.push_back(std::move(kept));
        }
    }
    for (SceneEvent& e : h.events) {
        e.extras = Json::object();
    }
    return sceneJson(h);
}

std::uint64_t RunScenario::historyKey() const {
    Hasher h;
    h.add(std::string_view("michelson-morley.run/1"));
    for (const EffectText& e : effects) {
        h.add(e.id).add(std::uint64_t(e.revision != 0 ? e.revision : contentHash(e.text)));
    }
    for (const LiveRevision& r : liveRevisions) {
        h.add(std::uint64_t(r.step)).add(r.effect.id);
        h.add(std::uint64_t(r.effect.revision != 0 ? r.effect.revision : contentHash(r.effect.text)));
    }
    h.add(historyJson(scene, obstacles).dump());
    for (const double keep : simulation.keep) {
        h.add(keep);
    }
    h.add(std::uint64_t(simulation.frameBlending)).add(std::uint64_t(simulation.subEmitterDepth));
    h.add(std::uint64_t(simulation.medium));
    h.add(std::uint64_t(simulation.mediumDensity.width)).add(std::uint64_t(simulation.mediumDensity.height));
    h.add(std::uint64_t(simulation.mediumVelocity.width))
        .add(std::uint64_t(simulation.mediumVelocity.height));
    h.add(maskCellM).add(std::uint64_t(obstacles));
    for (const PreviewEvent& e : previewEvents) {
        h.add(std::uint64_t(e.step)).add(std::uint64_t(e.action)).add(e.instance);
    }
    for (const PreviewOverride& o : overrides) {
        h.add(o.instance).add(o.parameter).add(o.value);
    }
    return h.value();
}

RunScenario makeScenario(PreviewScene scene, std::vector<EffectText> effects, QualityChoice quality) {
    RunScenario r;
    for (EffectText& e : effects) {
        if (e.revision == 0) {
            e.revision = contentHash(e.text);
        }
    }
    r.effects = std::move(effects);
    r.quality = quality;
    // The simulation's quality and the masks' cell as the game would have them at the reference viewport:
    // the preview's own output size never enters the history.
    const aether::ViewState view = sceneView(scene.camera);
    const aether::TargetPlan plan =
        aether::planTargets(quality.budget(), {view.viewport.pixelWidth, view.viewport.pixelHeight},
                            aether::visibleRect(view), scene.marginM, quality.step);
    r.simulation = plan.simulation;
    r.simulation.medium = scene.fog.simulate;
    r.maskCellM = maskCellFor(plan);
    r.scene = std::move(scene);
    return r;
}

PreviewRun::PreviewRun(RunCallbacks callbacks) : calls(std::move(callbacks)) {}

PreviewRun::~PreviewRun() = default;

double PreviewRun::seconds() const {
    return active ? double(k) * active->scene.stepSeconds : 0;
}

bool PreviewRun::setScenario(std::shared_ptr<const RunScenario> scenario) {
    if (!scenario) {
        return false;
    }
    const std::uint64_t key = scenario->historyKey();
    if (effects && key == activeKey) {
        active = std::move(scenario); // only optical parts changed: the state stays
        return false;
    }
    active = std::move(scenario);
    activeKey = key;
    newWorld();
    return true;
}

void PreviewRun::restart() {
    if (active) {
        newWorld();
    }
}

void PreviewRun::newWorld() {
    const PreviewScene& scene = active->scene;
    effects.reset();
    library = std::make_unique<aether::EffectLibrary>(calls.contentRoot, calls.images);
    reports.clear();
    runNotes.clear();
    // Effects that start other effects need those staged first; the refused ones get a second try, as
    // EffectLibrary::stageFolder does.
    for (const EffectText& e : active->effects) {
        reports.push_back(library->stage(e.text, e.source.empty() ? e.id : e.source));
    }
    for (std::size_t i = 0; i < reports.size(); ++i) {
        if (!reports[i].accepted) {
            const EffectText& e = active->effects[i];
            aether::StageReport again = library->stage(e.text, e.source.empty() ? e.id : e.source);
            if (again.accepted) {
                reports[i] = std::move(again);
            }
        }
    }
    library->commit();
    for (const SceneInstance& in : scene.instances) {
        if (!library->find(in.effect)) {
            runNotes.push_back("instance " + in.id + ": effect " + in.effect +
                               " is not loaded (missing or refused); the scene runs without it");
        }
    }

    const SceneState start = sceneStateAt(scene, 0);
    aether::SystemSettings settings;
    settings.stepSeconds = scene.stepSeconds;
    settings.maxSteps = 1; // the run gives exactly one step's time per frame
    settings.recordBirths = true;
    settings.restartChangedLayouts = true;
    settings.medium = start.medium;
    effects = std::make_unique<aether::EffectSystem>(*library, settings);
    effects->setQuality(active->simulation);
    configured = start.medium;

    schedule = sceneSchedule(scene, std::numeric_limits<std::int64_t>::max());
    nextAction = 0;
    instances.assign(scene.instances.size(), {});
    appliedLog.clear();
    stepStats = {};
    stepMasks.clear();
    renderMasks.clear();
    k = 0;
    frames = 0;

    // One paused frame at step 0: the quality takes effect and the medium is placed for the first view, so a
    // render at step 0 (itself a paused frame) changes nothing that follows.
    lastView = sceneView(start.camera);
    aether::FrameContext context;
    context.frame = ++frames;
    context.elapsedSeconds = 0;
    context.paused = true;
    context.previous = context.current = lastView;
    context.marginM = scene.marginM;
    effects->beginFrame(context, {});
}

aether::Transform PreviewRun::transformOf(int instance, int activation, const SceneState& state) const {
    const SceneInstance& in = active->scene.instances[std::size_t(instance)];
    const InstanceState& is = instances[std::size_t(instance)];
    const ScenePose pose = is.frozen ? *is.frozen : state.instances[std::size_t(instance)];
    aether::Transform t;
    t.position = {pose.position.x + activation * in.repeat.offset.x,
                  pose.position.y + activation * in.repeat.offset.y};
    t.rotationRad = pose.rotationDeg * degree;
    t.scale = state.instanceScale[std::size_t(instance)];
    return t;
}

void PreviewRun::startActivation(int instance, int activation, const SceneState& state) {
    const PreviewScene& scene = active->scene;
    const SceneInstance& in = scene.instances[std::size_t(instance)];
    InstanceState& is = instances[std::size_t(instance)];
    const aether::Transform at = transformOf(instance, activation, state);
    const aether::Handle h =
        effects->create(in.effect, at, activationSeed(instanceSeed(scene, in), activation));
    if (!h) {
        appliedLog.back().done = false;
        return;
    }
    // Value sources in order: the definition's default, the scene's override, the preview's override.
    for (const auto& [name, value] : in.parameters) {
        effects->setParameter(h, name, value);
    }
    for (const PreviewOverride& o : active->overrides) {
        if (o.instance == in.id) {
            effects->setParameter(h, o.parameter, o.value);
        }
    }
    effects->start(h);
    if (in.end == EndRule::Natural) {
        effects->release(h); // it ends by itself; its handle goes stale then
    }
    is.activations.push_back({h, activation, at});
}

std::vector<aether::LightSource> PreviewRun::sceneSources(const PreviewScene& scene,
                                                          const SceneState& state) const {
    std::vector<aether::LightSource> sources;
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        const SceneLight& l = scene.lights[i];
        if (!l.enabled) {
            continue;
        }
        const ScenePose& pose = state.lights[i];
        aether::LightSource s;
        s.id = sceneLightId(l.id);
        s.shape = l.shape;
        s.position = pose.position;
        s.to = placePoint(pose, l.to);
        s.radius = l.radiusM;
        s.halfSize = l.halfSize;
        s.colour = l.colour;
        s.intensity = state.lightIntensity[i];
        s.directional = l.directional;
        s.directionRad = pose.rotationDeg * degree;
        s.apertureRad = l.apertureDeg * degree;
        s.housingM = l.housingM;
        s.opaque = l.opaque;
        sources.push_back(s);
    }
    return sources;
}

std::vector<MaskSource> PreviewRun::maskSources(const PreviewScene& scene, const SceneState& state,
                                                bool light) const {
    std::vector<MaskSource> sources;
    if (!active->obstacles) {
        return sources;
    }
    for (std::size_t i = 0; i < scene.obstacles.size(); ++i) {
        const SceneObstacle& o = scene.obstacles[i];
        if (!o.enabled) {
            continue;
        }
        MaskSource s;
        s.parts = solidParts(o.shape, state.obstacles[i]);
        s.light = light && o.roles.rhrcOccluder;
        s.transmission = o.roles.transmission;
        s.collision = o.roles.collision;
        s.front = o.roles.frontMask;
        sources.push_back(std::move(s));
    }
    return sources;
}

aether::GridMap PreviewRun::maskMapFor(const aether::ViewState& view) const {
    return maskGrid(aether::visibleRect(view).expanded(active->scene.marginM), active->maskCellM);
}

void PreviewRun::runStep() {
    const PreviewScene& scene = active->scene;
    const double dt = scene.stepSeconds;
    const double t0 = double(k) * dt, t1 = double(k + 1) * dt;
    const SceneState state = sceneStateAt(scene, t1);
    bool cut = false;

    // 1. Revisions applied live at this frame boundary.
    for (const LiveRevision& r : active->liveRevisions) {
        if (r.step == k) {
            reports.push_back(
                library->stage(r.effect.text, r.effect.source.empty() ? r.effect.id : r.effect.source));
        }
    }

    // 2. The scene's actions and the preview's events due in this step.
    for (; nextAction < schedule.size() && schedule[nextAction].step <= k; ++nextAction) {
        const ScheduledAction& a = schedule[nextAction];
        if (a.step < k) {
            continue;
        }
        const std::string id = a.instance >= 0 ? scene.instances[std::size_t(a.instance)].id : std::string();
        appliedLog.push_back({k, a.kind, id, a.activation, a.source, true});
        if (a.kind == ScheduledAction::Kind::CameraCut) {
            cut = true;
            continue;
        }
        InstanceState& is = instances[std::size_t(a.instance)];
        if (is.removed) {
            appliedLog.back().done = false; // Remove Instance took its future events away
            continue;
        }
        if (a.kind == ScheduledAction::Kind::Start) {
            startActivation(a.instance, a.activation, state);
            continue;
        }
        for (const Activation& act : is.activations) {
            if ((a.activation < 0 || act.ordinal == a.activation) && effects->alive(act.handle)) {
                if (a.kind == ScheduledAction::Kind::Stop) {
                    effects->stop(act.handle);
                } else {
                    effects->kill(act.handle);
                }
            }
        }
    }
    for (const PreviewEvent& e : active->previewEvents) {
        if (e.step != k) {
            continue;
        }
        const int i = instanceIndex(scene, e.instance);
        if (i < 0) {
            continue;
        }
        InstanceState& is = instances[std::size_t(i)];
        const bool remove = e.action == PreviewAction::RemoveInstance;
        appliedLog.push_back({k, remove ? ScheduledAction::Kind::Kill : ScheduledAction::Kind::Stop,
                              e.instance, -1, remove ? "preview: Remove Instance" : "preview: Stop Emission",
                              true});
        for (const Activation& act : is.activations) {
            if (effects->alive(act.handle)) {
                remove ? effects->kill(act.handle) : effects->stop(act.handle);
            }
        }
        is.removed = is.removed || remove;
    }

    // 3. Parents that ended, then transforms and parameters at the step's end.
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        const SceneInstance& in = scene.instances[i];
        InstanceState& is = instances[i];
        const int parent = instanceIndex(scene, in.parent);
        if (parent >= 0 && !is.parentHandled) {
            const InstanceState& ps = instances[std::size_t(parent)];
            const bool started = !ps.activations.empty();
            const bool allEnded =
                started && std::all_of(ps.activations.begin(), ps.activations.end(),
                                       [&](const Activation& a) { return effects->ended(a.handle); });
            if (allEnded) {
                is.parentHandled = true;
                if (in.onParentEnd == DetachRule::Stay) {
                    is.frozen = sceneStateAt(scene, t0).instances[i];
                }
                for (const Activation& act : is.activations) {
                    if (in.onParentEnd == DetachRule::Stop && effects->alive(act.handle)) {
                        effects->stop(act.handle);
                    } else if (in.onParentEnd == DetachRule::Kill && effects->alive(act.handle)) {
                        effects->kill(act.handle);
                    }
                }
            }
        }
        const bool jump = jumps(scene, TrackTarget::Instance, in.id, t0, t1) ||
                          (!in.parent.empty() && (jumps(scene, TrackTarget::Obstacle, in.parent, t0, t1) ||
                                                  jumps(scene, TrackTarget::Light, in.parent, t0, t1) ||
                                                  jumps(scene, TrackTarget::Instance, in.parent, t0, t1)));
        for (Activation& act : is.activations) {
            if (!effects->alive(act.handle)) {
                continue;
            }
            aether::Transform at = transformOf(int(i), act.ordinal, state);
            at.velocity = jump ? WorldPoint{}
                               : WorldPoint{(at.position.x - act.sent.position.x) / dt,
                                            (at.position.y - act.sent.position.y) / dt};
            if (!sameTransform(at, act.sent) || jump) {
                effects->setTransform(act.handle, at, jump);
                act.sent = at;
            }
        }
        for (const auto& [index, parameter] : state.parameters) {
            if (index != int(i)) {
                continue;
            }
            auto sent = std::find_if(is.sentParameters.begin(), is.sentParameters.end(),
                                     [&](const auto& p) { return p.first == parameter.first; });
            if (sent != is.sentParameters.end() && sent->second == parameter.second) {
                continue;
            }
            for (const Activation& act : is.activations) {
                if (effects->alive(act.handle)) {
                    effects->setParameter(act.handle, parameter.first, parameter.second);
                }
            }
            if (sent == is.sentParameters.end()) {
                is.sentParameters.push_back(parameter);
            } else {
                sent->second = parameter.second;
            }
        }
    }

    // 4. The camera, the medium's settings and the collision mask at the step's end.
    const aether::ViewState view = sceneView(state.camera);
    cut = cut || jumps(scene, TrackTarget::Camera, "", t0, t1);
    if (!sameMedium(state.medium, configured)) {
        effects->medium().configure(state.medium);
        configured = state.medium;
    }
    const std::vector<MaskSource> sources = maskSources(scene, state, false);
    const ObstacleMasks& masks =
        stepMasks.get(sources, maskMapFor(view), {.light = false, .collision = true, .front = false});
    const std::vector<aether::LightSource> lights = sceneSources(scene, state);

    // 5. One fixed step.
    aether::FrameContext context;
    context.frame = ++frames;
    context.elapsedSeconds = dt;
    context.previous = lastView;
    context.current = view;
    context.cameraCut = cut;
    context.marginM = scene.marginM;
    aether::FrameInputs inputs;
    inputs.sources = lights;
    inputs.obstacles = masks.obstacles(context.frame);
    effects->beginFrame(context, inputs);
    stepStats = effects->telemetry();
    lastView = view;
    ++k;
}

SeekOutcome PreviewRun::seek(std::int64_t target, const SeekProgress& progress) {
    SeekOutcome outcome;
    if (!active) {
        return outcome;
    }
    target = std::max<std::int64_t>(0, target);
    const auto start = std::chrono::steady_clock::now();
    if (target < k) {
        newWorld();
        outcome.replayed = true;
    }
    const std::int64_t from = k;
    while (k < target) {
        if (progress && !progress(k - from, target - from)) {
            outcome.aborted = true;
            break;
        }
        runStep();
        ++outcome.steps;
    }
    outcome.reached = k;
    outcome.cpuMs = millisecondsSince(start);
    pendingStepsMs += outcome.cpuMs;
    pendingSteps += outcome.steps;
    return outcome;
}

std::shared_ptr<const PreviewFrame> PreviewRun::render(const RenderRequest& request,
                                                       const PreviewScene* optical) {
    auto frame = std::make_shared<PreviewFrame>();
    if (!active || !effects) {
        frame->notes.push_back("no scenario");
        return frame;
    }
    const PreviewScene& history = active->scene;
    const PreviewScene& look = optical ? *optical : history;
    const double t = double(k) * history.stepSeconds;
    // The camera belongs to the history (it placed the medium); lights, obstacles and fog look may come from
    // a newer scene (Inspect Lighting).
    const aether::ViewState view = sceneView(sceneStateAt(history, t).camera);
    const SceneState state = sceneStateAt(look, t);
    frame->step = k;
    frame->seconds = t;
    frame->historyKey = activeKey;
    frame->inspected = optical != nullptr;
    frame->background = look.background;
    frame->cpu.stepsMs = pendingStepsMs;
    frame->cpu.steps = pendingSteps;
    pendingStepsMs = 0;
    pendingSteps = 0;

    // Optical masks and sources at this moment.
    auto started = std::chrono::steady_clock::now();
    std::vector<MaskSource> sources = maskSources(look, state, request.rhrcOcclusion);
    if (optical) {
        // Collisions stay the history's: the kept state was simulated against them.
        for (MaskSource& s : sources) {
            s.collision = false;
        }
        for (MaskSource& s : maskSources(history, sceneStateAt(history, t), false)) {
            s.front = false;
            if (s.collision) {
                sources.push_back(std::move(s));
            }
        }
    }
    const ObstacleMasks& masks = renderMasks.get(sources, maskMapFor(view));
    frame->maskMap = masks.map;
    frame->maskDirty = masks.dirty;
    for (std::size_t i = 0; i < look.obstacles.size(); ++i) {
        const SceneObstacle& o = look.obstacles[i];
        if (o.enabled && o.visible) {
            frame->silhouettes.push_back({solidParts(o.shape, state.obstacles[i]), o.colour});
        }
    }
    const std::vector<aether::LightSource> lights =
        request.sceneLights ? sceneSources(look, state) : std::vector<aether::LightSource>{};
    frame->cpu.masksMs = millisecondsSince(started);

    // A paused frame: what is drawn now, with these inputs; no step, no birth, no push.
    started = std::chrono::steady_clock::now();
    aether::FrameContext context;
    context.frame = ++frames;
    context.paused = true;
    context.previous = context.current = view;
    context.marginM = history.marginM;
    context.output = request.output;
    aether::FrameInputs inputs;
    inputs.sources = lights;
    const aether::Obstacles obstacles = masks.obstacles(context.frame);
    inputs.obstacles = obstacles;
    const aether::FrameProducts& shown = effects->beginFrame(context, inputs);
    frame->renderFrame = effects->telemetry();
    aether::FrameProducts filtered;
    const aether::FrameProducts* products = &shown;
    if (!request.effectLights || !request.directParticles || !request.prerendered) {
        filtered = shown;
        if (!request.effectLights) {
            std::erase_if(filtered.sources,
                          [](const aether::LightSource& s) { return (s.id >> 63) != 0; }); // effect lights
            for (aether::FieldSplat& s : filtered.splats) {
                s.emission = {};
            }
        }
        if (!request.directParticles) {
            filtered.sprites.clear();
            filtered.ribbons.clear();
        } else if (!request.prerendered) {
            std::erase_if(filtered.sprites, [](const aether::SpriteInstance& s) { return s.texture >= 0; });
        }
        products = &filtered;
    }
    frame->cpu.frameMs = millisecondsSince(started);

    // The plan for this output, and the CPU reference.
    const QualityChoice& pictureQuality = request.picture ? *request.picture : active->quality;
    aether::Budget pictureBudget = pictureQuality.budget();
    pictureBudget.transferLimit = request.transferLimit;
    frame->plan = aether::planTargets(pictureBudget, request.output, aether::visibleRect(view),
                                      history.marginM, pictureQuality.step);
    if (request.picture && (request.picture->profile != active->quality.profile ||
                            request.picture->step != active->quality.step)) {
        frame->notes.push_back(
            std::string("picture planned at ") + aether::profileName(pictureQuality.profile) + " step " +
            std::to_string(pictureQuality.step) + "; the simulation runs at " +
            aether::profileName(active->quality.profile) + " step " + std::to_string(active->quality.step));
    }
    aether::ReferenceSettings settings;
    settings.look = look.fog.look;
    settings.fog = look.fog.visible ? request.fog : aether::FogMode::None;
    settings.thinKeep = request.thinKeep;
    settings.keepViews =
        request.keepViews || request.channel != aether::View::Final || request.probe.has_value();
    settings.sampler = calls.sampler;
    bool drawn = false;
    if (request.renderer == Renderer::Gpu) {
        if (!calls.gpu) {
            frame->notes.push_back(
                "GPU asked for, but this run has no GPU renderer: drawn by the CPU reference");
        } else if (!gpuShowsChannel(request.channel)) {
            frame->notes.push_back(std::string("the GPU path does not keep the ") +
                                   aether::viewName(request.channel) +
                                   " channel: this frame is drawn by the CPU reference");
        } else {
            GpuFrameResult gpu =
                calls.gpu({.plan = frame->plan,
                           .products = *products,
                           .obstacles = obstacles,
                           .system = *effects,
                           .settings = settings,
                           .stepSeconds = history.stepSeconds,
                           .timePasses = request.timePasses,
                           .timeMedium = request.timeMedium,
                           .reuseLighting = request.reuseLighting,
                           .localLights = request.localLights,
                           .display = settings.keepViews || request.timePasses || request.timeMedium
                                          ? nullptr
                                          : request.gpuDisplay.get(),
                           .silhouettes = frame->silhouettes,
                           .background = frame->background,
                           .maskSources = sources});
            if (gpu.ok) {
                frame->gpuPicture = std::move(gpu.gpuPicture);
                frame->reference = std::move(gpu.reference);
                frame->renderer = Renderer::Gpu;
                frame->gpu = std::move(gpu.times);
                for (const std::string& note : gpu.notes) {
                    frame->notes.push_back("GPU: " + note);
                }
                drawn = true;
            } else {
                frame->notes.push_back("the GPU path failed (" + gpu.error + "): drawn by the CPU reference");
            }
        }
    }
    if (!drawn) {
        started = std::chrono::steady_clock::now();
        frame->reference =
            aether::renderReference(frame->plan, *products, obstacles, &effects->medium(), settings);
        frame->cpu.renderMs = millisecondsSince(started);
    }
    started = std::chrono::steady_clock::now();
    frame->channelView = request.channel;
    if (request.channel != aether::View::Final) {
        frame->channel = aether::viewImage(frame->reference, request.channel, &effects->medium());
    }
    frame->cpu.viewMs = millisecondsSince(started);

    // Reports.
    aether::reportPlan(frame->plan, frame->telemetry);
    frame->telemetry.simulation = stepStats;
    if (frame->cpu.steps > 0) {
        frame->telemetry.cpuMs.simulation = frame->cpu.stepsMs / frame->cpu.steps;
    }
    const auto& records = effects->records();
    for (const aether::EffectSystem::Record& r : records) {
        if (r.what == 'b') {
            ++frame->records.births;
            frame->records.kept += r.kept ? 1 : 0;
        } else if (r.what == 'e') {
            ++frame->records.eventsFired;
        } else if (r.what == 'x') {
            ++frame->records.eventsRefused;
        }
    }
    // Aether counts steps from 1 in a new world: our step k -> k + 1 is its step k + 1.
    for (auto it = records.rbegin(); it != records.rend() && std::int64_t(it->step) == k; ++it) {
        frame->records.lastStep.insert(frame->records.lastStep.begin(), *it);
    }
    if (optical) {
        frame->notes.push_back(
            "Inspect Lighting: lights, optical masks and the fog's look of the edited scene "
            "over the kept state; collisions and flow keep the history's geometry until "
            "Replay Scene");
    }
    if (!frame->reference.transferRan && settings.fog == aether::FogMode::Transfer) {
        frame->notes.push_back("light transfer off: " +
                               (frame->plan.transferOff.empty()
                                    ? (frame->plan.transferOn ? "no emitters" : "not planned")
                                    : frame->plan.transferOff));
    }
    if (settings.fog == aether::FogMode::None && request.fog != aether::FogMode::None) {
        frame->notes.push_back("the scene hides the fog");
    }
    frame->notes.insert(frame->notes.end(), runNotes.begin(), runNotes.end());

    // The probe: raw values of every grid under one plane point.
    if (request.probe) {
        const WorldPoint p = *request.probe;
        ProbeReading r;
        r.world = p;
        r.step = k;
        r.frame = context.frame;
        const aether::ReferenceFrame& ref = frame->reference;
        if (auto c = cellOf(ref.map, p)) {
            r.output = *c;
            if (c->inside && ref.output.size.cells() != 0) {
                r.outputValue = ref.output.at(c->i, c->j);
            }
        }
        if (auto c = cellOf(ref.transfer.map, p)) {
            r.transfer = *c;
            if (c->inside && ref.transfer.image.size().cells() != 0) {
                r.emission = ref.transfer.image.emission.at(c->i, c->j);
                r.transmittance = ref.transfer.image.transmittance.at(c->i, c->j);
                // Each grid on its own: the GPU path keeps no transfer density.
                const aether::GridSize size = ref.transfer.map.size;
                if (ref.transfer.coverage.size == size) {
                    r.coverage = ref.transfer.coverage.at(c->i, c->j);
                }
                if (ref.transfer.density.size == size) {
                    r.transferDensity = ref.transfer.density.at(c->i, c->j);
                }
                if (ref.transfer.instant.size == size) {
                    r.instantDensity = ref.transfer.instant.at(c->i, c->j);
                }
                if (ref.light.size == ref.transfer.map.size) {
                    r.light = ref.light.at(c->i, c->j);
                }
            }
        }
        const aether::Medium& medium = effects->medium();
        if (auto c = cellOf(medium.densityGrid().map, p)) {
            r.density = *c;
        }
        r.mediumDensity = medium.densityAt(p);
        r.velocity = medium.velocityAt(p);
        if (auto c = cellOf(masks.map, p)) {
            r.mask = *c;
        }
        if (masks.light.size.cells() != 0) {
            r.lightMask = masks.lightAt(p);
        }
        if (masks.collision.size.cells() != 0) {
            r.collisionMask = masks.collisionAt(p);
        }
        if (masks.front.size.cells() != 0) {
            r.frontMask = masks.frontAt(p);
        }
        frame->probe = r;
    }
    return frame;
}

const char* rendererName(Renderer renderer) {
    return renderer == Renderer::Gpu ? "GPU" : "CPU reference";
}

bool gpuShowsChannel(aether::View channel) {
    switch (channel) {
    case aether::View::Final:
    case aether::View::Emission:
    case aether::View::Coverage:
    case aether::View::Transmittance:
    case aether::View::Light:
    case aether::View::Film:
    case aether::View::Velocity:
    case aether::View::Bloom:
        return true;
    case aether::View::Density: // the transfer's density is not read back
    case aether::View::Sharp:
    case aether::View::Soft:
        return false;
    }
    return false;
}

const std::vector<UnavailableFeature>& unavailableFeatures() {
    static const std::vector<UnavailableFeature> list = {
        {"GPU timer queries",
         "SDL GPU has none: GPU times are fence times (submission until the fence signalled), an upper "
         "bound of the GPU's work, and Aether's Telemetry::gpuMs stays empty",
         "timestamp queries in SDL GPU (or the renderer backend) filling prkos::aether::Telemetry::gpuMs"},
        {"GPU particles and a GPU-owned medium",
         "the GPU path draws frames of the CPU simulation: particles and the medium are simulated on the "
         "CPU; the medium's GPU step is timed from the CPU state, particleStep.comp does not run",
         "particle curves over life on the GPU and a medium kept on the GPU from frame to frame"},
        {"Shapes on the GPU", "obstacle shapes are not drawn into masks on the GPU: the preview gives masks",
         "a GPU rasteriser for prkos::aether::ObstacleShape"},
        {"3D shadows and alsoIn3D lamps", "no 3D renderer is connected to the preview",
         "a renderer link for LightDef::alsoIn3D lamps and SceneObstacle cast3DShadows geometry"},
        {"Separate particle collision and flow blocking",
         "Aether has one collision mask for particles and medium",
         "separate masks in prkos::aether::Obstacles (e.g. `particles` and `flow` instead of `collision`)"},
        {"Local fog regions", "the atmosphere is global (MediumSettings::atmosphere and its gradient)",
         "a base density input per region or mask (e.g. MediumSettings::regions or a host density mask)"},
        {"Freeze particles while the medium runs",
         "a paused frame stops everything; Freeze Particles is a pause",
         "EffectSystem: a flag that steps the medium without moving particles (e.g. "
         "FrameContext::freezeParticles)"},
        {"Host-driven medium", "only effects' medium events push the medium",
         "a public way to add prkos::aether::MediumPush values per frame (e.g. FrameInputs::pushes)"},
        {"Temporal filter and upsampling switches",
         "the CPU reference has no temporal filter and always upsamples "
         "the light along edges; the Light channel shows the raw grid 1:1",
         "a switch in prkos::aether::ReferenceSettings for upsampling, and a temporal filter to switch"},
        {"Transfer resolution alone",
         "Budget has a profile but no transfer size of its own; the 11.3 experiment "
         "uses Low, Medium and Ultra, which change other scales too",
         "prkos::aether::Budget::transferSize (or a ProfileSpec override for planTargets)"},
        {"State cache for seeking", "Aether exposes no snapshot; going back replays from step 0",
         "EffectSystem::snapshot()/restore() covering instances, particles, pending events, medium and time"},
        {"Restarting a world in place",
         "EffectSystem::resetWorld keeps the system time, step counter and serials; "
         "the preview builds a new EffectSystem for a replay",
         "EffectSystem::resetWorld resetting systemTime, steps and serials (or a documented restart())"},
        {"Initial parameter values",
         "EffectSystem::create takes no parameters: an override set at creation eases "
         "from the default when the parameter eases",
         "EffectSystem::create(id, at, seed, initialParameters)"},
        {"Textured splats on the CPU", "the CPU reference spreads splats as soft discs, not texture-shaped",
         "the GPU splat pass (planGpu) or textured splats in prkos::aether::rasteriseTransfer"},
        {"Distortion and depth passes", "Aether has none", "distortion and depth passes in Aether"},
        {"Engine version in captures",
         "prkos::printBuildInfo only prints it; captures take what the app passes",
         "a function returning the engine's version text (e.g. prkos::engineVersion())"},
    };
    return list;
}
} // namespace michelsonMorley
