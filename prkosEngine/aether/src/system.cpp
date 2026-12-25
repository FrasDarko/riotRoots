#include "prkos/aether/system.hpp"

#include "prkos/aether/random.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::aether {
namespace {
constexpr double twoPi = 6.283185307179586;
// A step boundary that rounding put a hair beyond the accumulated time still counts: otherwise 1 s
// split into frames of 1/30 s could run one step fewer than the same second split into 1/60 s.
constexpr double stepSlack = 1e-9;

WorldPoint rotate(WorldPoint p, double angle) {
    if (angle == 0) {
        return p;
    }
    const double c = std::cos(angle), s = std::sin(angle);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

int priorityOf(const EffectDefinition& e) {
    return std::clamp(e.cost.priority, 0, 3);
}

/// Bursts and time events of one step: every `at` in cycle time that falls into [t0, t1) fires once.
/// Looping cycles repeat back to back; a burst at 0 fires at the start of every cycle.
template <class F> void forEachDue(double t0, double t1, double duration, bool loop, double at, F&& fire) {
    if (t1 <= 0) {
        return;
    }
    if (!loop || duration <= 0) {
        if (at >= t0 && at < t1 && (duration <= 0 || at < duration)) {
            fire();
        }
        return;
    }
    const auto first = std::int64_t(std::floor(std::max(t0, 0.0) / duration));
    const auto last = std::int64_t(std::floor(t1 / duration));
    for (std::int64_t k = first; k <= last; k++) {
        const double t = double(k) * duration + at;
        if (t >= t0 && t < t1) {
            fire();
        }
    }
}
} // namespace

EffectSystem::EffectSystem(EffectLibrary& library, const SystemSettings& settings)
    : effects(library), config(settings), fluid(settings.medium) {
    // Both stores are reserved to their capacity and never exceed it, so pointers into them stay valid
    // while events add instances and particles in the middle of a step.
    instances.reserve(std::size_t(config.instanceCapacity));
    particles.reserve(std::size_t(config.particleCapacity));
}

void EffectSystem::prepareInstance(Instance& in) const {
    const EffectDefinition& e = *in.effect;
    in.parameters.clear();
    for (const Parameter& p : e.parameters) {
        in.parameters.push_back(p.defaultValue);
    }
    in.targets = in.parameters;
    in.easeFrom = in.parameters;
    in.easeTime.assign(in.parameters.size(), 0);
    in.emitters.assign(e.emitters.size(), {});
    for (std::size_t i = 0; i < e.emitters.size(); i++) {
        in.emitters[i].tokens.assign(e.emitters[i].events.size(), 1);
    }
    in.time = 0;
    in.stoppedAt = -1;
    in.children = 0;
}

Handle EffectSystem::create(std::string_view effectId, const Transform& at, std::uint32_t seed) {
    std::shared_ptr<const EffectDefinition> e = effects.find(effectId);
    if (!e) {
        stats.unknownEffects++;
        return {};
    }
    if (instances.size() >= std::size_t(config.instanceCapacity)) {
        stats.capacityOverflows++;
        return {};
    }
    Instance in;
    in.effect = std::move(e);
    in.serial = serials++;
    in.seed = seed;
    in.transform = in.previousTransform = at;
    prepareInstance(in);
    return instances.insert(std::move(in));
}

void EffectSystem::start(Handle h) {
    commands.push_back({.kind = Command::Kind::Start, .handle = h});
}
void EffectSystem::stop(Handle h) {
    commands.push_back({.kind = Command::Kind::Stop, .handle = h});
}
void EffectSystem::kill(Handle h) {
    commands.push_back({.kind = Command::Kind::Kill, .handle = h});
}
void EffectSystem::pause(Handle h) {
    commands.push_back({.kind = Command::Kind::Pause, .handle = h});
}
void EffectSystem::resume(Handle h) {
    commands.push_back({.kind = Command::Kind::Resume, .handle = h});
}
void EffectSystem::reset(Handle h) {
    commands.push_back({.kind = Command::Kind::Reset, .handle = h});
}
void EffectSystem::release(Handle h) {
    commands.push_back({.kind = Command::Kind::Release, .handle = h});
}
void EffectSystem::setTransform(Handle h, const Transform& at, bool jump) {
    commands.push_back({.kind = Command::Kind::Transform, .handle = h, .transform = at, .jump = jump});
}
void EffectSystem::setParameter(Handle h, std::string_view name, double value) {
    commands.push_back(
        {.kind = Command::Kind::Parameter, .handle = h, .name = std::string(name), .value = value});
}
void EffectSystem::setPolyline(Handle h, std::string_view emitter, std::span<const WorldPoint> points,
                               std::span<const float> fades) {
    commands.push_back({.kind = Command::Kind::Polyline,
                        .handle = h,
                        .name = std::string(emitter),
                        .points = {points.begin(), points.end()},
                        .fades = {fades.begin(), fades.end()}});
}

bool EffectSystem::alive(Handle h) const {
    return instances.get(h) != nullptr;
}

bool EffectSystem::ended(Handle h) const {
    const Instance* in = instances.get(h);
    return !in || in->state == Instance::State::Ended;
}

void EffectSystem::setQuality(const SimulationQuality& q) {
    nextQuality = q;
}

void EffectSystem::killInstance(Handle h, Instance& in) {
    for (std::size_t i = particles.size(); i-- > 0;) {
        if (particles[i].instance == h) {
            removeParticle(i);
        }
    }
    std::erase_if(pending, [&](const Pending& p) { return p.instance == h; });
    std::erase_if(spawnQueue, [&](const Pending& p) { return p.instance == h; });
    in.pending = 0;
    in.alive = 0;
    in.state = Instance::State::Ended;
    // Effects its events started end with it (their smoke in the medium stays).
    for (const Handle child : instances.handles()) {
        Instance* c = instances.get(child);
        if (c && c->parent == h && c->state != Instance::State::Ended) {
            killInstance(child, *c);
        }
    }
}

void EffectSystem::apply(const Command& c) {
    Instance* in = instances.get(c.handle);
    if (!in) {
        stats.staleHandles++; // reported, changes nothing: the slot may belong to another instance now
        return;
    }
    using State = Instance::State;
    switch (c.kind) {
    case Command::Kind::Start:
        if (in->state == State::Created) {
            in->state = State::Playing;
        }
        break;
    case Command::Kind::Stop:
        if (in->state == State::Created) {
            in->state = State::Ended;
        } else if (in->state == State::Playing) {
            in->state = State::Stopping; // a second stop finds Stopping and does nothing
            in->stoppedAt = in->time;
        }
        break;
    case Command::Kind::Kill:
        killInstance(c.handle, *in);
        break;
    case Command::Kind::Pause:
        in->paused = true;
        break;
    case Command::Kind::Resume:
        in->paused = false;
        break;
    case Command::Kind::Reset: {
        const bool released = in->released;
        killInstance(c.handle, *in);
        prepareInstance(*in);
        in->released = released;
        in->state = State::Playing;
        break;
    }
    case Command::Kind::Release:
        in->released = true;
        break;
    case Command::Kind::Transform: {
        const double dx = c.transform.position.x - in->transform.position.x;
        const double dy = c.transform.position.y - in->transform.position.y;
        in->previousTransform = in->transform;
        in->transform = c.transform;
        in->jumped = c.jump || dx * dx + dy * dy > config.teleportM * config.teleportM;
        break;
    }
    case Command::Kind::Parameter: {
        const int i = in->effect->parameterIndex(c.name);
        if (i < 0) {
            stats.staleHandles++; // a name the effect does not have: as useless as a stale handle
            break;
        }
        const Parameter& p = in->effect->parameters[std::size_t(i)];
        double v = c.value;
        if (!(v >= p.minimum && v <= p.maximum)) {
            stats.clampedParameters++;
            v = clampFinite(v, p.minimum, p.maximum);
        }
        const auto k = std::size_t(i);
        if (p.interpolation == Interpolation::Step || p.easeSeconds <= 0) {
            in->parameters[k] = in->targets[k] = v;
        } else {
            in->easeFrom[k] = in->parameters[k];
            in->targets[k] = v;
            in->easeTime[k] = 0;
        }
        break;
    }
    case Command::Kind::Polyline: {
        const int e = in->effect->emitterIndex(c.name);
        if (e >= 0) {
            in->emitters[std::size_t(e)].polyline = c.points;
            in->emitters[std::size_t(e)].fades = c.fades;
        }
        break;
    }
    }
    endIfDone(c.handle, *in);
}

void EffectSystem::applyReplacements(const std::vector<Replacement>& changes) {
    for (const Replacement& change : changes) {
        if (!change.previous) {
            continue;
        }
        for (const Handle h : instances.handles()) {
            Instance* in = instances.get(h);
            if (!in || in->effect != change.previous) {
                continue;
            }
            if (change.sameLayout) {
                in->effect = change.next; // numbers changed: carry on with them from the next step
            } else if (config.restartChangedLayouts) {
                const bool released = in->released;
                killInstance(h, *in);
                in->effect = change.next;
                prepareInstance(*in);
                in->released = released;
                in->state = Instance::State::Playing;
            }
            // Otherwise it finishes with the version it started with.
        }
    }
}

WorldPoint EffectSystem::toWorld(const Instance& in, WorldPoint local) const {
    const WorldPoint r =
        rotate({local.x * in.transform.scale, local.y * in.transform.scale}, in.transform.rotationRad);
    return {in.transform.position.x + r.x, in.transform.position.y + r.y};
}

void EffectSystem::updateBoundary(Instance& in, const FrameInputs& inputs) const {
    const auto& solids = inputs.particleSolids;
    const auto& obstacles = inputs.obstacles;
    const auto origin = in.transform.position;
    const double radius = in.transform.scale * in.effect->obstacleRadius;
    if (!(radius > 0) || (!solids.contains && obstacles.collision.empty() && obstacles.shapes.empty())) {
        in.boundary.reset();
        return;
    }
    // The game can reuse this survey across camera movement. Standalone previews
    // with an editable mask or extra shapes must respond to edits even when paused.
    const auto revision = solids.contains && obstacles.shapes.empty() ? solids.revision : 0;
    if (revision && in.boundary && in.boundary->origin == origin && in.boundary->radius == radius &&
        in.boundary->revision == revision) {
        return;
    }
    auto b = std::make_shared<BlastBoundary>();
    b->origin = origin;
    b->radius = radius;
    b->revision = revision;
    const double cell = solids.contains               ? solids.cellM
                        : obstacles.collision.empty() ? .02
                                                      : obstacles.collision.map.cellWidth();
    const double step = std::clamp(.5 * cell, .002, .05);
    const bool blocked = solid(origin, inputs);
    for (std::size_t i = 0; i < b->distances.size(); ++i) {
        const double a = twoPi * double(i) / double(b->distances.size());
        const double x = std::cos(a), y = std::sin(a);
        double d = 0;
        if (!blocked) {
            while (d < radius) {
                const double next = std::min(d + step, radius);
                if (solid({origin.x + x * next, origin.y + y * next}, inputs))
                    break;
                d = next;
            }
        }
        b->distances[i] = float(d);
    }
    in.boundary = std::move(b);
}

bool EffectSystem::solid(WorldPoint p, const FrameInputs& inputs) const {
    const auto& solids = inputs.particleSolids;
    if (solids.contains ? solids.contains(p) : inputs.obstacles.collision.sample(p) >= .5f) {
        return true;
    }
    for (const ObstacleShape& s : inputs.obstacles.shapes) {
        if (!s.collides) {
            continue;
        }
        switch (s.kind) {
        case ObstacleKind::Box:
            if (std::abs(p.x - s.centre.x) <= s.halfSize.x && std::abs(p.y - s.centre.y) <= s.halfSize.y) {
                return true;
            }
            break;
        case ObstacleKind::Disc: {
            const double dx = p.x - s.centre.x, dy = p.y - s.centre.y;
            if (dx * dx + dy * dy <= s.radius * s.radius) {
                return true;
            }
            break;
        }
        case ObstacleKind::Segment: {
            const double ax = s.to.x - s.centre.x, ay = s.to.y - s.centre.y;
            const double len2 = ax * ax + ay * ay;
            const double t =
                len2 > 0 ? std::clamp(((p.x - s.centre.x) * ax + (p.y - s.centre.y) * ay) / len2, 0., 1.) : 0;
            const double dx = p.x - (s.centre.x + ax * t), dy = p.y - (s.centre.y + ay * t);
            if (dx * dx + dy * dy <= s.radius * s.radius) {
                return true;
            }
            break;
        }
        }
    }
    return false;
}

WorldPoint EffectSystem::normalAt(WorldPoint p, WorldPoint fallback, const FrameInputs& inputs) const {
    // The direction in which solid gets less: from four probes around the point, at a few centimetres.
    const auto& solids = inputs.particleSolids;
    const auto& mask = inputs.obstacles.collision;
    const double h = solids.contains ? std::max(.001, solids.cellM)
                     : mask.empty()  ? .03
                                     : std::max(.03, mask.map.cellWidth());
    const double gx = double(solid({p.x + h, p.y}, inputs)) - double(solid({p.x - h, p.y}, inputs));
    const double gy = double(solid({p.x, p.y + h}, inputs)) - double(solid({p.x, p.y - h}, inputs));
    const double len = std::sqrt(gx * gx + gy * gy);
    if (len < 1e-9) {
        const double fl = std::sqrt(fallback.x * fallback.x + fallback.y * fallback.y);
        return fl > 1e-9 ? WorldPoint{fallback.x / fl, fallback.y / fl} : WorldPoint{0, -1};
    }
    return {-gx / len, -gy / len};
}

void EffectSystem::removeParticle(std::size_t index) {
    Particle& p = particles[index];
    if (Instance* in = instances.get(p.instance)) {
        in->alive--;
    }
    if (p.trail >= 0) {
        freeTrails.push_back(p.trail);
    }
    if (index + 1 != particles.size()) {
        particles[index] = particles.back();
    }
    particles.pop_back();
}

void EffectSystem::emit(Handle h, Instance& in, int emitter, int count, const WorldPoint* origin,
                        WorldPoint velocity, int depth, double spreadSeconds) {
    const EffectDefinition& effect = *in.effect;
    const EmitterDef& e = effect.emitters[std::size_t(emitter)];
    EmitterState& st = in.emitters[std::size_t(emitter)];
    const int priority = priorityOf(effect);
    const auto emitterKey = std::uint32_t(emitter);
    const std::span<const double> params(in.parameters);
#ifdef PRKOS_EFFECT_INSPECTION
    Emission batch{h, steps, emitter, priority, count, count, 0, 0, effect.cost.mayThin};
    if (observer) {
        const int offered = observer->allocate(batch);
        if (priority > 0 && effect.cost.mayThin) {
            batch.granted = std::clamp(offered, 0, count);
        }
    }
#endif
    for (int k = 0; k < count; k++) {
        // Every planned birth takes its ordinal, kept or not, so the kept ones do not change with quality.
        const std::uint32_t ordinal = st.births++;
        const auto u = [&](Draw what) { return uniform(in.seed, emitterKey, ordinal, what); };
        const bool keep =
#ifdef PRKOS_EFFECT_INSPECTION
            k < batch.granted &&
#endif
            (priority == 0 || !effect.cost.mayThin || u(Draw::Keep) < quality.keep[std::size_t(priority)]);
        if (config.recordBirths) {
            log.push_back({steps, in.serial, emitter, ordinal, keep, 'b'});
        }
        if (!keep) {
            stats.thinned[std::size_t(priority)]++;
            continue;
        }
        if (in.alive >= effect.cost.maxParticles ||
            particles.size() >= std::size_t(config.particleCapacity)) {
            stats.capacityOverflows++;
            // An essential birth takes the place of the oldest particle of the least important effect.
            std::size_t victim = particles.size();
            int victimPriority = 0;
            double victimAge = -1;
            if (priority == 0 && particles.size() >= std::size_t(config.particleCapacity)) {
                for (std::size_t i = 0; i < particles.size(); i++) {
                    const Instance* other = instances.get(particles[i].instance);
                    const int op = other ? priorityOf(*other->effect) : 3;
                    if (op > victimPriority ||
                        (op == victimPriority && op > 0 && particles[i].age > victimAge)) {
                        victim = i;
                        victimPriority = op;
                        victimAge = particles[i].age;
                    }
                }
            }
            if (victim < particles.size() && victimPriority > 0) {
                stats.evicted[std::size_t(victimPriority)]++;
                removeParticle(victim);
            } else {
#ifdef PRKOS_EFFECT_INSPECTION
                ++batch.capacity;
#endif
                stats.rejected[std::size_t(priority)]++;
                continue;
            }
        }

        // Where it is born: a point of the emitter's shape, in the instance's frame (or around an event).
        const EmitterShape& s = e.shape;
        WorldPoint local = s.offset;
        switch (s.kind) {
        case EmitterShapeKind::Point:
            break;
        case EmitterShapeKind::Segment: {
            const double t = u(Draw::PositionU);
            local = {s.offset.x + (s.to.x - s.offset.x) * t, s.offset.y + (s.to.y - s.offset.y) * t};
            break;
        }
        case EmitterShapeKind::Disc: {
            const double angle = u(Draw::PositionU) * twoPi;
            const double r = s.edgeOnly ? s.radius : s.radius * std::sqrt(u(Draw::PositionV));
            local = {s.offset.x + r * std::cos(angle), s.offset.y + r * std::sin(angle)};
            break;
        }
        case EmitterShapeKind::Box: {
            const double a = u(Draw::PositionU), b = u(Draw::PositionV);
            if (s.edgeOnly) {
                // A point on the perimeter, uniform along its length.
                const double w = 2 * s.halfSize.x, hgt = 2 * s.halfSize.y, along = a * 2 * (w + hgt);
                if (along < w) {
                    local = {s.offset.x - s.halfSize.x + along, s.offset.y - s.halfSize.y};
                } else if (along < w + hgt) {
                    local = {s.offset.x + s.halfSize.x, s.offset.y - s.halfSize.y + along - w};
                } else if (along < 2 * w + hgt) {
                    local = {s.offset.x + s.halfSize.x - (along - w - hgt), s.offset.y + s.halfSize.y};
                } else {
                    local = {s.offset.x - s.halfSize.x, s.offset.y + s.halfSize.y - (along - 2 * w - hgt)};
                }
            } else {
                local = {s.offset.x + (2 * a - 1) * s.halfSize.x, s.offset.y + (2 * b - 1) * s.halfSize.y};
            }
            break;
        }
        }
        const ParticleDef& d = e.particle;
        Particle p;
        p.instance = h;
        p.emitter = emitter;
        p.ordinal = ordinal;
        p.depth = depth;
        const double scale = in.transform.scale;
        if (origin) {
            const WorldPoint r = rotate({(local.x - s.offset.x) * scale, (local.y - s.offset.y) * scale},
                                        in.transform.rotationRad);
            p.position = {origin->x + r.x, origin->y + r.y};
            if (e.space == Space::Local) {
                // Keep it in the instance's frame: undo the transform of the event's place.
                const WorldPoint back =
                    rotate({p.position.x - in.transform.position.x, p.position.y - in.transform.position.y},
                           -in.transform.rotationRad);
                p.position = {back.x / scale, back.y / scale};
            }
        } else {
            p.position = e.space == Space::World ? toWorld(in, local) : local;
        }
        const double direction = d.directionRad + (u(Draw::Direction) - .5) * d.spreadRad +
                                 (e.space == Space::Local ? 0 : in.transform.rotationRad);
        const double speed = d.speed.at(u(Draw::Speed), params) * (e.space == Space::Local ? 1 : scale);
        p.velocity = {std::cos(direction) * speed + velocity.x * d.inheritVelocity,
                      std::sin(direction) * speed + velocity.y * d.inheritVelocity};
        if (!origin && e.space == Space::World) {
            p.velocity.x += in.transform.velocity.x * d.inheritVelocity;
            p.velocity.y += in.transform.velocity.y * d.inheritVelocity;
        }
        p.lifetime = std::max(1e-3, d.lifetime.at(u(Draw::Lifetime), params));
        p.size = std::max(1e-4, d.size.at(u(Draw::Size), params)) * scale;
        p.rotation = d.rotation.at(u(Draw::Rotation), params);
        p.spin = d.spin.at(u(Draw::Spin), params);
        if (e.render.animation.randomPhase && e.render.texture >= 0) {
            const int frames = effect.textures[std::size_t(e.render.texture)].frames;
            p.phase = std::floor(u(Draw::Phase) * frames);
        }
        // Births of one step are spread over it, so a stream does not come out in clumps of one step: each
        // has lived `lead` seconds of the step when the step ends, and its first update covers only those.
        p.age = 0;
        p.bornStep = steps;
        p.lead = count > 1 ? spreadSeconds * (1 - (k + .5) / count) : 0;
        if (e.render.hasTrail()) {
            if (freeTrails.empty()) {
                freeTrails.push_back(int(trailPoints.size() / maxTrailPoints));
                trailPoints.resize(trailPoints.size() + maxTrailPoints);
            }
            p.trail = freeTrails.back();
            freeTrails.pop_back();
            trailTimes.resize(trailPoints.size());
        }
        particles.push_back(p);
        in.alive++;
#ifdef PRKOS_EFFECT_INSPECTION
        ++batch.born;
#endif
        stats.born[std::size_t(priority)]++;
        const WorldPoint at = e.space == Space::Local ? toWorld(in, p.position) : p.position;
        trigger(h, in, emitter, Trigger::Birth, at, p.velocity, depth, false);
    }
#ifdef PRKOS_EFFECT_INSPECTION
    if (observer) {
        observer->completed(batch);
    }
#endif
}

void EffectSystem::trigger(Handle h, Instance& in, int sourceIndex, Trigger what, WorldPoint at,
                           WorldPoint velocity, int depth, bool queue) {
    const EffectDefinition& effect = *in.effect;
    const EmitterDef& source = effect.emitters[std::size_t(sourceIndex)];
    EmitterState& st = in.emitters[std::size_t(sourceIndex)];
    for (std::size_t k = 0; k < source.events.size(); k++) {
        const EventDef& ev = source.events[k];
        if (ev.on != what) {
            continue;
        }
        // The events' own random stream: per source emitter and event, by the trigger ordinal.
        const std::uint32_t ordinal = st.triggers++;
        const auto key = std::uint32_t(0x10000 + sourceIndex * 256 + int(k));
        const auto refuse = [&] {
            stats.eventsRefused++;
            if (config.recordBirths) {
                log.push_back({steps, in.serial, sourceIndex, ordinal, false, 'x'});
            }
        };
        if (ev.probability < 1 && uniform(in.seed, key, ordinal, Draw::Probability) >= ev.probability) {
            continue; // chance said no: not a refusal
        }
        const int maxDepth = std::min(effect.cost.maxDepth, quality.subEmitterDepth);
        if (depth + 1 > maxDepth || in.eventsThisStep >= effect.cost.maxEventsPerStep) {
            refuse();
            continue;
        }
        if (ev.maxPerSecond > 0) {
            if (st.tokens[k] < 1) {
                refuse();
                continue;
            }
            st.tokens[k] -= 1;
        }
        int count = 1;
        if (ev.emitter >= 0) {
            const double c = ev.count.at(uniform(in.seed, key, ordinal, Draw::Count), in.parameters);
            count = int(std::floor(c));
            if (uniform(in.seed, key, ordinal, Draw::Colour) < c - count) {
                count++; // the fraction is a chance of one more
            }
        }
        if (count <= 0) {
            continue; // the drawn count was none: nothing to start, and no limit refused it
        }
        count = std::min(count, effect.cost.maxChildren - in.children);
        if (count <= 0) {
            refuse();
            continue;
        }
        in.eventsThisStep++;
        in.children += count;
        stats.eventsFired++;
        if (config.recordBirths) {
            log.push_back({steps, in.serial, sourceIndex, ordinal, true, 'e'});
        }
        Pending p;
        p.due = systemTime + ev.delaySeconds;
        p.instance = h;
        p.emitter = ev.emitter;
        if (ev.emitter < 0) {
            p.effect = effects.find(ev.effect);
            if (!p.effect) {
                refuse(); // the library lost it since this effect was validated
                continue;
            }
        }
        p.position = at;
        p.velocity = {velocity.x * ev.inheritVelocity, velocity.y * ev.inheritVelocity};
        p.count = count;
        p.depth = depth + 1;
        if (ev.delaySeconds > 0) {
            pending.push_back(std::move(p));
            in.pending++;
        } else if (queue) {
            spawnQueue.push_back(std::move(p));
            in.pending++;
        } else {
            fire(p);
        }
    }
}

void EffectSystem::fire(const Pending& p) {
    Instance* in = instances.get(p.instance);
    if (!in || in->state == Instance::State::Ended) {
        return; // the recipient is gone, or a new one sits in its slot: the generation says so
    }
    if (p.emitter >= 0) {
        emit(p.instance, *in, p.emitter, p.count, &p.position, p.velocity, p.depth, 0);
    } else {
        startChildEffect(*in, p.instance, p.effect, p.position, p.depth);
    }
}

void EffectSystem::startChildEffect(Instance& parent, Handle parentHandle,
                                    const std::shared_ptr<const EffectDefinition>& e, WorldPoint at,
                                    int depth) {
    if (!e || instances.size() >= std::size_t(config.instanceCapacity)) {
        stats.capacityOverflows++;
        return;
    }
    Instance child;
    child.effect = e;
    child.serial = serials++;
    child.seed = instanceSeed(parent.seed, parent.childSerial++);
    child.transform = child.previousTransform = {
        .position = at, .rotationRad = parent.transform.rotationRad, .scale = parent.transform.scale};
    child.depth = depth;
    child.parent = parentHandle;
    child.released = true;
    prepareInstance(child);
    child.state = Instance::State::Playing;
    instances.insert(std::move(child)); // reserved: `parent` stays valid
}

void EffectSystem::endIfDone(Handle h, Instance& in) {
    using State = Instance::State;
    if (in.state == State::Playing || in.state == State::Stopping) {
        // Strictly after its own time: an effect whose only event is at 0 must run that step first.
        const bool own = in.state == State::Stopping || in.time > in.effect->ownSeconds();
        if (own && in.alive == 0 && in.pending == 0) {
            in.state = State::Ended;
        }
    }
    if (in.state == State::Ended && in.released) {
        // Children keep a handle to it; the generation makes it stale for them, which is what they need.
        instances.erase(h);
    }
}

void EffectSystem::step(double dt, const FrameInputs& inputs) {
    steps++;
    systemTime += dt;
    pushes.clear();
    std::swap(splatsThisStep, splatsForNextStep);
    splatsForNextStep.clear();
    using State = Instance::State;

    // 1. Instances: their clocks, parameters, emission, and what they do to the medium.
    for (const Handle h : instances.handles()) {
        Instance* inp = instances.get(h);
        if (!inp || (inp->state != State::Playing && inp->state != State::Stopping) || inp->paused) {
            continue;
        }
        Instance& in = *inp;
        const EffectDefinition& effect = *in.effect;
        const bool outside = !simulatedArea.expanded(effect.cost.reachM)
                                  .contains(in.transform.position.x, in.transform.position.y);
        if (outside && effect.cost.offscreen == Offscreen::Pause) {
            continue;
        }
        if (outside && effect.cost.offscreen == Offscreen::Cull) {
            killInstance(h, in);
            endIfDone(h, in);
            continue;
        }
        in.eventsThisStep = 0;
        for (std::size_t k = 0; k < in.parameters.size(); k++) {
            const Parameter& p = effect.parameters[k];
            if (in.parameters[k] != in.targets[k] && p.easeSeconds > 0) {
                in.easeTime[k] += dt;
                double f = std::min(1.0, in.easeTime[k] / p.easeSeconds);
                if (p.interpolation == Interpolation::Smooth) {
                    f = f * f * (3 - 2 * f);
                }
                in.parameters[k] = in.easeFrom[k] + (in.targets[k] - in.easeFrom[k]) * f;
                if (f >= 1) {
                    in.parameters[k] = in.targets[k];
                }
            }
        }
        for (std::size_t e = 0; e < in.emitters.size(); e++) {
            for (std::size_t k = 0; k < in.emitters[e].tokens.size(); k++) {
                const double perSecond = effect.emitters[e].events[k].maxPerSecond;
                // A tenth of a second's worth may be saved up, and always at least one.
                in.emitters[e].tokens[k] =
                    std::min(std::max(1.0, perSecond * .1), in.emitters[e].tokens[k] + perSecond * dt);
            }
        }
        const double t0 = in.time, t1 = t0 + dt;
        in.time = t1;
        const std::span<const double> params(in.parameters);

        if (in.state == State::Playing) {
            for (std::size_t ei = 0; ei < effect.emitters.size(); ei++) {
                const EmitterDef& e = effect.emitters[ei];
                if (e.spawnedOnly) {
                    continue;
                }
                const double l0 = t0 - e.timing.start, l1 = t1 - e.timing.start;
                if (l1 <= 0) {
                    continue;
                }
                // Continuous emission: the part of the step inside the emitter's active time.
                const double end = e.timing.duration > 0 && !e.timing.loop
                                       ? e.timing.duration
                                       : std::numeric_limits<double>::infinity();
                const double active = std::max(0.0, std::min(l1, end) - std::max(l0, 0.0));
                EmitterState& st = in.emitters[ei];
                st.carry += std::max(0.0, e.timing.rate.value(params)) * active;
                const auto n = int(std::floor(st.carry));
                st.carry -= n;
                if (n > 0) {
                    emit(h, in, int(ei), n, nullptr, {}, in.depth, active);
                }
                for (const Burst& b : e.timing.bursts) {
                    forEachDue(l0, l1, e.timing.duration, e.timing.loop, b.at, [&] {
                        const std::uint32_t key = 0x20000 + std::uint32_t(ei);
                        const double c = b.count.at(uniform(in.seed, key, st.triggers, Draw::Count), params);
                        int count = int(std::floor(c));
                        if (uniform(in.seed, key, st.triggers, Draw::Colour) < c - count) {
                            count++;
                        }
                        st.triggers++;
                        emit(h, in, int(ei), count, nullptr, {}, in.depth, 0);
                    });
                }
                for (const EventDef& ev : e.events) {
                    if (ev.on == Trigger::Time) {
                        forEachDue(l0, l1, e.timing.duration, e.timing.loop, ev.atSeconds, [&] {
                            trigger(h, in, int(ei), Trigger::Time, toWorld(in, e.shape.offset),
                                    in.transform.velocity, in.depth, false);
                        });
                    }
                }
            }
        }
        for (const MediumEventDef& m : effect.medium) {
            const WorldPoint local =
                m.followEmitter >= 0
                    ? WorldPoint{effect.emitters[std::size_t(m.followEmitter)].shape.offset.x + m.offset.x,
                                 effect.emitters[std::size_t(m.followEmitter)].shape.offset.y + m.offset.y}
                    : m.offset;
            MediumPush push{.kind = m.kind,
                            .centre = toWorld(in, local),
                            .radius = m.radius * in.transform.scale,
                            .amount = m.amount.value(params),
                            .width = m.width,
                            .speed = m.speed,
                            .directionRad = m.directionRad + in.transform.rotationRad,
                            .boundary = in.boundary};
            switch (m.kind) {
            case MediumKind::Puff:
            case MediumKind::Hollow:
            case MediumKind::Impulse:
                if (m.at >= t0 && m.at < t1) {
                    pushes.push_back(push); // once, in the step whose interval holds its time
                }
                break;
            case MediumKind::Shockwave:
                // It runs on after a stop: it has already happened.
                if (t1 > m.at && (t0 - m.at) * m.speed <= m.radius) {
                    // The last step reaches the full radius rather than passing it and being skipped.
                    push.ringRadius = std::min((t1 - m.at) * m.speed, m.radius);
                    pushes.push_back(push);
                }
                break;
            case MediumKind::Source:
            case MediumKind::Wind:
            case MediumKind::Vortex:
                if (in.state == State::Playing && t1 > m.at && (m.duration <= 0 || t0 < m.at + m.duration)) {
                    push.once = false;
                    pushes.push_back(push);
                }
                break;
            }
        }
        // A gentle stop has a deadline: whatever is left after it goes at once.
        if (in.state == State::Stopping && in.time - in.stoppedAt >= effect.cost.stopSeconds) {
            killInstance(h, in);
        }
    }

    // 2. Events whose delay ran out. Their recipients are checked by generation in fire().
    for (std::size_t i = 0; i < pending.size();) {
        if (pending[i].due <= systemTime + stepSlack) {
            const Pending p = std::move(pending[i]);
            pending[i] = std::move(pending.back());
            pending.pop_back();
            if (Instance* in = instances.get(p.instance)) {
                in->pending--;
            }
            fire(p);
        } else {
            i++;
        }
    }

    // 3. The medium, with the pushes of this step and the smoke particles put out in the last one.
    if (quality.medium) {
        fluid.step(dt, systemTime, pushes, splatsThisStep, inputs.obstacles.collision,
                   config.idleFlow || !particles.empty(), quality.adaptiveSmoke);
    }

    // 4. Particles read the finished medium. Their events wait in a queue until the loop is done.
    const auto& solids = inputs.particleSolids;
    const auto& mask = inputs.obstacles.collision;
    const double probe = solids.contains ? .5 * std::max(.001, solids.cellM)
                         : mask.empty()  ? .05
                                         : .5 * mask.map.cellWidth();
    for (std::size_t i = 0; i < particles.size();) {
        Particle& p = particles[i];
        Instance* inp = instances.get(p.instance);
        if (!inp || inp->paused) {
            i++;
            continue;
        }
        Instance& in = *inp;
        const EmitterDef& e = in.effect->emitters[std::size_t(p.emitter)];
        const ParticleDef& d = e.particle;
        const auto worldOf = [&](WorldPoint q) { return e.space == Space::Local ? toWorld(in, q) : q; };
        // Born before this step's update: only the part of the step it has lived.
        const double h = p.bornStep == steps ? p.lead : dt;
#ifdef PRKOS_EFFECT_INSPECTION
        ++updates;
#endif
        p.age += h;
        if (p.age >= p.lifetime) {
            trigger(p.instance, in, p.emitter, Trigger::Death, worldOf(p.position), p.velocity, p.depth,
                    true);
            removeParticle(i);
            continue;
        }
        if (!p.stuck) {
            p.velocity.x += d.acceleration.x * h;
            p.velocity.y += d.acceleration.y * h;
            const double keep = 1 / (1 + d.drag * h); // implicit: stable however large drag * h is
            p.velocity = {p.velocity.x * keep, p.velocity.y * keep};
            if (d.followMedium > 0 && e.space == Space::World) {
                const WorldPoint m = fluid.velocityAt(p.position);
                const double k = d.followMedium * h / (1 + d.followMedium * h);
                p.velocity = {p.velocity.x + (m.x - p.velocity.x) * k,
                              p.velocity.y + (m.y - p.velocity.y) * k};
            }
            WorldPoint next{p.position.x + p.velocity.x * h, p.position.y + p.velocity.y * h};
            bool died = false;
            if (d.collision != Collision::None && e.space == Space::World) {
                // March the segment in steps of half a probe cell: a fast spark must not pass a thin wall.
                const double dx = next.x - p.position.x, dy = next.y - p.position.y;
                const int marches = std::max(1, int(std::ceil(std::sqrt(dx * dx + dy * dy) / probe)));
                WorldPoint free = p.position;
                bool hit = false;
                for (int s = 1; s <= marches && !hit; s++) {
                    const WorldPoint q{p.position.x + dx * s / marches, p.position.y + dy * s / marches};
                    if (solid(q, inputs)) {
                        hit = true;
                    } else {
                        free = q;
                    }
                }
                if (hit) {
                    if (!p.touching) {
                        ++stats.contacts;
                        trigger(p.instance, in, p.emitter, Trigger::Contact, free, p.velocity, p.depth, true);
                    }
                    p.touching = true;
                    switch (d.collision) {
                    case Collision::Die:
                        trigger(p.instance, in, p.emitter, Trigger::Death, free, p.velocity, p.depth, true);
                        died = true;
                        break;
                    case Collision::Bounce: {
                        const WorldPoint n = normalAt(free, {-p.velocity.x, -p.velocity.y}, inputs);
                        const double vn = p.velocity.x * n.x + p.velocity.y * n.y;
                        if (vn < 0) {
                            const WorldPoint tangent{p.velocity.x - n.x * vn, p.velocity.y - n.y * vn};
                            const double keepAlong = 1 - d.friction;
                            p.velocity = {tangent.x * keepAlong - n.x * vn * d.restitution,
                                          tangent.y * keepAlong - n.y * vn * d.restitution};
                        }
                        next = free;
                        break;
                    }
                    case Collision::Stick:
                        p.velocity = {};
                        p.stuck = true;
                        next = free;
                        break;
                    case Collision::None:
                        break;
                    }
                } else {
                    p.touching = false;
                }
            }
            if (died) {
                removeParticle(i);
                continue;
            }
            p.position = next;
        }
        p.rotation += p.spin * h;
        const WorldPoint world = worldOf(p.position);
        if (p.trail >= 0) {
            // A ring of the last points; a jump of the instance cuts the trail of particles that follow it.
            if (e.space == Space::Local && in.jumped) {
                p.trailCount = 0;
            }
            const std::size_t base = std::size_t(p.trail) * maxTrailPoints;
            const int capacity = std::min(e.render.trailPoints, maxTrailPoints);
            p.trailHead = (p.trailHead + 1) % capacity;
            trailPoints[base + std::size_t(p.trailHead)] = world;
            trailTimes[base + std::size_t(p.trailHead)] = systemTime;
            p.trailCount = std::min(p.trailCount + 1, capacity);
        }
        if (!d.densityOverLife.empty() && e.space != Space::Screen) {
            const float rate = d.densityOverLife.at(float(p.age / p.lifetime), 0);
            if (rate > 0) {
                splatsForNextStep.push_back({world, p.size / 2, rate, in.boundary});
            }
        }
        i++;
    }
    for (const Pending& p : spawnQueue) {
        if (Instance* in = instances.get(p.instance)) {
            in->pending--;
        }
        fire(p);
    }
    spawnQueue.clear();
    for (const Handle h : instances.handles()) {
        if (Instance* in = instances.get(h)) {
            in->jumped = false;
            endIfDone(h, *in);
        }
    }
}

const FrameProducts& EffectSystem::beginFrame(const FrameContext& frame, const FrameInputs& inputs) {
#ifdef PRKOS_EFFECT_INSPECTION
    updates = 0;
#endif
    const SimulationTelemetry kept = stats;
    stats = {};
    // Totals over all time survive the per-frame reset.
    stats.droppedSeconds = kept.droppedSeconds;
    stats.staleHandles = kept.staleHandles;
    stats.unknownEffects = kept.unknownEffects;
    stats.clampedParameters = kept.clampedParameters;

    applyReplacements(effects.commit());
    quality = nextQuality;
    for (const Command& c : commands) {
        apply(c);
    }
    commands.clear();

    for (const Handle h : instances.handles()) {
        if (auto* in = instances.get(h)) {
            updateBoundary(*in, inputs);
        }
    }
    products.visible = visibleRect(frame.current);
    simulatedArea = products.visible.expanded(frame.marginM);
    products.simulated = simulatedArea;
    if (quality.medium) {
        fluid.place(simulatedArea, quality.mediumDensity, quality.mediumVelocity, frame.cameraCut);
    }

    const double dt = config.stepSeconds;
    if (!frame.paused) {
        accumulator += std::max(0.0, frame.elapsedSeconds);
        while (accumulator + stepSlack >= dt && stats.steps < config.maxSteps) {
            step(dt, inputs);
            accumulator -= dt;
            stats.steps++;
        }
        if (accumulator + stepSlack >= dt) {
            // Past a stall the time is dropped, not caught up: a burst of steps would make the next frame
            // late too.
            const double drop = std::floor((accumulator + stepSlack) / dt);
            stats.droppedSteps = int(drop);
            stats.droppedSeconds += drop * dt;
            accumulator -= drop * dt;
        }
        accumulator = std::max(accumulator, 0.0);
    }
    products.interpolation = accumulator / dt;
    products.simulatedSeconds = systemTime;
    finishFrame(frame, inputs);
    return products;
}

void EffectSystem::finishFrame(const FrameContext& frame, const FrameInputs& inputs) {
    products.frame = frame.frame;
    products.sprites.clear();
    products.ribbons.clear();
    products.splats.clear();
    products.sources.assign(inputs.sources.begin(), inputs.sources.end());

    // Lights of effects: in the plane's emission like the game's own sources.
    for (const Handle h : instances.handles()) {
        const Instance* in = instances.get(h);
        if (!in || in->state != Instance::State::Playing) {
            continue;
        }
        const EffectDefinition& effect = *in->effect;
        for (std::size_t li = 0; li < effect.lights.size(); li++) {
            const LightDef& l = effect.lights[li];
            const double t = in->time - l.start;
            if (t < 0 || (l.duration > 0 && t >= l.duration)) {
                continue;
            }
            const float shape = l.overTime.at(l.duration > 0 ? float(t / l.duration) : 0.f, 1.f);
            const double intensity = l.intensity.value(in->parameters) * shape;
            if (!(intensity > 0)) {
                continue;
            }
            WorldPoint local = l.offset;
            if (l.followEmitter >= 0) {
                const WorldPoint o = effect.emitters[std::size_t(l.followEmitter)].shape.offset;
                local = {local.x + o.x, local.y + o.y};
            }
            LightSource s;
            // Ids of effect lights have the top bit set, so they never meet ids the game gives its sources.
            s.id = (std::uint64_t{1} << 63) | (std::uint64_t(in->serial) << 16) | li;
            s.shape = l.shape;
            s.position = toWorld(*in, local);
            if (in->boundary && !in->boundary->contains(s.position))
                continue;
            s.to = toWorld(*in, {local.x + l.to.x - l.offset.x, local.y + l.to.y - l.offset.y});
            s.radius = l.radius * in->transform.scale;
            s.halfSize = {l.halfSize.x * in->transform.scale, l.halfSize.y * in->transform.scale};
            s.colour = l.colour;
            s.intensity = intensity;
            s.directional = l.directional;
            s.directionRad = l.directionRad + in->transform.rotationRad;
            s.apertureRad = l.apertureRad;
            s.alsoIn3D = l.alsoIn3D;
            s.opaque = l.opaque;
            products.sources.push_back(s);
        }
    }

    // Particles: sprites, trails and what they put into the fields.
    for (const Particle& p : particles) {
        const Instance* in = instances.get(p.instance);
        if (!in) {
            continue;
        }
        const EffectDefinition& effect = *in->effect;
        const EmitterDef& e = effect.emitters[std::size_t(p.emitter)];
        const ParticleDef& d = e.particle;
        const RenderDef& r = e.render;
        const auto t = float(p.age / p.lifetime);
        const WorldPoint at = e.space == Space::Local ? toWorld(*in, p.position) : p.position;
        const float size = float(p.size) * d.sizeOverLife.at(t, 1.f);
        const Rgb colour = d.colourOverLife.at(t, Rgb{1, 1, 1});
        const float alpha = d.alphaOverLife.at(t, 1.f);
        FlipbookFrame shown;
        if (r.texture >= 0) {
            Animation animation = r.animation;
            animation.interpolate =
                animation.interpolate && (quality.frameBlending || !effect.cost.mayStepFrames);
            shown =
                flipbookFrame(effect.textures[std::size_t(r.texture)], animation, p.age, p.lifetime, p.phase);
        }
        const Rgba premultiplied{colour.r * alpha, colour.g * alpha, colour.b * alpha,
                                 r.blend == Blend::Additive ? 0.f : alpha};
        const std::uint64_t key =
            (std::uint64_t(in->serial) << 40) | (std::uint64_t(p.emitter) << 32) | p.ordinal;
        if (r.kind == RenderKind::Sprite && !r.onlyThroughMedium && shown.visible && size > 0) {
            products.sprites.push_back({.position = at,
                                        .size = {size, size},
                                        .rotationRad = float(p.rotation),
                                        .colour = premultiplied,
                                        .frame = shown,
                                        .anchor = r.anchor,
                                        .effect = &effect,
                                        .texture = r.texture,
                                        .blend = r.blend,
                                        .group = r.group,
                                        .layer = r.layer,
                                        .screen = e.space == Space::Screen,
                                        .order = r.order,
                                        .bloomScale = r.bloomScale,
                                        .importance = r.importance,
                                        .sortKey = key});
            auto& sprite = products.sprites.back();
            // A bouncing fragment can reach around a corner. Its head and trail
            // both follow the swept collision path, even beyond the initial blast.
            const bool projectile = p.trail >= 0 && d.collision == Collision::Bounce;
            if (in->boundary && !projectile && e.space != Space::Screen && r.layer != Layer::Front) {
                sprite.boundary = in->boundary;
                // A bottom-anchored rising plume flattens under a ceiling and expands
                // sideways into the remaining open sectors.
                if (r.anchor.y > .9 && p.rotation == 0) {
                    const auto& rays = in->boundary->distances;
                    const double roof = rays[3 * rays.size() / 4];
                    const double height = std::min(sprite.size.y, roof / .8);
                    sprite.size.x += .55 * (sprite.size.y - height);
                    sprite.size.y = height;
                }
            }
        }
        if (p.trail >= 0 && p.trailCount > 1 && !r.onlyThroughMedium) {
            Ribbon ribbon;
#ifdef PRKOS_EFFECT_INSPECTION
            ribbon.serial = in->serial;
#endif
            const int capacity = std::min(r.trailPoints, maxTrailPoints);
            const std::size_t base = std::size_t(p.trail) * maxTrailPoints;
            const bool attached = r.kind == RenderKind::Sprite;
            ribbon.widthM = float(r.widthM * in->transform.scale);
            ribbon.softness = r.softness;
            const double tolerance = .18 * ribbon.widthM;
            int lastKept = p.trailCount;
            ribbon.points.reserve(std::size_t(p.trailCount));
            ribbon.fade.reserve(std::size_t(p.trailCount));
            for (int k = p.trailCount - 1; k >= 0; k--) {
                const int slot = ((p.trailHead - k) % capacity + capacity) % capacity;
                const double age = systemTime - trailTimes[base + std::size_t(slot)];
                if (age > r.trailSeconds) {
                    continue; // too old: the trail is only so long in time
                }
                const WorldPoint point = trailPoints[base + std::size_t(slot)];
                // Keep both ends and every bend. On fast fixed steps combine up to
                // three nearly straight spans, limiting interpolation error in metres.
                if (attached && k > 0 && !ribbon.points.empty() && lastKept - k < 3 &&
                    (lastKept - k + 1) * config.stepSeconds <= r.trailSeconds / 4) {
                    const auto a = ribbon.points.back();
                    const auto b = trailPoints[base + std::size_t((slot + 1) % capacity)];
                    const double fraction = double(lastKept - k) / (lastKept - k + 1);
                    const double dx = point.x - (a.x + fraction * (b.x - a.x));
                    const double dy = point.y - (a.y + fraction * (b.y - a.y));
                    if (dx * dx + dy * dy <= tolerance * tolerance)
                        continue;
                }
                lastKept = k;
                const float f = float(1 - age / r.trailSeconds);
                const float fade = attached ? r.trailStrength * f * f : f;
                // A fragment resting against a surface can repeat the contact point.
                // Keep one end cap there so coincident segments cannot pile up light.
                if (!ribbon.points.empty() && point == ribbon.points.back()) {
                    ribbon.fade.back() = fade;
                    continue;
                }
                ribbon.points.push_back(point);
                ribbon.fade.push_back(fade);
            }
            if (ribbon.points.size() > 1) {
                ribbon.colour = premultiplied;
                ribbon.effect = &effect;
                ribbon.texture = attached ? -1 : r.texture;
                ribbon.blend = r.blend;
                ribbon.group = r.group;
                ribbon.layer = r.layer;
                ribbon.order = r.order;
                products.ribbons.push_back(std::move(ribbon));
            }
        }
        if (e.space == Space::Screen) {
            continue; // nothing of a screen effect enters the plane without a projection
        }
        FieldSplat splat;
        splat.centre = at;
        splat.radius = size / 2;
        const float emission = d.emissionOverLife.at(t, 0.f);
        splat.emission = colour * emission;
        splat.density = r.density.kind != ChannelKind::None ? r.density.scale * alpha : 0.f;
        splat.occlusion = std::max(d.occlusionOverLife.at(t, 0.f),
                                   r.occlusion.kind != ChannelKind::None ? r.occlusion.scale * alpha : 0.f);
        if (splat.emission.peak() > 0 || splat.density > 0 || splat.occlusion > 0) {
            splat.effect = &effect;
            splat.texture = r.texture;
            splat.frame = shown;
            splat.emissionChannel = r.emission;
            splat.densityChannel = r.density;
            splat.occlusionChannel = r.occlusion;
            splat.rotationRad = float(p.rotation);
            products.splats.push_back(splat);
        }
    }

    // Beams: a strip along each beam emitter's polyline (or its segment, for one that has none yet), its
    // light sampled along its length.
    for (const Handle h : instances.handles()) {
        const Instance* in = instances.get(h);
        if (!in || in->state != Instance::State::Playing) {
            continue;
        }
        const EffectDefinition& effect = *in->effect;
        for (std::size_t ei = 0; ei < effect.emitters.size(); ei++) {
            const EmitterDef& e = effect.emitters[ei];
            if (e.render.kind != RenderKind::Beam) {
                continue;
            }
            const bool own = in->emitters[ei].polyline.size() > 1;
            std::vector<WorldPoint> segment;
            std::vector<float> segmentFades;
            if (!own && e.shape.kind == EmitterShapeKind::Segment) {
                constexpr int parts = 24;
                for (int k = 0; k <= parts; ++k) {
                    const double f = double(k) / parts;
                    const WorldPoint from = e.shape.offset, to = e.shape.to;
                    segment.push_back({from.x + (to.x - from.x) * f, from.y + (to.y - from.y) * f});
                    segmentFades.push_back(float(4 * f * (1 - f)));
                }
            }
            const std::vector<WorldPoint>& line = own ? in->emitters[ei].polyline : segment;
            const std::vector<float>& fades = own ? in->emitters[ei].fades : segmentFades;
            if (line.size() < 2) {
                continue;
            }
            Ribbon ribbon;
#ifdef PRKOS_EFFECT_INSPECTION
            ribbon.serial = in->serial;
#endif
            const Rgb colour = e.particle.colourOverLife.at(0, Rgb{1, 1, 1});
            const float alpha = e.particle.alphaOverLife.at(0, 1.f);
            // An arc flickers: interior points move sideways, anew 30 times a second, by the seed.
            const auto slot = std::uint32_t(std::max(0.0, in->time) * 30);
            for (std::size_t k = 0; k < line.size(); k++) {
                WorldPoint q = toWorld(*in, line[k]);
                if (k > 0 && k + 1 < line.size() && e.particle.spreadRad > 0) {
                    const WorldPoint a = toWorld(*in, line[k - 1]), b = toWorld(*in, line[k + 1]);
                    const double dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
                    if (len > 1e-9) {
                        const double off = (uniform(in->seed, std::uint32_t(ei),
                                                    slot * 4096 + std::uint32_t(k), Draw::PositionU) -
                                            .5) *
                                           e.particle.spreadRad * e.render.widthM * 8;
                        q = {q.x - dy / len * off, q.y + dx / len * off};
                    }
                }
                ribbon.points.push_back(q);
                ribbon.fade.push_back(k < fades.size() ? std::clamp(fades[k], 0.f, 1.f) : 1.f);
            }
            ribbon.widthM = float(e.render.widthM * in->transform.scale);
            ribbon.softness = e.render.softness;
            ribbon.colour = {colour.r * alpha, colour.g * alpha, colour.b * alpha,
                             e.render.blend == Blend::Additive ? 0.f : alpha};
            ribbon.effect = &effect;
            ribbon.texture = e.render.texture;
            ribbon.blend = e.render.blend;
            ribbon.group = e.render.group;
            ribbon.layer = e.render.layer;
            ribbon.order = e.render.order;
            const float perMetre = e.particle.emissionOverLife.at(0, 0.f);
            if (perMetre > 0 && e.space != Space::Screen) {
                // Light along the length: one splat per width (at least every quarter metre), the power of
                // the piece it stands for, so the total does not depend on how finely it is sampled.
                const double spacing = std::max(double(ribbon.widthM), .25);
                for (std::size_t k = 1; k < ribbon.points.size(); k++) {
                    const WorldPoint a = ribbon.points[k - 1], b = ribbon.points[k];
                    const double len = std::hypot(b.x - a.x, b.y - a.y);
                    const int n = std::max(1, int(std::ceil(len / spacing)));
                    for (int s = 0; s < n; s++) {
                        const double f = (s + .5) / n;
                        FieldSplat splat;
                        splat.centre = {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
                        splat.radius = ribbon.widthM;
                        const double fade = ribbon.fade[k - 1] + (ribbon.fade[k] - ribbon.fade[k - 1]) * f;
                        if (fade <= 0) {
                            continue;
                        }
                        splat.emission = colour * float(perMetre * fade * len / n);
                        products.splats.push_back(splat);
                    }
                }
            }
            products.ribbons.push_back(std::move(ribbon));
        }
    }

    // Drawing order: layer, then the element's order, then birth. Stable, so equal keys keep their place.
    std::stable_sort(products.sprites.begin(), products.sprites.end(),
                     [](const SpriteInstance& a, const SpriteInstance& b) {
                         if (a.layer != b.layer) {
                             return a.layer < b.layer;
                         }
                         if (a.order != b.order) {
                             return a.order < b.order;
                         }
                         return a.sortKey < b.sortKey;
                     });
    stats.instances = int(instances.size());
    stats.particles = int(particles.size());
    stats.sources = int(products.sources.size());
    stats.splats = int(products.splats.size());
}

void EffectSystem::resetWorld() {
    instances.clear();
    particles.clear();
    pending.clear();
    spawnQueue.clear();
    commands.clear();
    trailPoints.clear();
    trailTimes.clear();
    freeTrails.clear();
    splatsForNextStep.clear();
    splatsThisStep.clear();
    fluid.clear();
    accumulator = 0;
    log.clear();
}
} // namespace prkos::aether
