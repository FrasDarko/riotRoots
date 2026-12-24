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
    system.setQuality({.mediumDensity = {96, 54}, .mediumVelocity = {48, 27}});
    system.observer = this;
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
int Preview::overrides() const {
    int n = int(bool(solo));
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
        solo = {};
        for (auto& i : items) {
            if (i.handle) {
                i.edits = {};
                reapply(i);
            }
        }
        return Status::Applied;
    }
    if (c.field == F::Obstacle) {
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
                                          Id config) {
    output = &history;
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
    if (obstacle) {
        inputs.obstacles.shapes = {&wall, 1};
        inputs.obstacles.validFrame = context.frame;
    }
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
    peak = updates = 0;
}
} // namespace atlas
