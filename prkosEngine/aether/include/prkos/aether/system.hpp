/// @file
/// @brief Effects as they play: instances and their lifetimes, particles in fixed steps, events, the medium.
/// @details `EffectSystem` owns everything that changes while effects play and nothing that draws. Once per
/// drawn frame the game calls `beginFrame`: it activates definitions staged in the library, applies the
/// commands given since the last frame (in the order they were given), runs as many fixed steps as the
/// elapsed game time holds (at most `maxSteps`; the rest is dropped and counted, never caught up later), and
/// lists what the frame shows: sprites, trails and beams to draw, light sources and splats for the plane's
/// fields. A paused frame runs no step and emits nothing.
///
/// Lifetimes: an instance is created stopped, plays after `start`, and ends by itself when its emitters,
/// lights and medium events are done and its last particle has died. `stop` ends it gently: no new
/// emission, while what lives finishes, for at most the definition's `cost.stopSeconds`. `kill` removes its
/// particles, lights and pending events at once; smoke it already put into the medium stays, as smoke does.
/// `release` hands the instance over: it is erased when it ends and its handle goes stale. A stale handle
/// changes nothing (each call reports it), and stopping twice is stopping once.
///
/// Randomness is drawn per birth from the instance seed, the emitter and the birth ordinal (`random.hpp`),
/// so the same seed and the same commands replay the same events, however the frames divide the time.
/// Lower quality keeps a stable subset of decorative births; ordinals are counted for every planned birth,
/// kept or not.
///
/// This is the CPU simulation. Particles with only visual consequences may later be simulated on the GPU
/// (`shaders/particleStep.comp`); the CPU keeps the ones whose events the effect's logic needs.
///
/// @code
///   using namespace prkos::aether;
///   EffectLibrary library(assetRoot);
///   library.stageFolder(assetRoot / "effects");
///   EffectSystem effects(library, {.stepSeconds = 1. / 120});
///   Handle boom = effects.create("explosion", {.position = at}, seed);
///   effects.start(boom);
///   effects.release(boom);                               // fire and forget
///   // each frame:
///   const FrameProducts& shown = effects.beginFrame(frame, inputs);
///   // shown.sprites, shown.sources, ... go to the renderer (reference.hpp or the GPU passes)
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/flipbook.hpp"
#include "prkos/aether/frame.hpp"
#include "prkos/aether/handles.hpp"
#include "prkos/aether/library.hpp"
#include "prkos/aether/medium.hpp"
#include "prkos/aether/telemetry.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::aether {
/// @brief Settings of the simulation that do not belong to one effect.
struct SystemSettings {
    double stepSeconds = 1. / 60; ///< Fixed step. A game with its own fixed step passes the same (1/120).
    int maxSteps = 4;             ///< Most steps per frame; more time than that is dropped and counted.
    int particleCapacity = 65536; ///< Most particles of all instances at once.
    int instanceCapacity = 4096;
    double teleportM = 2;      ///< A transform that moves further in one frame is a jump: trails break.
    bool recordBirths = false; ///< Keep a log of births and events (tests, replays, MichelsonMorley).
    /// When a new version of an effect has another layout, playing instances finish with the old one. A
    /// preview (MichelsonMorley) sets this to restart them with the new one instead.
    bool restartChangedLayouts = false;
    MediumSettings medium{};
    bool idleFlow = true; ///< Keep velocity available to external readers even without particles or smoke.
};

/// @brief What a quality profile lets the simulation keep (see quality.hpp for the whole profile).
struct SimulationQuality {
    /// Share of births kept by priority 0 (essential) to 3 (decorative). 0 is always 1.
    std::array<double, 4> keep{1, 1, 1, 1};
    bool frameBlending = true; ///< Flipbook interpolation for effects that allow stepping.
    int subEmitterDepth = 8;   ///< Lowers every effect's maxDepth to at most this.
    bool medium = true;        ///< Step the CPU medium (off: particles follow wind and swirl only).
    /// Grids of the CPU medium. Smaller than the GPU's: the CPU form serves the reference renderer, the
    /// tests and particles that follow the flow, which a coarse velocity field serves well.
    GridSize mediumDensity{240, 135};
    GridSize mediumVelocity{120, 68};
    bool adaptiveSmoke = false;
};

/// @brief One element to draw: a sprite, or one segment of a trail or a beam.
struct SpriteInstance {
    WorldPoint position{}; ///< Plane metres (screen pixels for Space::Screen effects).
    WorldPoint size{};     ///< Width and height, metres.
    float rotationRad = 0;
    Rgba colour{}; ///< Premultiplied linear HDR; additive light has a = 0.
    FlipbookFrame frame;
    WorldPoint anchor{.5, .5};
    const EffectDefinition* effect = nullptr; ///< For its textures; alive while the frame products are.
    int texture = -1;                         ///< Index into effect->textures, or -1: a soft dot.
    Blend blend = Blend::Premultiplied;
    ResolutionGroup group = ResolutionGroup::Sharp;
    Layer layer = Layer::Inside;
    bool screen = false;
    int order = 0;
    float bloomScale = 1;
    float importance = 1;
    std::uint64_t sortKey = 0; ///< Ties in order are drawn by birth: stable from frame to frame.
    std::shared_ptr<const BlastBoundary> boundary{};
};

/// @brief A ribbon through points, drawn as quads between them.
struct Ribbon {
#ifdef PRKOS_EFFECT_INSPECTION
    std::uint32_t serial{}; ///< Source instance, to isolate one preview without changing simulation.
#endif
    std::vector<WorldPoint> points; ///< Oldest first.
    std::vector<float> fade;        ///< 0 to 1 per point: alpha towards the old end.
    float widthM = .05f;
    float softness = 0; ///< Share of the half width its edge fades over.
    Rgba colour{};
    const EffectDefinition* effect = nullptr;
    int texture = -1;
    Blend blend = Blend::Additive;
    ResolutionGroup group = ResolutionGroup::Sharp;
    Layer layer = Layer::Inside;
    int order = 0;
};

/// @brief A soft disc of light, density or occlusion a particle puts into the plane's fields this frame.
struct FieldSplat {
    WorldPoint centre{};
    float radius = .1f;
    Rgb emission{};                           ///< Light power, as LightSource::intensity times colour.
    float density = 0;                        ///< Instant density, not kept.
    float occlusion = 0;                      ///< Coverage 0 to 1.
    const EffectDefinition* effect = nullptr; ///< With `texture`: a texture-shaped splat on the GPU.
    int texture = -1;
    FlipbookFrame frame;
    ChannelSource emissionChannel, densityChannel, occlusionChannel;
    float rotationRad = 0;
};

/// @brief Everything one frame shows. Valid until the next `beginFrame`.
struct FrameProducts {
    std::uint64_t frame = 0;
    std::vector<SpriteInstance> sprites; ///< In drawing order: layer, then order, then birth.
    std::vector<Ribbon> ribbons;
    std::vector<LightSource> sources; ///< Effect lights and the game's sources, together.
    std::vector<FieldSplat> splats;
    double simulatedSeconds = 0; ///< Logical time after this frame's steps.
    double interpolation = 0;    ///< Share of a step not yet simulated (for smooth drawing).
    PlaneRect visible, simulated;
};

#ifdef PRKOS_EFFECT_INSPECTION
/// A single emission, including requests triggered inside another emission.
struct Emission {
    Handle handle;
    std::uint64_t tick{};
    int emitter{}, priority{}, requested{}, granted{}, born{}, capacity{};
    bool mayThin{};
    std::uint64_t request{};
};
/// The owner lends this observer for beginFrame. It cannot change the pool or withhold essential births.
struct EmissionObserver {
    virtual ~EmissionObserver() = default;
    virtual int allocate(Emission& batch) = 0;
    virtual void completed(const Emission& batch) = 0;
};
#endif

/// @brief The playing effects.
class EffectSystem {
public:
    /// @param library Borrowed: must outlive the system. Its commits happen in `beginFrame`.
    EffectSystem(EffectLibrary& library, const SystemSettings& settings = {});

    /// @brief Make an instance of an effect, stopped. @return An empty handle when the id is unknown or the
    /// instance capacity is full (both counted in the telemetry).
    Handle create(std::string_view effectId, const Transform& at, std::uint32_t seed);
    void start(Handle h);
    void stop(Handle h); ///< Gently: no new emission; what lives finishes.
    void kill(Handle h); ///< At once; the medium keeps its smoke.
    void pause(Handle h);
    void resume(Handle h);
    void reset(Handle h);   ///< From its start again, same seed: replays the same.
    void release(Handle h); ///< Erase it when it ends.
    void setTransform(Handle h, const Transform& at, bool jump = false);
    void setParameter(Handle h, std::string_view name, double value);
    /// @brief The points of a beam emitter (arcs, lasers, streaks), in the instance's local frame.
    /// @param fades Per point the share of its colour and light, 0 to 1; none: all of it everywhere.
    void setPolyline(Handle h, std::string_view emitter, std::span<const WorldPoint> points,
                     std::span<const float> fades = {});

    /// @brief Whether the handle still names an instance.
    bool alive(Handle h) const;
    /// @brief Whether it has ended (or is gone).
    bool ended(Handle h) const;

    /// @brief Quality from the budget (quality.hpp). Takes effect at the next frame; keeps all state.
    void setQuality(const SimulationQuality& quality);

    /// @brief Run one frame. See the file comment for the order of work.
    const FrameProducts& beginFrame(const FrameContext& frame, const FrameInputs& inputs);

    /// @brief Forget every instance, particle, pending event and all smoke: a new level.
    void resetWorld();

#ifdef PRKOS_EFFECT_INSPECTION
    EmissionObserver* observer{};
    int updates{}; ///< Particle updates in this frame, including repeated fixed steps.
    struct Inspection {
        int particles;
        std::uint32_t serial;
        std::span<const double> parameters; ///< Valid up to the next beginFrame.
    };
    Inspection inspect(Handle handle) const {
        if (auto* in = instances.get(handle)) {
            return {in->alive, in->serial, in->parameters};
        }
        return {};
    }
#endif
    const Medium& medium() const {
        return fluid;
    }
    Medium& medium() {
        return fluid;
    }
    /// @brief What the last fixed step gave the medium, kept until the next step: the system's time at
    /// its end, the pushes of effects and the smoke particles put into it. A GPU step can repeat it.
    struct MediumStepInputs {
        double time = 0;
        std::span<const MediumPush> pushes{};
        std::span<const DensitySplat> sources{};
    };
    MediumStepInputs lastMediumStep() const {
        return {systemTime, pushes, splatsThisStep};
    }
    const SimulationTelemetry& telemetry() const {
        return stats;
    }
    /// @brief One planned birth or fired event, in order (only with `recordBirths`).
    struct Record {
        std::uint64_t step = 0;     ///< Fixed step it happened in, counted from the system's start.
        std::uint32_t instance = 0; ///< Serial of the instance (creation order).
        int emitter = -1;
        std::uint32_t ordinal = 0; ///< Birth ordinal within the emitter.
        bool kept = true;
        char what = 'b'; ///< 'b' birth, 'e' event fired, 'x' event refused by a limit.
    };
    const std::vector<Record>& records() const {
        return log;
    }

private:
    struct EmitterState {
        double carry = 0;                 ///< Fraction of a birth left from continuous emission.
        std::uint32_t births = 0;         ///< Planned births so far (ordinals).
        std::uint32_t triggers = 0;       ///< Triggers of its events so far (random stream of events).
        std::vector<double> tokens;       ///< Per event: allowance left under maxPerSecond.
        std::vector<WorldPoint> polyline; ///< Beam emitters: local points.
        std::vector<float> fades;         ///< Per point of it; or none.
    };
    struct Instance {
        std::shared_ptr<const EffectDefinition> effect;
        std::shared_ptr<const BlastBoundary> boundary;
        std::uint32_t serial = 0;
        std::uint32_t seed = 0;
        Transform transform, previousTransform;
        bool jumped = false;
        std::vector<double> parameters; ///< Current values.
        std::vector<double> targets;    ///< Values eased towards.
        std::vector<double> easeFrom, easeTime;
        enum class State { Created, Playing, Stopping, Ended } state = State::Created;
        bool paused = false;
        bool released = false;
        double time = 0; ///< Seconds played (its own clock: stops while paused).
        double stoppedAt = -1;
        std::vector<EmitterState> emitters;
        int alive = 0;    ///< Its particles.
        int pending = 0;  ///< Its delayed events.
        int children = 0; ///< Particles and effects started by its events, in all.
        int depth = 0;
        int eventsThisStep = 0;
        Handle parent;
        std::uint32_t childSerial = 0;
    };
    struct Particle {
        Handle instance;
        int emitter = 0;
        std::uint32_t ordinal = 0;
        int depth = 0;
        WorldPoint position{}, velocity{};
        double age = 0, lifetime = 1;
        /// Born in step `bornStep`, `lead` seconds before its end: the first update moves it by that much
        /// instead of a whole step, so the births of one step leave spread out rather than in a clump.
        std::uint64_t bornStep = 0;
        double lead = 0;
        double rotation = 0, spin = 0;
        double size = .1;
        double phase = 0; ///< Extra flipbook phase, frames.
        bool touching = false;
        bool stuck = false;
        int trail = -1; ///< Slot in trailPoints, or -1.
        int trailCount = 0, trailHead = 0;
    };
    struct Pending {
        double due = 0; ///< System time it fires at.
        Handle instance;
        int emitter = -1; ///< Target emitter, or -1 with `effect` set.
        std::shared_ptr<const EffectDefinition> effect;
        WorldPoint position{}, velocity{};
        int count = 0;
        int depth = 0;
    };
    struct Command {
        enum class Kind {
            Start,
            Stop,
            Kill,
            Pause,
            Resume,
            Reset,
            Release,
            Transform,
            Parameter,
            Polyline
        } kind;
        Handle handle{};
        Transform transform{};
        bool jump = false;
        std::string name{};
        double value = 0;
        std::vector<WorldPoint> points{};
        std::vector<float> fades{};
    };

    void apply(const Command& c);
    void applyReplacements(const std::vector<Replacement>& changes);
    void prepareInstance(Instance& in) const;
    void step(double dt, const FrameInputs& inputs);
    /// Births of `count` particles of an emitter. `origin`: where an event happened (world), or null for the
    /// emitter's own shape around the instance. Births are spread over the last `spreadSeconds` of the step.
    void emit(Handle h, Instance& in, int emitter, int count, const WorldPoint* origin, WorldPoint velocity,
              int depth, double spreadSeconds);
    /// The events of `sourceIndex` for `what`, under every limit. Inside the particle loop they are queued.
    void trigger(Handle h, Instance& in, int sourceIndex, Trigger what, WorldPoint at, WorldPoint velocity,
                 int depth, bool queue);
    void fire(const Pending& p);
    void startChildEffect(Instance& parent, Handle parentHandle,
                          const std::shared_ptr<const EffectDefinition>& e, WorldPoint at, int depth);
    void killInstance(Handle h, Instance& in);
    bool solid(WorldPoint p, const FrameInputs& inputs) const;
    void updateBoundary(Instance& in, const FrameInputs& inputs) const;
    WorldPoint normalAt(WorldPoint p, WorldPoint fallback, const FrameInputs& inputs) const;
    WorldPoint toWorld(const Instance& in, WorldPoint local) const;
    void removeParticle(std::size_t index);
    void finishFrame(const FrameContext& frame, const FrameInputs& inputs);
    void endIfDone(Handle h, Instance& in);

    EffectLibrary& effects;
    SystemSettings config;
    SimulationQuality quality, nextQuality;
    SlotPool<Instance> instances;
    std::vector<Particle> particles;
    std::vector<WorldPoint> trailPoints; ///< maxTrailPoints per slot.
    std::vector<double> trailTimes;      ///< System time of each trail point.
    std::vector<int> freeTrails;
    std::vector<Pending> pending;
    std::vector<Pending> spawnQueue; ///< Events of the particle loop, handled after it.
    std::vector<Command> commands;
    std::vector<MediumPush> pushes;
    std::vector<DensitySplat> splatsForNextStep, splatsThisStep;
    Medium fluid;
    FrameProducts products;
    SimulationTelemetry stats;
    std::vector<Record> log;
    double accumulator = 0;
    double systemTime = 0;
    std::uint64_t steps = 0;
    std::uint32_t serials = 0;
    PlaneRect simulatedArea;
};

/// Most points a trail keeps (the loader allows up to this many).
inline constexpr int maxTrailPoints = 64;
} // namespace prkos::aether
