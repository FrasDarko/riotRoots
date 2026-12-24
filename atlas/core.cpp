#include "atlas/core.hpp"
#include <cmath>
#include <limits>
namespace atlas {
namespace {
using F = Field;
using M = Module;
using K = Kind;
constexpr Descriptor registry[] = {{F::Pause, M::World, "pause", "", K::Toggle},
                                   {F::Scale, M::World, "scale", "x", K::Scalar, 1, .05, 2},
                                   {F::Step, M::World, "step", "tick", K::Action},
                                   {F::Fly, M::World, "fly", "", K::Toggle},
                                   {F::LockView, M::World, "reference", "", K::Toggle},
                                   {F::Occlusion, M::Sokrat, "occlusion", "", K::Mode, 0, 0, 2},
                                   {F::Hold, M::Sokrat, "hold", "", K::Toggle},
                                   {F::Budget, M::Sokrat, "budget", "births/tick", K::Integer, 128, 0, 128},
                                   {F::Spawn, M::Aether, "spawn", "", K::Action},
                                   {F::Restart, M::Aether, "restart", "", K::Action},
                                   {F::Loop, M::Aether, "loop", "s", K::Action, 0, 0, 10},
                                   {F::Obstacle, M::Aether, "obstacle", "", K::Action},
                                   {F::Fog, M::Aether, "fog", "", K::Action},
                                   {F::Quality, M::Aether, "fx-quality", "", K::Action},
                                   {F::Light, M::Aether, "light", "", K::Action},
                                   {F::RemoveLight, M::Aether, "remove-light", "", K::Action},
                                   {F::Freeze, M::Aether, "freeze", "", K::Action},
                                   {F::Resume, M::Aether, "resume", "", K::Action},
                                   {F::Stop, M::Aether, "stop", "", K::Action},
                                   {F::Kill, M::Aether, "kill", "", K::Action},
                                   {F::Solo, M::Aether, "solo", "", K::Action},
                                   {F::Parameter, M::Aether, "parameter", "schema", K::Scalar, 0, -1e9, 1e9},
                                   {F::Reload, M::Aether, "reload", "", K::Action},
                                   {F::Stress, M::Aether, "stress", "", K::Action},
                                   {F::Overdraw, M::Capture, "overdraw", "", K::Action},
                                   {F::Record, M::Capture, "record", "", K::Action},
                                   {F::Mark, M::Capture, "marker", "", K::Action},
                                   {F::Export, M::Capture, "export", "", K::Action},
                                   {F::ResetField, M::World, "reset", "", K::Action},
                                   {F::ResetModule, M::World, "module", "", K::Action},
                                   {F::ResetAll, M::World, "reset-all", "", K::Action},
                                   {F::Shutdown, M::World, "shutdown", "", K::Action}};
static_assert([] {
    if (std::size(registry) != size_t(F::Count)) {
        return false;
    }
    for (size_t i = 0; i < std::size(registry); ++i) {
        if (size_t(registry[i].id) != i) {
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (registry[j].name == registry[i].name) {
                return false;
            }
        }
    }
    return true;
}());
} // namespace
std::span<const Descriptor> fields() {
    return registry;
}
const Descriptor& describe(Field id) {
    return registry[size_t(id)];
}
const char* reason(Status result) {
    static constexpr const char* labels[] = {"Pending",
                                             "Applied",
                                             "Invalid value or target",
                                             "Expired target",
                                             "Revision conflict",
                                             "Duplicate sequence",
                                             "Queue full",
                                             "Unsupported here",
                                             "Busy",
                                             "Pool full",
                                             "Invalid asset, kept previous version",
                                             "Superseded"};
    return labels[size_t(result)];
}
Status Controls::validate(const Command& c) const {
    if (c.target.world != epoch) {
        return Status::Stale;
    }
    if (c.field >= F::Count || !std::isfinite(c.value) || !std::isfinite(c.position.x) ||
        !std::isfinite(c.position.y)) {
        return Status::Invalid;
    }
    if ((c.field == F::ResetField && (c.index < 0 || c.index >= (c.target.instance ? 32 : int(F::Count)))) ||
        (c.field == F::ResetModule && (c.index < 0 || c.index > int(M::Capture)))) {
        return Status::Invalid;
    }
    const auto& d = describe(c.field);
    if (c.value < d.low || c.value > d.high ||
        (d.kind != K::Scalar && c.field != F::Loop && std::trunc(c.value) != c.value)) {
        return Status::Invalid;
    }
    return Status::Applied;
}
void Controls::ack(const Command& c, Id tick, Status s) {
    responses.push({c.seq, tick, version, c.field, s, c.value});
}
Status Controls::post(Command c) {
    auto reject = [&](Status s) {
        ack(c, 0, s);
        return s;
    };
    if (c.seq <= last) {
        return reject(Status::Duplicate);
    }
    last = c.seq;
    next = std::max(next, last);
    if (auto s = validate(c); s != Status::Applied) {
        return reject(s);
    }
    if (c.field == F::Shutdown || c.field == F::ResetAll) {
        if (rescue && rescue->field == F::Shutdown) {
            return reject(Status::Cancelled);
        }
        if (rescue) {
            ack(*rescue, 0, Status::Cancelled);
        }
        rescue = c;
        return Status::Pending;
    }
    if (describe(c.field).kind != K::Action) {
        for (size_t i = pending; i > 0; --i) {
            auto& q = queue[i - 1];
            if (describe(q.field).kind == K::Action) {
                break;
            }
            if (q.field == c.field && q.target == c.target && q.index == c.index) {
                ack(q, 0, Status::Cancelled);
                q = c;
                return Status::Pending;
            }
        }
    }
    if (pending == capacity) {
        return reject(Status::Full);
    }
    queue[pending++] = c;
    return Status::Pending;
}
void Controls::change(const Command& c) {
    if (c.field == F::Shutdown || c.field == F::ResetAll) {
        layer = {};
    } else if (c.field == F::ResetField) {
        if (!c.target.instance) {
            layer[size_t(c.index)].reset();
        }
    } else if (c.field == F::ResetModule) {
        for (auto& d : registry) {
            if (int(d.owner) == c.index) {
                layer[size_t(d.id)].reset();
            }
        }
    } else if (describe(c.field).kind != K::Action && c.field != F::Parameter) {
        auto& dst = layer[size_t(c.field)];
        if (c.value == describe(c.field).base) {
            dst.reset();
        } else {
            dst = c.value;
        }
    } else if (c.field != F::Parameter && c.field != F::Reload && c.field != F::Fog && c.field != F::Light &&
               c.field != F::RemoveLight && c.field != F::Quality) {
        return;
    }
    ++version;
}
Status Controls::applyGroup(std::span<const Command> group, Id tick) {
    Status result = Status::Applied;
    Id seq = last;
    for (const auto& c : group) {
        result = validate(c);
        if (result != Status::Applied) {
            break;
        }
        if (c.revision != version) {
            result = Status::Conflict;
            break;
        }
        if (c.seq <= seq) {
            result = Status::Duplicate;
            break;
        }
        seq = c.seq;
        if (c.field == F::Parameter || describe(c.field).kind == K::Action) {
            result = Status::Invalid;
            break;
        }
    }
    if (result == Status::Applied && !group.empty()) {
        const auto revised = version + 1;
        for (auto& c : group) {
            change(c);
        }
        version = revised;
        last = seq;
        next = std::max(seq, next);
    }
    for (auto& c : group) {
        ack(c, tick, result);
    }
    return result;
}
int Controls::overrides() const {
    return int(std::ranges::count_if(layer, [](auto x) { return x.has_value(); }));
}
double chartCeiling(const Ring<Frame, 3600>& frames, size_t count, double target) {
    double peak = 0;
    for (size_t i = frames.count - std::min(frames.count, count); i < frames.count; ++i) {
        const auto& f = frames[i];
        if (std::isfinite(f.ms)) {
            peak = std::max(peak, f.ms);
        }
        if (f.gpuState == Validity::Measured && std::isfinite(f.gpu)) {
            peak = std::max(peak, f.gpu);
        }
    }
    // Leave room above spikes and change scale in half-budget steps to keep steady loads still.
    const double step = target * .5;
    return std::max(2 * target, std::ceil(peak * 1.1 / step) * step);
}
bool History::resolve(Key key, Id device, Id currentDevice, double ms) {
    if (device == currentDevice && std::isfinite(ms) && ms > 0 && frames.count &&
        frames.last().key.world == key.world) {
        const auto delta = frames.last().key.frame - key.frame;
        if (delta < frames.count) {
            auto& target =
                frames.data[(frames.cursor + frames.data.size() - 1 - size_t(delta)) % frames.data.size()];
            if (target.key == key && target.gpuState == Validity::Pending) {
                target.gpu = ms;
                target.gpuState = Validity::Measured;
                return true;
            }
        }
    }
    ++late;
    return false;
}
} // namespace atlas
