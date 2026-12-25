#include "atlas/preview.hpp"
#include <cmath>
#include <nlohmann/json.hpp>
#include <ranges>

namespace atlas {
Preview::Preview(const std::filesystem::path& root, int particles)
    : library(root), system(library, {.stepSeconds = 1. / 120,
                                      .maxSteps = 8,
                                      .particleCapacity = std::clamp(particles, 1, 2048),
                                      .instanceCapacity = maxInstances,
                                      .restartChangedLayouts = true}),
      capacity(std::clamp(particles, 1, 2048)) {
    library.stageFolder(root / "effects");
    library.commit();
    ids = library.ids();
    system.observer = this;
    setFog({});
    wall.hidesMedium = true;
    wall.halfSize = {.45, 1.15};
}
Item* Preview::find(Handle h) {
    if (h.index >= items.size() || items[h.index].handle != h) {
        return nullptr;
    }
    return &items[h.index];
}
bool Preview::any() const {
    return std::ranges::any_of(items, [](auto& item) { return bool(item.handle); });
}
void Preview::setFog(const Fog& settings) {
    fogSettings = settings;
    auto config = medium().settings();
    config.atmosphere = settings.density;
    config.atmosphereGradient = settings.gradient;
    config.atmosphereReferenceY = settings.referenceY;
    system.medium().configure(config);
}
void Preview::copyEnvironment(const Preview& source) {
    defaults(source.fog(), source.quality(), source.medium().settings().wind);
    lights = source.lights;
    obstacle = source.obstacle;
    wall = source.wall;
}
bool Preview::setQuality(const PreviewQuality& value) {
    if (!(fx::shadowChoice(value.method) && fx::fogEdgeChoice(value.edges) && value.profile >= 0 &&
          value.profile <= int(fx::Profile::Ultra) && value.step >= 0 && value.step < fx::qualitySteps &&
          value.lightLimit >= 64 && value.lightLimit <= 512 &&
          (value.outputWidth == 0 || (value.outputWidth >= 128 && value.outputWidth <= 768)) &&
          (value.simulationWidth == 0 || (value.simulationWidth >= 128 && value.simulationWidth <= 768)) &&
          value.memoryMiB >= 8 && value.memoryMiB <= 256 && value.coverage >= 0 && value.coverage <= 1 &&
          value.thinKeep >= 0 && value.thinKeep <= 1 && value.sharpness >= 0 && value.sharpness <= 32 &&
          value.sigmaPlane >= 0 && value.sigmaPlane <= 10 && value.scatter >= 0 && value.scatter <= 10)) {
        return false;
    }
    tuning = value;
    masks = {};
    return true;
}
fx::ReferenceSettings Preview::lighting() const {
    fx::ReferenceSettings settings{};
    const auto& c = fog().colour;
    settings.look.ambient = {c[0], c[1], c[2]};
    settings.look.scatterGain = tuning.scatter;
    settings.look.sigmaPlane = tuning.sigmaPlane;
    settings.thinKeep = tuning.thinKeep;
    settings.edges.sharpness = tuning.sharpness;
    return settings;
}
fx::Obstacles Preview::blockers() const {
    return masks;
}
void Preview::defaults(const Fog& fogValue, const PreviewQuality& qualityValue, prkos::WorldPoint wind) {
    if (fog() == initialFog && fogValue != initialFog) {
        setFog(fogValue);
    }
    // A display-only edge override must not pin the governor's light grid or simulation step.
    auto previous = initialQuality;
    previous.edges = tuning.edges;
    if (tuning == previous && qualityValue != initialQuality) {
        auto next = qualityValue;
        if (tuning.edges != initialQuality.edges) {
            next.edges = tuning.edges;
        }
        setQuality(next);
    }
    initialFog = fogValue;
    initialQuality = qualityValue;
    if (wind != medium().settings().wind) {
        auto config = medium().settings();
        config.wind = wind;
        system.medium().configure(config);
    }
}
bool Preview::hasFog() const {
    return fog().density > 0 || fog().gradient != 0 || (fog().smoke > 0 && medium().hasSmoke());
}
StressPlan Preview::planStress(std::span<const int> copies) const {
    if (copies.size() != ids.size()) {
        return {};
    }
    int count = 0;
    std::int64_t particles = 0;
    for (size_t j = 0; j < copies.size(); ++j) {
        const int n = copies[j];
        if (!n) {
            continue;
        }
        auto def = definition(int(j));
        if (n < 0 || n > maxInstances - count || !def || def->parameters.size() > 32) {
            return {};
        }
        count += n;
        // Light-only assets have the schema's default particle cap but cannot emit particles.
        if (!def->emitters.empty()) {
            if (def->cost.maxParticles <= 0) {
                return {};
            }
            particles += std::int64_t(n) * def->cost.maxParticles;
        }
    }
    if (!count) {
        return {};
    }
    return {count, std::min(maxInstances / count, particles ? int(capacity / particles) : maxInstances)};
}
Status Preview::startStage(std::span<const int> copies, int groups, prkos::WorldPoint origin) {
    if (groups <= 0 || groups > planStress(copies).groups) {
        return Status::Capacity;
    }
    const bool keepWall = obstacle;
    clear();
    obstacle = keepWall;
    Command cmd{};
    cmd.field = Field::Spawn;
    cmd.position = origin;
    for (int group = 0; group < groups; ++group) {
        for (size_t j = 0; j < copies.size(); ++j) {
            cmd.index = int(j);
            for (int i = 0; i < copies[j]; ++i) {
                if (auto status = apply(cmd); status != Status::Applied) {
                    clear();
                    return status;
                }
                ++cmd.seed;
            }
        }
    }
    return Status::Applied;
}
int Preview::overrides() const {
    int n = int(bool(solo)) + int(fog() != initialFog) + int(tuning != initialQuality);
    n += int(std::ranges::count_if(lights, [](auto& light) { return light.has_value(); }));
    for (auto& i : items) {
        if (i.handle) {
            n += int(std::ranges::count_if(i.edits, [](auto& e) { return bool(e); }));
        }
    }
    return n;
}
std::string Preview::parameterPatch(Handle instance) {
    auto* entry = find(instance);
    if (!entry) {
        return {};
    }
    auto patch = nlohmann::json::array();
    patch.push_back({{"op", "test"}, {"path", "/id"}, {"value", entry->definition->id}});
    for (size_t j = 0; j < entry->edits.size(); ++j) {
        if (!entry->edits[j]) {
            continue;
        }
        const auto prefix = "/parameters/" + std::to_string(j);
        const auto& param = entry->definition->parameters.at(j);
        patch.push_back({{"op", "test"}, {"path", prefix + "/name"}, {"value", param.name}});
        patch.push_back({{"op", "test"}, {"path", prefix + "/default"}, {"value", param.defaultValue}});
        patch.push_back({{"op", "replace"}, {"path", prefix + "/default"}, {"value", *entry->edits[j]}});
    }
    return patch.dump(2);
}
void Preview::pick(prkos::WorldPoint point) {
    auto start = selected ? size_t(selected.index + 1) : 0;
    for (size_t n = 0; n < items.size(); ++n) {
        auto& i = items[(n + start) % items.size()];
        if (i.handle && point.x >= i.left && point.x <= i.right && point.y >= i.top && point.y <= i.bottom) {
            selected = i.handle;
            return;
        }
    }
    selected = {};
}
int Preview::allocate(fx::Emission& b) {
    b.request = ++nextRequest;
    auto offered = budget.request(b.tick, b.requested, b.priority, b.mayThin, limit);
    allocation = offered.reason;
    return offered.births;
}
void Preview::completed(const fx::Emission& b) {
    granted += unsigned(b.granted);
    Decision d{frameId, b.tick,      b.request, revision, b.handle,   b.emitter, b.priority,
               limit,   b.requested, b.granted, b.born,   b.capacity, session,   allocation};
    output->events.push(d);
    if (auto* i = find(b.handle)) {
        i->latest = d;
    }
}
void Preview::reapply(Item& i) {
    auto& params = i.definition->parameters;
    for (size_t j = 0; j < std::min(params.size(), i.edits.size()); ++j) {
        const auto& p = params[j];
        system.setParameter(i.handle, p.name, i.edits[j].value_or(p.defaultValue));
    }
}
void Preview::restart(Item& i) {
    system.reset(i.handle);
    system.resume(i.handle);
    i.expired = i.stopping = i.paused = false;
    i.until = i.interval;
    reapply(i);
}
Status Preview::reload(std::string_view text, std::string_view name) {
    auto parsed = fx::parseEffect(text, name);
    if (!parsed.ok() || parsed.definition->id != name || parsed.definition->parameters.size() > 32) {
        return Status::BadAsset;
    }
    auto old = library.find(name);
    if (!old || !library.stage(text, name).accepted) {
        return Status::BadAsset;
    }
    removed = 0;
    for (auto& i : items) {
        if (!i.handle || i.definition->id != name) {
            continue;
        }
        auto previous = i.edits;
        i.edits = {};
        const auto& next = *parsed.definition;
        for (size_t j = 0; j < previous.size(); ++j) {
            if (!previous[j]) {
                continue;
            }
            const auto& prior = i.definition->parameters[j];
            int pos = next.parameterIndex(prior.name);
            if (pos >= 0) {
                const auto& p = next.parameters[size_t(pos)];
                if (p.tunable && p.unit == prior.unit && *previous[j] >= p.minimum &&
                    *previous[j] <= p.maximum) {
                    i.edits[size_t(pos)] = previous[j];
                    continue;
                }
            }
            ++removed;
        }
        i.definition = parsed.definition;
        reapply(i);
    }
    return Status::Applied;
}
Status Preview::apply(const Command& c) {
    using F = Field;
    if (c.field == F::Spawn) {
        if (c.index < 0 || size_t(c.index) >= ids.size()) {
            return Status::BadAsset;
        }
        const auto& id = ids[size_t(c.index)];
        auto def = library.find(id);
        if (!def || def->parameters.size() > 32) {
            return Status::BadAsset;
        }
        auto h = system.create(id, {.position = c.position}, c.seed);
        if (!h) {
            return Status::Capacity;
        }
        system.start(h);
        selected = h;
        auto& slot = items[h.index];
        slot = {};
        slot.handle = h;
        slot.definition = std::move(def);
        slot.seed = c.seed;
        slot.at = c.position;
        slot.serial = system.inspect(h).serial;
        return Status::Applied;
    }
    if (c.field == F::ResetAll || (c.field == F::ResetModule && c.index == int(Module::Aether))) {
        setFog(initialFog);
        setQuality(initialQuality);
        lights = {};
        solo = {};
        for (auto& i : items) {
            if (i.handle) {
                i.edits = {};
                reapply(i);
            }
        }
        return Status::Applied;
    }
    const auto validColour = [](const auto& colour) {
        return std::ranges::all_of(colour, [](float v) { return v >= 0 && v <= 1; });
    };
    if (c.field == F::Quality) {
        return setQuality(c.quality) ? Status::Applied : Status::Invalid;
    }
    if (c.field == F::Fog) {
        const auto& f = c.fog;
        if (!(f.density >= 0 && f.density <= 3 && f.gradient >= -1 && f.gradient <= 1 && f.smoke >= 0 &&
              f.smoke <= 3 && std::isfinite(f.referenceY) && validColour(f.colour))) {
            return Status::Invalid;
        }
        setFog(f);
        return Status::Applied;
    }
    if (c.field == F::Light || c.field == F::RemoveLight) {
        if (c.index < 0 || c.index >= maxLights) {
            return Status::Invalid;
        }
        auto& slot = lights[size_t(c.index)];
        if (c.field == F::RemoveLight) {
            slot.reset();
            return Status::Applied;
        }
        const auto& l = c.light;
        if (!(l.reachM >= .1f && l.reachM <= 20 && l.strength >= 0 && l.strength <= 10 && l.radiusM >= .01f &&
              l.radiusM <= 1 && std::isfinite(l.position.x) && std::isfinite(l.position.y) &&
              validColour(l.colour))) {
            return Status::Invalid;
        }
        slot = l;
        return Status::Applied;
    }
    if (c.field == F::Obstacle) {
        masks = {};
        obstacle = !obstacle;
        wall.centre = c.position;
        return Status::Applied;
    }
    auto* entry = find(c.target.instance);
    if (!entry || !system.alive(c.target.instance)) {
        return Status::Stale;
    }
    auto& i = *entry;
    auto h = i.handle;
    switch (c.field) {
    case F::Freeze:
        system.pause(h);
        i.paused = true;
        break;
    case F::Resume:
        system.resume(h);
        i.paused = false;
        break;
    case F::Stop:
        system.stop(h);
        i.stopping = true;
        i.repeats = 0;
        break;
    case F::Restart:
        restart(i);
        break;
    case F::Loop:
        if (c.index < 0 || c.index > 100 || c.value < .15 || c.value > 10) {
            return Status::Invalid;
        }
        i.until = i.interval = c.value;
        i.repeats = c.index;
        break;
    case F::Kill:
        system.kill(h);
        system.release(h);
        if (solo == h) {
            solo = {};
        }
        i = {};
        break;
    case F::Solo:
        solo = solo == h ? Handle{} : h;
        break;
    case F::ResetField:
    case F::Parameter: {
        if (c.index < 0 || size_t(c.index) >= i.definition->parameters.size()) {
            return Status::Invalid;
        }
        auto j = size_t(c.index);
        auto& p = i.definition->parameters[j];
        if (!p.tunable) {
            return Status::Unsupported;
        }
        if (c.field == F::ResetField) {
            i.edits[j].reset();
        } else if (!std::isfinite(c.value) || c.value < p.minimum || c.value > p.maximum) {
            return Status::Invalid;
        } else {
            i.edits[j] = c.value;
        }
        system.setParameter(h, p.name, i.edits[j].value_or(p.defaultValue));
        break;
    }
    default:
        return Status::Unsupported;
    }
    return Status::Applied;
}
const fx::FrameProducts& Preview::advance(const fx::FrameContext& context, int allowance, History& history,
                                          Id config, const fx::FrameInputs* world,
                                          const fx::TargetPlan* targets) {
    output = &history;
    granted = 0;
    frameId = context.frame;
    revision = config;
    limit = allowance;
    for (auto& i : items) {
        if (i.handle && i.repeats > 0 && !i.paused && !context.paused) {
            i.until -= context.elapsedSeconds;
            if (i.until <= 0) {
                --i.repeats;
                restart(i);
            }
        }
    }
    fx::FrameInputs inputs{};
    std::array<fx::LightSource, maxLights> sources{};
    plan = targets ? *targets : fx::worldTargets(context, tuning);
    if (world) {
        inputs = *world;
    } else {
        size_t count = 0;
        for (size_t j = 0; j < lights.size(); ++j) {
            if (lights[j] && lights[j]->strength > 0) {
                const auto& l = *lights[j];
                sources[count++] = {.id = j + 1,
                                    .position = l.position,
                                    .radius = l.radiusM,
                                    .colour = {l.colour[0], l.colour[1], l.colour[2]},
                                    .intensity = l.strength};
            }
        }
        inputs.sources = std::span(sources).first(count);
        const auto shapes = obstacle ? std::span(&wall, 1) : std::span<fx::ObstacleShape>{};
        inputs.obstacles =
            standalone.prepare(plan, frameId, shapes,
                               {.level = tuning.level, .opacity = tuning.shadows ? tuning.coverage : 0.f});
    }
    masks = inputs.obstacles;
    system.setQuality(plan.simulation);
    const auto& products = system.beginFrame(context, inputs);
    output = nullptr;
    stats = system.telemetry();
    updates = system.updates;
    peak = std::max(stats.particles, peak);
    for (auto& i : items) {
        if (!i.handle) {
            continue;
        }
        auto info = system.inspect(i.handle);
        i.active = info.particles;
        i.drawn = 0;
        i.expired = system.ended(i.handle);
        std::copy_n(info.parameters.begin(), std::min(info.parameters.size(), i.effective.size()),
                    i.effective.begin());
        i.left = i.at.x - .18;
        i.right = i.at.x + .18;
        i.top = i.at.y - .18;
        i.bottom = i.at.y + .18;
    }
    return products;
}
void Preview::clear() {
    system.resetWorld();
    budget = {};
    items = {};
    selected = solo = {};
    stats = {};
    obstacle = false;
    masks = {};
    peak = updates = 0;
}
} // namespace atlas
