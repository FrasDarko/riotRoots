#include "atlas/state.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace atlas {
bool Input::capture(const SDL_Event& event, bool keyboard, bool mouse) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        keys.fill(false);
        buttons.fill(false);
    }
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
        const auto key = size_t(event.key.scancode);
        if (key >= keys.size()) {
            return false;
        }
        if (event.type == SDL_EVENT_KEY_DOWN) {
            if (!event.key.repeat) {
                keys[key] = keyboard;
            }
            return keys[key];
        }
        const bool held = keys[key];
        keys[key] = false;
        return held;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        return buttons[event.button.button] = mouse;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        auto& held = buttons[event.button.button];
        bool result = held;
        held = false;
        return result;
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_WHEEL) {
        return mouse || std::ranges::any_of(buttons, [](bool x) { return x; });
    }
    return keyboard && (event.type == SDL_EVENT_TEXT_INPUT || event.type == SDL_EVENT_TEXT_EDITING);
}
Runtime::State::State(Runtime& runtime)
    : window(runtime.window), renderer(runtime.renderer), assets(runtime.assets), target(runtime.target),
      controls(runtime.epoch), recorder("atlas-captures") {
    air = runtime.atmosphere;
    const auto name = runtime.level.generic_u8string();
    level.current.assign(name.begin(), name.end());
#ifdef PRKOS_ATLAS_DEEP
    gpu = static_cast<GpuFeed*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), gpuProperty, nullptr));
#endif
}
Runtime::Runtime(SDL_Window* w, SDL_Renderer* r, const std::filesystem::path& root, double ms,
                 std::string_view startup, const std::filesystem::path& currentLevel,
                 prkos::render::Atmosphere* atmosphereValue)
    : window(w), renderer(r), assets(root), level(currentLevel), target(ms), atmosphere(atmosphereValue) {
    static Id serial = 0;
    epoch = ++serial;
    if (!startup.empty()) {
        wake(startup);
    }
}
Runtime::~Runtime() = default;
Runtime::State::~State() {
    updateTitle(false);
    if (gpu) {
        gpu->frame = -1;
    }
}
void Runtime::State::updateTitle(bool recording) {
    if (recording == recordingTitle.has_value() || (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN)) {
        return;
    }
    if (recording) {
        recordingTitle = SDL_GetWindowTitle(window);
        SDL_SetWindowTitle(window, ("REC | " + *recordingTitle).c_str());
    } else {
        SDL_SetWindowTitle(window, recordingTitle->c_str());
        recordingTitle.reset();
    }
}
void Runtime::State::open(bool yes) {
    left = right = bottom = yes;
    if (yes) {
        garden = garden || std::exchange(gardenKept, false);
    } else {
        gardenKept = std::exchange(garden, false);
    }
    placement = Placement::None;
    hud = false;
    if (yes && !context) {
        memory.start();
        context = std::make_unique<toolkit::UiContext>(window, renderer);
    }
}
void Runtime::wake(std::string_view startup) {
    if (!state) {
        state = std::make_unique<State>(*this);
    }
    if (startup == "record") {
        state->recorder.arm(true);
        return;
    }
    state->open(true);
#ifdef PRKOS_ATLAS_BRIDGE
    if (SDL_getenv("PRKOS_ATLAS_LIVE") && std::string_view(SDL_getenv("PRKOS_ATLAS_LIVE")) == "1" &&
        !state->bridge) {
        state->bridge = std::make_unique<Bridge>();
    }
#endif
    if (startup == "stress") {
        // The fixed-frame command-line run starts after compilation of the GPU pipelines.
        state->prepareLighting(true);
        state->requestStress = true;
    }
    if (startup == "scenario") {
        state->scenario = true;
    }
    if (startup == "rhizome") {
        state->left = state->right = state->bottom = false;
        state->garden = true;
    }
    if (startup == "hud") {
        state->open(false);
        state->hud = true;
    }
}
RhizomeConsole& Runtime::rhizome() {
    if (!state->rhizome) {
        state->rhizome = std::make_unique<RhizomeConsole>(assets, surfaceSource);
    }
    return *state->rhizome;
}
void Runtime::follow(const std::filesystem::path& recipe, double seconds, std::string_view look) {
    if (!state) {
        state = std::make_unique<State>(*this);
    }
    rhizome().show(recipe, seconds);
    rhizome().look(look);
}
std::span<const paint::LineSpan> Runtime::lines() const {
    return state && state->rhizome ? state->rhizome->spans() : std::span<const paint::LineSpan>{};
}
bool Runtime::active() const {
    return bool(state);
}
bool Runtime::panels() const {
    return state && state->visible();
}
const std::filesystem::path& Runtime::levelRequest() const {
    static const std::filesystem::path none;
    return state ? state->level.request : none;
}
void Runtime::levelFailed(const char* problem) {
    if (state) {
        state->level.request.clear();
        state->level.error = problem;
    }
}
bool Runtime::event(const SDL_Event& e) {
    if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_F8 || e.key.key == SDLK_F12)) {
        if (!e.key.repeat) {
            if (e.key.key == SDLK_F8) {
                if (state && state->level.shown) {
                    return true;
                }
                if (panels()) {
                    state->open(false);
                } else {
                    wake("panels");
                }
            } else if (state) {
                state->send(F::Shutdown);
            }
        }
        return true;
    }
    bool keyboard = false, mouse = false;
    if (state && state->context && (panels() || state->hud || state->indicator())) {
        if (panels() && e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_O && (e.key.mod & SDL_KMOD_CTRL)) {
            if (!e.key.repeat && !state->level.shown && !state->stress.saved) {
                state->level.open = true;
            }
            return true;
        }
        state->context->process(e);
        if (state->placement != State::Placement::None && e.type == SDL_EVENT_KEY_DOWN &&
            e.key.key == SDLK_ESCAPE) {
            state->placement = State::Placement::None;
            return true;
        }
        auto& io = ImGui::GetIO();
        keyboard = io.WantCaptureKeyboard || state->level.shown;
        mouse = io.WantCaptureMouse || state->level.shown;
        if (state->rhizome && state->rhizome->tool != RhizomeConsole::Tool::None &&
            state->snapshot.viewport.windowWidth > 0) {
            auto& tip = *state->rhizome;
            const auto& view = state->snapshot;
            const auto at = [&](float x, float y) {
                return view.camera.unproject(view.viewport.toPixels(x, y), view.viewport);
            };
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
                tip.drop();
                return true;
            }
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                state->pointer = at(e.motion.x, e.motion.y); // looked for once a frame, in begin()
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
                const auto p = at(e.button.x, e.button.y);
                tip.release({p.x, p.y});
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT &&
                       panels() && !mouse) {
                const auto p = at(e.button.x, e.button.y);
                if (tip.press({p.x, p.y})) {
                    return input.capture(e, keyboard, true);
                }
            }
        }
        if (panels() && !mouse && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            e.button.button == SDL_BUTTON_LEFT) {
            auto& view = state->snapshot;
            if (view.viewport.windowWidth > 0) {
                const auto point =
                    view.camera.unproject(view.viewport.toPixels(e.button.x, e.button.y), view.viewport);
                if (state->placement == State::Placement::Emitter) {
                    // Queue every press, even when several arrive between two simulation frames.
                    state->spawn(point);
                } else {
                    state->click = point;
                    state->worldClick = true;
                }
            }
            mouse = true;
        }
    }
    return input.capture(e, keyboard, mouse);
}
void Runtime::State::send(Field field, double value, int index, Handle handle) {
    message = reason(controls.post(controls.make(field, value, handle, index)));
}
Status Runtime::State::apply(const Command& cmd) {
    if (stress.saved) {
        if (cmd.field == F::Stress || cmd.field == F::Shutdown || cmd.field == F::ResetAll) {
            stopStress("Stopped");
            if (cmd.field == F::Stress) {
                return Status::Applied;
            }
        } else if (cmd.field != F::Mark && cmd.field != F::Export) {
            return Status::Busy;
        }
    }
    switch (cmd.field) {
    case F::Shutdown:
        shutdown = true;
        break;
    case F::Stress:
        return startStress(cmd.value != 0);
    case F::Occlusion:
        if (cmd.value == 1 && snapshotNs && !snapshot.nearBuildings) {
            return Status::Unsupported;
        }
        break;
    case F::Step:
        if (!controls.get(F::Pause) || step) {
            return Status::Busy;
        }
        step = true;
        break;
    case F::ResetAll:
    case F::ResetModule:
    case F::ResetField:
        if (effects &&
            (cmd.field == F::ResetAll || (cmd.field == F::ResetModule && cmd.index == int(Module::Aether)) ||
             cmd.target.instance)) {
            if (!cmd.target.instance) {
                placement = Placement::None;
            }
            return effects->apply(cmd);
        }
        break;
    case F::Reload: {
        if (!effects || !effects->find(cmd.target.instance)) {
            return Status::Stale;
        }
        auto name = effects->find(cmd.target.instance)->definition->id;
        if (name.find_first_of("/\\") != std::string::npos) {
            return Status::BadAsset;
        }
        std::ifstream in(assets / "effects" / (name + ".json"));
        std::ostringstream data;
        data << in.rdbuf();
        auto result = effects->reload(data.str(), name);
        if (result == Status::Applied) {
            if (air) {
                air->reloadPictures();
            }
        }
        return result;
    }
    case F::Record:
        recorder.arm(!recorder.armed);
        break;
    case F::Mark:
        return recorder.trigger(frame.key.frame, beginNs);
    case F::Export:
        return recorder.save();
    case F::Overdraw:
#ifdef PRKOS_ATLAS_DEEP
        if (!snapshot.vegetation) {
            return Status::Unsupported;
        }
        deepEnd = deepEnd ? 0 : SDL_GetTicksNS() + 5000000000ull;
        break;
#else
        return Status::Unsupported;
#endif
    default:
        if (describe(cmd.field).owner == Module::Aether) {
            if (cmd.field == F::Spawn) {
                loadEffects();
            }
            return effects ? effects->apply(cmd) : Status::Stale;
        }
    }
    return Status::Applied;
}
void Runtime::State::pollGpu() {
    if (!gpu || !gpu->valid) {
        gpuFrame = 0;
        return;
    }
    auto& history = recorder.live();
    auto& frames = history.frames;
    // The layer polls submitted command buffers after four frames. Limit the lookback even on device loss.
    for (size_t age = 1; age <= std::min<size_t>(frames.count, 32); ++age) {
        auto& pending = frames.data[(frames.cursor + frames.data.size() - age) % frames.data.size()];
        if (pending.gpuState != Validity::Pending) {
            continue;
        }
        auto& sample = gpu->samples[pending.key.frame % gpu->samples.size()];
        if (sample.world == pending.key.world && sample.frame == static_cast<long long>(pending.key.frame) &&
            !sample.pending && !sample.lost && sample.first && sample.last > sample.first) {
            double ms = double(sample.last - sample.first) * gpu->periodNs * 1e-6;
            if (history.resolve(pending.key, controls.world(), controls.world(), ms) &&
                pending.key.frame > gpuFrame) {
                gpuMs = ms;
                gpuFrame = pending.key.frame;
            }
        } else if (age == 32) {
            pending.gpuState = Validity::Lost;
            ++missing;
        }
    }
    frame.gpuState = Validity::Pending;
}
void Runtime::begin(Id n, Id tick, double elapsed) {
    auto& s = *state;
    s.beginNs = SDL_GetTicksNS();
    s.frame = {};
    s.memory.calls = 0;
    s.frame.key = {epoch, n, tick};
    s.frame.interval = s.ageNs ? double(s.beginNs - s.ageNs) * 1e-6 : elapsed * 1000;
    s.ageNs = s.beginNs;
    s.step = false;
    if (s.deepEnd && s.beginNs >= s.deepEnd) {
        s.deepEnd = 0;
    }
    if (s.requestStress && tick > 1) {
        s.send(F::Stress);
        s.requestStress = false;
    }
    if (s.scenario && s.snapshotNs) {
        s.exercise(tick);
    }
    if (s.worldClick) {
        if (s.placement == State::Placement::Light && s.effects) {
            auto light = s.effects->lights[size_t(s.lightSlot)].value_or(PointLight{});
            light.position = s.click;
            s.setLight(s.lightSlot, light);
        } else if (s.placement == State::Placement::Wall) {
            auto cmd = s.controls.make(F::Obstacle);
            cmd.position = s.click;
            s.controls.post(cmd);
        } else if (s.inspectWorld) {
            s.pickModel();
        } else if (s.effects) {
            s.effects->pick(s.click);
            s.right = true;
        }
        s.placement = State::Placement::None;
        s.worldClick = false;
    }
    if (s.garden || s.rhizome) {
        auto& tip = rhizome();
        if (s.pointer) {
            tip.hover({s.pointer->x, s.pointer->y});
            s.pointer.reset();
        }
        tip.obey();
    }
    const auto previousAck = s.controls.responses.count ? s.controls.responses.last().seq : 0;
    s.controls.drain(tick, [&](const Command& cmd) { return s.apply(cmd); });
    if (s.stress.saved) {
        s.advanceStress();
    }
    const bool growing = s.rhizome && s.rhizome->alive();
    if (s.shutdown ||
        (!s.visible() && !s.hud && !s.indicator() && !growing && !s.recorder.armed && !s.recorder.busy())) {
        state.reset();
        return;
    }
    s.updateTitle(s.recorder.armed && !s.visible() && !s.hud);
    if (s.controls.responses.count && s.controls.responses.last().seq != previousAck) {
        s.message = reason(s.controls.responses.last().status);
    }
    if (s.visible() || s.hud) {
        s.pollGpu();
    }
    s.frame.revision = s.controls.revision();
    s.frame.commands = double(SDL_GetTicksNS() - s.beginNs) * 1e-6;
}
double Runtime::time(double seconds) {
    auto& s = *state;
    s.dt = s.stress.saved             ? (seconds > 0 ? 1. / 60 : 0)
           : s.controls.get(F::Pause) ? (s.step ? 1. / 120 : 0.)
                                      : seconds * s.controls.get(F::Scale);
    return s.dt;
}
bool Runtime::fly() const {
    return state && state->controls.get(F::Fly);
}
bool Runtime::hold() const {
    return state && ((state->stress.saved && !state->stress.automatic) || state->controls.get(F::Hold) ||
                     state->controls.get(F::Pause));
}
bool Runtime::overdraw() const {
    return state && state->deepEnd;
}
paint::Occlusion Runtime::mode(paint::Occlusion original) const {
    const int v = state ? int(state->controls.get(F::Occlusion)) : 0;
    return v == 1 ? paint::Occlusion::On : v == 2 ? paint::Occlusion::Off : original;
}
void Runtime::decision(const prkos::sokrat::QualityDecision& value) {
    state->changes.push({state->frame.key.frame, value});
}
paint::ViewInspection* Runtime::inspection() {
    if (!panels() || (!state->inspectWorld && !state->mask && !state->controls.get(F::LockView))) {
        return nullptr;
    }
    auto& view = state->liveView;
    view.count = view.omitted = 0;
    view.columns = view.rows = 0;
    view.requestMask = state->mask;
    return &view;
}
void Runtime::simulationDone() {
    auto& s = *state;
    if (s.rhizome) {
        s.rhizome->grow(s.dt);
        s.rhizome->gather();
    }
    if (s.gpu && s.gpu->valid && (s.visible() || s.hud)) {
        s.gpu->world = epoch;
        s.gpu->frame = static_cast<long long>(s.frame.key.frame);
    }
    s.frame.simulation = double(SDL_GetTicksNS() - s.beginNs) * 1e-6 - s.frame.commands;
}
bool Runtime::editEnvironment(prkos::render::Environment& env, std::vector<paint::Lamp>& lamps) {
    if (!state) {
        return false;
    }
    auto& s = *state;
    s.base = env;
    if (!s.effects || !atmosphere) {
        return false;
    }
    auto& pool = *s.effects;
    if (!s.stress.saved) {
        pool.defaults(env.fog, env.quality, env.wind);
    }
    if (!(s.previewing() || pool.stats.instances || pool.obstacle || pool.overrides() ||
          pool.medium().hasSmoke())) {
        return false;
    }
    env.quality = pool.quality();
    env.fog = pool.fog();
    if (pool.obstacle) {
        env.wall = pool.wall;
    }
    static_assert(Preview::maxLights == paint::maxLamps);
    std::array<paint::Lamp, paint::maxLamps> added{};
    size_t count = 0;
    for (const auto& light : state->effects->lights) {
        if (light && light->strength > 0) {
            added[count++] = {.position = light->position,
                              .reachM = light->reachM,
                              .strength = light->strength,
                              .colour = light->colour,
                              .id = 0x4000000000000000ull + std::uint64_t(&light - pool.lights.data()),
                              .radiusM = light->radiusM};
        }
    }
    if (count) {
        lamps.insert(lamps.begin(), added.begin(), added.begin() + std::ptrdiff_t(count));
    }
    return true;
}
prkos::render::AdditionalEffects Runtime::preview(const fx::FrameContext& frame, Id tick) {
    return state->advanceEffects(frame, tick);
}
void Runtime::effectsDone(double ms) {
    if (state && atmosphere) {
        state->frame.effects = ms;
        state->lightingError = atmosphere->last.error;
    }
}
void Runtime::draw(const Scene& scene) {
    auto& s = *state;
    auto now = SDL_GetTicksNS();
    auto& f = s.frame;
    f.key.tick = scene.tick;
    f.draws = unsigned(scene.draw.draws);
    f.prepare = scene.terrain.prepareMs;
    f.render = scene.draw.frameMs;
    f.hidden = unsigned(scene.draw.occlusion.hidden);
    if (s.visible()) {
        if (!s.snapshotNs || now - s.snapshotNs >= 125000000) {
            s.snapshot = scene;
            s.snapshotNs = now;
        }
        s.snapshot.camera = scene.camera;
        s.snapshot.viewport = scene.viewport;
        if (now - s.aggregateNs >= 125000000 && s.recorder.live().frames.count) {
            auto& frames = s.recorder.live().frames;
            size_t count = std::min<size_t>(frames.count, 240);
            for (size_t i = 0; i < count; ++i) {
                s.sorted[i] = float(frames[frames.count - 1 - i].ms);
            }
            std::sort(s.sorted.begin(), s.sorted.begin() + std::ptrdiff_t(count));
            s.p50 = s.sorted[(count - 1) / 2];
            s.p95 = s.sorted[(count - 1) * 95 / 100];
            s.p99 = s.sorted[(count - 1) * 99 / 100];
            s.aggregateNs = now;
        }
    }
    f.collect = double(SDL_GetTicksNS() - now) * 1e-6;
    if (s.visible() || s.hud || s.indicator()) {
        s.ui(scene);
    }
}
void Runtime::presenting() {
    state->presentNs = SDL_GetTicksNS();
}
void Runtime::end(double workMs) {
    auto& s = *state;
    if (s.gpu) {
        s.gpu->frame = -1;
    }
    s.frame.ns = SDL_GetTicksNS();
    s.frame.ms = workMs;
    s.frame.present = double(s.frame.ns - s.presentNs) * 1e-6;
    s.frame.allocations = s.memory.calls;
    s.recorder.append(s.frame, s.target);
#ifdef PRKOS_ATLAS_BRIDGE
    if (s.bridge) {
        s.bridge->publish(s.frame);
    }
#endif
}
void Runtime::report() const {
    if (!state || !state->recorder.live().frames.count) {
        return;
    }
    auto& h = state->recorder.live();
    auto cost = [&](auto get) {
        std::array<double, 3600> samples{};
        for (size_t i = 0; i < h.frames.count; ++i) {
            samples[i] = get(h.frames[i]);
        }
        std::sort(samples.begin(), samples.begin() + std::ptrdiff_t(h.frames.count));
        return samples[(h.frames.count - 1) * 95 / 100];
    };
    SDL_Log("ATLAS scope p95_ms commands=%.5f collect=%.5f UI=%.5f submit=%.5f effects=%.5f "
            "geometry_bytes=%.0f core_bytes=%zu",
            cost([](auto& f) { return f.commands; }), cost([](auto& f) { return f.collect; }),
            cost([](auto& f) { return f.ui; }), cost([](auto& f) { return f.submit; }),
            cost([](auto& f) { return f.effects; }), cost([](auto& f) { return f.upload; }),
            sizeof(State) + 2 * sizeof(History));
    if (state->context) {
        auto* font = ImGui::GetIO().Fonts;
        SDL_Log("ATLAS memory ImGui_live=%zu ImGui_peak=%zu ImGui_allocations_p95=%.0f font_rgba_bytes=%zu",
                state->memory.bytes, state->memory.peak, cost([](auto& f) { return f.allocations; }),
                size_t(font->TexWidth) * size_t(font->TexHeight) * 4);
    }
    if (state->gpu && state->gpuFrame) {
        SDL_Log("ATLAS measured GPU %.3f ms source=%llu lost=%llu", state->gpuMs,
                static_cast<unsigned long long>(state->gpuFrame),
                static_cast<unsigned long long>(state->missing));
    }
    SDL_Log("ATLAS world=%llu frames=%zu seconds=%.3f missed=%llu banks=%zu",
            static_cast<unsigned long long>(epoch), h.frames.count, h.seconds(),
            static_cast<unsigned long long>(h.frames.lost), 2 * sizeof(History));
}
} // namespace atlas
