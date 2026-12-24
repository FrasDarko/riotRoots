/// @file
/// @brief One game-thread command boundary. The UI reads the last completed frame and queues edits.
/// @code
/// atlas::Controls c;
/// c.post(c.make(atlas::Field::Pause, 1));
/// c.drain(42, [](auto&) { return atlas::Status::Applied; });
/// @endcode
#pragma once
#include "prkos/aether/handles.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/sokrat/emission.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace atlas {
using Id = std::uint64_t;
using Handle = prkos::aether::Handle;
struct Target {
    Id world = 1;
    Handle instance{};
    bool operator==(const Target&) const = default;
};
struct Key {
    Id world{}, frame{}, tick{};
    unsigned view{};
    bool operator==(const Key&) const = default;
};
enum class Validity { Measured, Estimated, Pending, Stale, Lost, Unsupported };
enum class Module { World, Sokrat, Aether, Capture };
enum class Kind { Toggle, Mode, Scalar, Integer, Action };
enum class Field {
    Pause,
    Scale,
    Step,
    Fly,
    LockView,
    Occlusion,
    Hold,
    Budget,
    Spawn,
    Restart,
    Loop,
    Obstacle,
    Fog,
    Quality,
    Light,
    RemoveLight,
    Freeze,
    Resume,
    Stop,
    Kill,
    Solo,
    Parameter,
    Reload,
    Stress,
    Overdraw,
    Record,
    Mark,
    Export,
    ResetField,
    ResetModule,
    ResetAll,
    Shutdown,
    Count
};
struct Descriptor {
    Field id;
    Module owner;
    std::string_view name, unit;
    Kind kind;
    double base = 0, low = 0, high = 1;
};
const Descriptor& describe(Field id);
std::span<const Descriptor> fields();
enum class Status {
    Pending,
    Applied,
    Invalid,
    Stale,
    Conflict,
    Duplicate,
    Full,
    Unsupported,
    Busy,
    Capacity,
    BadAsset,
    Cancelled
};
const char* reason(Status result);
/// World-space atmosphere. Positive gradients increase density below the reference height.
struct Fog {
    float density{}, gradient{}, smoke = 1;
    double referenceY{};
    std::array<float, 3> colour{.51f, .58f, .655f};
    bool operator==(const Fog&) const = default;
};
/// Controls for Aether's target planner and light transfer on the play plane.
struct PreviewQuality {
    int profile = 1, step = 0, lightLimit = 128, outputWidth = 384, memoryMiB = 64;
    bool shadows = true, level = true, localLights = false, reuse = true;
    float coverage = 1, thinKeep = .5f, sharpness = 6, sigmaPlane = 1.2f, scatter = 2;
    bool operator==(const PreviewQuality&) const = default;
};
/// One editable point light on the play plane, shared by the scene and the medium.
struct PointLight {
    prkos::WorldPoint position{};
    float reachM = 4, strength = 1, radiusM = .05f;
    std::array<float, 3> colour{1, .78f, .52f};
};
struct Command {
    Id seq{}, revision{};
    Target target;
    Field field{};
    double value{};
    int index = 0;
    prkos::WorldPoint position{};
    std::uint32_t seed = 42;
    Fog fog{};
    PreviewQuality quality{};
    PointLight light{};
};
struct Ack {
    Id seq{}, tick{}, revision{};
    Field field{};
    Status status{};
    double value{};
};
/// Fixed, oldest-first history. Referenced items are valid until the next write on this thread.
template <class T, size_t N> struct Ring {
    std::array<T, N> data{};
    size_t count{}, cursor{};
    Id lost{};
    void clear() {
        count = cursor = lost = 0;
    }
    void push(const T& item) {
        data[cursor] = item;
        cursor = (cursor + 1) % N;
        if (count == N) {
            ++lost;
        } else {
            ++count;
        }
    }
    const T& operator[](size_t i) const {
        return data[(cursor + N - count + i) % N];
    }
    const T& last() const {
        return (*this)[count - 1];
    }
};
/// Single producer and single consumer. Each owns its current slot until release.
template <class T, size_t N> class Mailbox {
    std::array<T, N + 1> data{};
    std::atomic<size_t> head{}, tail{};

public:
    std::atomic<Id> lost{};
    bool publish(const T& value) {
        auto at = head.load(std::memory_order_relaxed), next = (at + 1) % (N + 1);
        if (next == tail.load(std::memory_order_acquire)) {
            ++lost;
            return false;
        }
        data[at] = value;
        head.store(next, std::memory_order_release);
        return true;
    }
    bool take(T& out) {
        auto at = tail.load(std::memory_order_relaxed);
        if (at == head.load(std::memory_order_acquire)) {
            return false;
        }
        out = data[at];
        tail.store((at + 1) % (N + 1), std::memory_order_release);
        return true;
    }
};
/// Persistent controls are a layer over live configuration. Actions are forwarded once.
class Controls {
    static constexpr size_t capacity = 64;
    std::array<Command, capacity> queue{};
    size_t pending{};
    std::optional<Command> rescue;
    std::array<std::optional<double>, size_t(Field::Count)> layer{};
    Id next{}, last{}, epoch, version = 1;
    Status validate(const Command& c) const;
    void change(const Command& c);
    void ack(const Command& c, Id tick, Status result);

public:
    explicit Controls(Id world = 1) : epoch(world) {}
    Ring<Ack, 128> responses;
    Command make(Field field, double value = 0, Handle handle = {}, int index = 0) {
        return {++next, version, {epoch, handle}, field, value, index};
    }
    Id world() const {
        return epoch;
    }
    Id revision() const {
        return version;
    }
    double get(Field f) const {
        return layer[size_t(f)].value_or(describe(f).base);
    }
    bool changed(Field f) const {
        return layer[size_t(f)].has_value();
    }
    int overrides() const;
    Status post(Command c);
    /// Validate the complete group before publishing a single settings revision.
    Status applyGroup(std::span<const Command> group, Id tick);
    template <class Adapter> void drain(Id tick, Adapter apply) {
        const auto initial = version;
        for (size_t i = 0; i < pending; ++i) {
            auto& cmd = queue[i];
            Status result = rescue ? Status::Cancelled : validate(cmd);
            if (result == Status::Applied && cmd.revision != initial) {
                result = Status::Conflict;
            }
            if (result == Status::Applied) {
                result = apply(cmd);
                if (result == Status::Applied) {
                    change(cmd);
                }
            }
            ack(cmd, tick, result);
        }
        pending = 0;
        if (rescue) {
            auto c = *rescue;
            rescue.reset();
            auto result = apply(c);
            if (result == Status::Applied) {
                change(c);
            }
            ack(c, tick, result);
        }
    }
};
/// One render sample. CPU scopes are elapsed wall times in ms. GPU times have their own validity.
struct Frame {
    Key key;
    Id ns{}, revision{};
    double ms{}, interval{}, simulation{}, prepare{}, render{}, present{}, ui{}, submit{}, commands{},
        effects{}, collect{}, gpu{};
    Validity gpuState = Validity::Unsupported;
    unsigned draws{}, vertices{}, indices{}, batches{}, upload{}, lines{}, omitted{}, active{}, visible{},
        hidden{}, requested{}, granted{}, born{}, rejected{}, allocations{};
    float coverage{};
};
/// Upper bound in ms for the visible tail of the timeline, including measured GPU samples.
double chartCeiling(const Ring<Frame, 3600>& frames, size_t count, double target);
struct Decision {
    Id frame{}, tick{}, request{}, revision{};
    Handle instance;
    int emitter{}, priority{}, limit{}, demand{}, granted{}, born{}, capacity{};
    Id session{};
    prkos::sokrat::Grant::Reason reason{};
    const char* cause() const {
        using Reason = prkos::sokrat::Grant::Reason;
        return reason == Reason::Protected ? "protected"
               : reason == Reason::Limited ? "group limit"
                                           : "within budget";
    }
};
struct History {
    Ring<Frame, 3600> frames;
    Ring<Decision, 8192> events;
    Id late{};
    double seconds() const {
        return frames.count > 1 ? double(frames.last().ns - frames[0].ns) * 1e-9 : 0.;
    }
    bool resolve(Key key, Id device, Id currentDevice, double ms);
};
static_assert(2 * sizeof(History) < 6 * 1024 * 1024);
} // namespace atlas
