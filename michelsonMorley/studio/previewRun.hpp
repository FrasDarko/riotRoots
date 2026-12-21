/// @file
/// @brief The deterministic preview run on Aether: a scenario played step by step, sought, replayed and drawn
/// by the CPU reference.
/// @details A `RunScenario` is everything that decides the history of a run: the effect texts (active valid
/// revisions) and any revision applied live at a step, the scene, the fixed step, the simulation part of the
/// quality, the mask cell, the obstacles switch, and preview events such as Stop Emission or Remove Instance
/// at a step. `historyKey()` hashes exactly the parts that change what Aether simulates; the parts that only
/// change the picture (light sources, optical roles, the fog's look, background) are left out, so changing
/// them never replays anything.
///
/// `PreviewRun` owns its `EffectLibrary` and `EffectSystem` (`recordBirths`, `restartChangedLayouts`, one
/// step per `beginFrame` with `elapsedSeconds = dt`, `maxSteps = 1`). Step k -> k + 1:
///
/// 1. live revisions due at k are staged (the library commits them at this frame boundary);
/// 2. scene actions due at k (`sceneSchedule`: starts of activations, stops, kills, camera cuts) and preview
///    events at k are given to Aether, in their stable order;
/// 3. transforms, parameters, scene lights, the fog's medium settings and the camera are sampled at the
///    step's end, `(k + 1) dt`, as a game moves its objects and then runs the frame's step: every displayed
///    state k has all its inputs from the one moment `k dt`;
/// 4. the collision mask is made from the obstacles at that moment (only it acts on the simulation);
/// 5. one `beginFrame{frame, elapsed = dt, previous and current view, cameraCut, marginM}`.
///
/// The simulation view is the scene camera at its reference viewport (1920 x 1080), never the preview's
/// output size; the simulation quality comes from `planTargets` at that viewport. So the preview's
/// resolution, profile of the picture and channel never change the history.
///
/// Seeking forward steps on from the current state. Seeking back, or any change of the history key, starts
/// a new world and replays from step 0 in the same order. A new `EffectSystem` is built for that rather than
/// `resetWorld()`, because `resetWorld` keeps Aether's system time (the medium's swirl is a function of it),
/// its step counter (the records' steps) and its instance serials. There is no state cache: Aether exposes no
/// snapshot (a possible later optimisation, see `unavailableFeatures`). Long replays report progress and stop
/// when the callback says so.
///
/// Rendering never moves the history: a render at state k runs one paused `beginFrame` (no births, no
/// medium step, no impulse) with the optical inputs at `k dt`, then `planTargets` for the request's output,
/// `renderReference` and `viewImage`. With `optical` given (Inspect Lighting) the lights, optical masks and
/// fog look come from that newer scene over the kept state; collisions and flow keep the history's
/// geometry until the scenario is replayed. Every new world starts with one paused frame at step 0, so a
/// render at step 0 changes nothing either.
///
/// Times are measured with `steady_clock`: what the CPU simulation and the CPU reference renderer cost on
/// this machine. A request for the GPU (`RenderRequest::renderer`) is drawn by the run's `GpuRenderer`
/// (the app uses `prkos::render::AetherGpu`) from the same inputs. Its times
/// are fence times, from a submission until its fence signalled (SDL GPU has no timer queries), an upper
/// bound of the GPU's work, and they are labelled so. Without a GPU renderer, or when it fails, the CPU
/// reference draws the frame and the notes say why; `PreviewFrame::renderer` is always who drew it.
///
/// Not thread-safe: one owner (the preview worker's thread). The callbacks run on that thread.
///
/// @code
///   using namespace michelsonMorley;
///   auto scenario = std::make_shared<RunScenario>(makeScenario(scene, effectTexts, {.profile =
///   Profile::Low})); PreviewRun run({.images = probe, .sampler = sampler}); run.setScenario(scenario);
///   run.seek(25);                                                   // the flash at 25/60 s
///   std::shared_ptr<const PreviewFrame> frame = run.render({.output = {480, 270}, .channel = View::Light});
///   // frame->reference.output: HDR premultiplied; frame->channel: the raw transfer light
///   run.seek(10);                                                   // back: a replay from step 0
/// @endcode
#pragma once
#include "studio/hashing.hpp"
#include "studio/masks.hpp"
#include "studio/previewScene.hpp"

#include "prkos/aether/library.hpp"
#include "prkos/aether/quality.hpp"
#include "prkos/aether/reference.hpp"
#include "prkos/aether/system.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
struct DisplaySettings;
struct Silhouette;
namespace view {
struct GpuPicture;
}

/// @brief One effect's active valid revision, as text.
struct EffectText {
    std::string id{};         ///< The effect's id.
    std::string text{};       ///< Its JSON (prkos.aether.effect/1).
    ContentHash revision = 0; ///< contentHash(text); 0: worked out by makeScenario.
    std::string source{};     ///< Content-relative path, for reports.
};
/// @brief A revision applied while the run plays, at a frame boundary before `step` (as the game would
/// after a hot reload): same layout, instances carry on with the new numbers; another layout restarts them.
struct LiveRevision {
    std::int64_t step = 0;
    EffectText effect{};
};
/// @brief A preview command at a step: they belong to the history like scene events.
enum class PreviewAction {
    StopEmission,  ///< Aether's stop: no new births; what lives finishes.
    RemoveInstance ///< Aether's kill, and none of its later starts happen; smoke it made stays.
};
struct PreviewEvent {
    std::int64_t step = 0;
    PreviewAction action = PreviewAction::StopEmission;
    std::string instance{}; ///< Scene instance id.
};
/// @brief A temporary preview value of an instance's parameter (after the scene's own override).
struct PreviewOverride {
    std::string instance{}, parameter{};
    double value = 0;
};

/// @brief What the scenario asks of quality. Its simulation part decides history.
struct QualityChoice {
    prkos::aether::Profile profile = prkos::aether::Profile::Medium;
    int step = 0;                               ///< Quality steps below the profile.
    bool transfer = true;                       ///< May the light transfer run at all.
    std::optional<std::uint64_t> memoryBytes{}; ///< Budget for Aether's images; empty: no limit.
    prkos::aether::Budget budget() const {
        return {.profile = profile, .transfer = transfer, .memoryBytes = memoryBytes};
    }
};

/// @brief Everything that decides a run's history (see the file comment).
struct RunScenario {
    std::vector<EffectText> effects{};
    std::vector<LiveRevision> liveRevisions{};
    PreviewScene scene;
    QualityChoice quality{};
    prkos::aether::SimulationQuality simulation{}; ///< From planTargets at the reference viewport.
    double maskCellM = .05;                        ///< Cell of the obstacle masks (half the transfer's cell).
    bool obstacles = true;                         ///< Master switch: off, no obstacle enters any mask.
    std::vector<PreviewEvent> previewEvents{};
    std::vector<PreviewOverride> overrides{};

    /// @return The hash of what decides the history (not the optical parts).
    std::uint64_t historyKey() const;
};
/// @brief A scenario with its simulation quality and mask cell planned from the scene's camera.
RunScenario makeScenario(PreviewScene scene, std::vector<EffectText> effects, QualityChoice quality = {});
/// @return The scene's history part as JSON: what `historyKey` hashes (for diagnostics and tests).
nlohmann::ordered_json historyJson(const PreviewScene& scene, bool obstaclesOn);
/// @return The Aether view of a scene camera at its reference viewport.
prkos::aether::ViewState sceneView(const SceneCamera& camera);
/// @return Aether's id for a scene light: stable, top bit clear (effect lights have it set).
std::uint64_t sceneLightId(std::string_view lightId);

/// @brief Who draws a frame.
enum class Renderer {
    Cpu, ///< `prkos::aether::renderReference`.
    Gpu  ///< The run's `GpuRenderer`: Aether's GPU passes.
};
/// @return "CPU reference" or "GPU".
const char* rendererName(Renderer renderer);

/// @brief What the run draws, and the contribution switches of 06.2 (they change what is rendered; the
/// channel only changes what is looked at).
struct RenderRequest {
    prkos::aether::GridSize output{480, 270};
    prkos::aether::FogMode fog = prkos::aether::FogMode::Transfer; ///< None also when the scene hides fog.
    float thinKeep = .5f;
    prkos::aether::View channel = prkos::aether::View::Final;
    std::optional<WorldPoint> probe{}; ///< A plane point to read every grid at.
    bool keepViews = false;            ///< Keep the diagnostic images even for Final without a probe.
    bool rhrcOcclusion = true;         ///< Obstacles block light (off: their light mask is left out).
    bool sceneLights = true;
    bool effectLights = true;    ///< Lights of effects and the light particles put into the plane.
    bool directParticles = true; ///< Sprites, trails and beams drawn.
    /// Textured sprites (atlas and flipbook cells) drawn; off leaves only them out (soft dots stay), so
    /// hiding a flame's texture is not switching off its emission (06.2).
    bool prerendered = true;
    /// The picture's own quality: the output and transfer images are planned with it instead of the
    /// scenario's (a cheaper picture while playing). The simulation keeps the scenario's quality, so this
    /// never changes the history; the frame's notes say so. Empty: the scenario's quality.
    std::optional<QualityChoice> picture{};
    prkos::aether::GridSize transferLimit{}; ///< Optical only, after margin. Zero uses the profile.
    Renderer renderer = Renderer::Cpu;
    bool timePasses = false;    ///< GPU: also submit and time every pass on its own (slower).
    bool timeMedium = false;    ///< GPU: also time the medium's step from the last step's inputs.
    bool reuseLighting = false; ///< Allow identical lighting to survive from the previous frame.
    bool localLights = false;   ///< Direct shadows for small sets of disc sources.
    /// Final playback only. Permit a resident display picture in place of the CPU HDR grid.
    std::shared_ptr<const DisplaySettings> gpuDisplay{};
};

/// @brief One fence-timed submission of the GPU path: a pass, or the medium's step.
struct GpuPassTime {
    std::string name{};
    double ms = 0;
    int dispatches = 0;
};
/// @brief Fence times of one GPU frame, milliseconds: from a submission until its fence signalled.
struct GpuTimes {
    std::string device{};              ///< Driver, adapter and driver version.
    double frameMs = 0;                ///< The frame as one submission.
    double uploadMs = 0;               ///< CPU time to prepare and record the uploads.
    double readBackMs = 0;             ///< Copying the picture back.
    std::vector<GpuPassTime> passes{}; ///< With `timePasses`: each pass on its own.
    std::optional<double> mediumMs{};  ///< With `timeMedium`: the medium's step (velocity and density).
    std::vector<GpuPassTime> mediumPasses{};
    prkos::aether::GridSize mediumDensity{}; ///< The grid that step ran on.
    std::uint64_t residentBytes = 0;         ///< What the GPU path holds for this plan.
    bool lightingReused = false;
    bool localLights = false;
    bool pixelShadows = false;
    static constexpr const char* method =
        "fence time: submission until the fence signalled, steady_clock; an upper bound of the GPU's work "
        "(SDL GPU has no timer queries)";
};
/// @brief What a GPU renderer is given: what `renderReference` takes, and the system for the medium.
struct GpuFrameJob {
    const prkos::aether::TargetPlan& plan;
    const prkos::aether::FrameProducts& products;
    const prkos::aether::Obstacles& obstacles;
    const prkos::aether::EffectSystem& system;
    const prkos::aether::ReferenceSettings& settings;
    double stepSeconds = 1. / 60;
    bool timePasses = false;
    bool timeMedium = false;
    bool reuseLighting = false;
    bool localLights = false;
    const DisplaySettings* display = nullptr;
    std::span<const Silhouette> silhouettes{};
    prkos::aether::Rgb background{};
    std::span<const MaskSource> maskSources{}; ///< Optical geometry, including invisible blockers.
};
/// @brief A GPU renderer's answer: the picture as `renderReference` gives it and the fence times.
struct GpuFrameResult {
    bool ok = false;
    std::string error{};
    prkos::aether::ReferenceFrame reference{};
    GpuTimes times{};
    std::vector<std::string> notes{}; ///< What the GPU path left out.
    std::shared_ptr<const view::GpuPicture> gpuPicture{};
};
/// @brief Draws a frame on the GPU; called on the run's thread (the preview worker or the lab's).
using GpuRenderer = std::function<GpuFrameResult(const GpuFrameJob&)>;
/// @return Whether the GPU path makes this channel (else the CPU reference draws the frame).
bool gpuShowsChannel(prkos::aether::View channel);

/// @brief One grid's cell under a plane point.
struct ProbeCell {
    prkos::aether::GridMap map{};
    int i = -1, j = -1;
    bool inside = false;
};
/// @brief Raw values under a plane point, from the kept views of one frame. Missing: not available.
struct ProbeReading {
    WorldPoint world{};
    std::int64_t step = 0;
    std::uint64_t frame = 0;
    ProbeCell output{}, transfer{}, density{}, mask{};
    std::optional<prkos::aether::Paint> outputValue{};     ///< HDR premultiplied, with the bloom share.
    std::optional<prkos::aether::Rgb> emission{}, light{}; ///< Transfer cell: S, and the raw received light.
    std::optional<float> coverage{}, transmittance{}, transferDensity{}, instantDensity{};
    std::optional<float> mediumDensity{};
    std::optional<WorldPoint> velocity{};
    std::optional<float> lightMask{}, collisionMask{}, frontMask{};
};

/// @brief An obstacle's flat silhouette for the stand-in scene (display.hpp).
struct Silhouette {
    std::vector<SolidPart> parts{};
    prkos::aether::Rgb colour{};
};

/// @brief CPU reference times, milliseconds (steady_clock on this machine; not GPU times).
struct CpuReferenceTimes {
    double stepsMs = 0; ///< Simulation steps run for this result (with their collision masks).
    int steps = 0;
    double masksMs = 0;  ///< Optical masks of the render.
    double frameMs = 0;  ///< The paused beginFrame that lists what is drawn.
    double renderMs = 0; ///< renderReference.
    double viewMs = 0;   ///< viewImage of the channel.
};

/// @brief Births and events of the run so far (records of Aether).
struct RecordsSummary {
    std::size_t births = 0, kept = 0, eventsFired = 0, eventsRefused = 0;
    std::vector<prkos::aether::EffectSystem::Record> lastStep{}; ///< Records of the last step.
};

/// @brief A drawn state: immutable once made, shared with the UI.
struct PreviewFrame {
    std::int64_t step = 0;
    double seconds = 0;
    std::uint64_t historyKey = 0;
    bool inspected = false; ///< Optical inputs from a newer scene over a kept history (Inspect Lighting).
    prkos::aether::TargetPlan plan{};
    prkos::aether::ReferenceFrame reference{}; ///< output: Grid<Paint>; the views when kept.
    prkos::aether::View channelView = prkos::aether::View::Final;
    prkos::aether::ViewImage channel{};
    std::vector<Silhouette> silhouettes{};
    prkos::aether::Rgb background{};
    prkos::aether::GridMap maskMap{};
    prkos::aether::PlaneRect maskDirty{};
    prkos::aether::Telemetry telemetry{};             ///< Plan report, simulation of the last step.
    prkos::aether::SimulationTelemetry renderFrame{}; ///< Of the paused frame: always 0 steps, 0 births.
    RecordsSummary records{};
    std::optional<ProbeReading> probe{};
    CpuReferenceTimes cpu{};           ///< `renderMs` is 0 when the GPU drew the frame.
    Renderer renderer = Renderer::Cpu; ///< Who drew it (a GPU request may fall back: see the notes).
    std::optional<GpuTimes> gpu{};     ///< When the GPU drew it.
    std::shared_ptr<const view::GpuPicture> gpuPicture{}; ///< Replaces reference.output during playback.
    std::vector<std::string> notes{};                     ///< What this frame could not show, and why.
};

/// @brief Calls into the app (the SDL side), made on the run's thread; both may be empty.
struct RunCallbacks {
    prkos::aether::ImageProbe images{};      ///< Pixel sizes for validation (thread-safe).
    prkos::aether::TextureSampler sampler{}; ///< Texels for the CPU reference (thread-safe).
    std::filesystem::path contentRoot{};     ///< The content folder (assets/), for the library.
    GpuRenderer gpu{};                       ///< Draws `Renderer::Gpu` requests; empty: none.
};

/// @return Whether to go on: (steps done, steps in all).
using SeekProgress = std::function<bool(std::int64_t, std::int64_t)>;
struct SeekOutcome {
    std::int64_t reached = 0;
    bool replayed = false; ///< A new world was started at step 0.
    bool aborted = false;  ///< The callback stopped it; `reached` is a valid state short of the target.
    int steps = 0;
    double cpuMs = 0;
};

/// @brief One action as the run applied it (for the timeline and the tests).
struct AppliedAction {
    std::int64_t step = 0;
    ScheduledAction::Kind kind = ScheduledAction::Kind::Start;
    std::string instance{};
    int activation = -1;
    std::string source{};
    bool done = true; ///< False when Aether refused it (unknown effect, full capacity) or it was removed.
};

class PreviewRun {
public:
    explicit PreviewRun(RunCallbacks callbacks = {});
    ~PreviewRun();
    PreviewRun(const PreviewRun&) = delete;
    PreviewRun& operator=(const PreviewRun&) = delete;

    /// @brief Make `scenario` the run's. @return True when the history changed (back to step 0); false when
    /// only optical parts changed (the state is kept and the next render uses the new scene).
    bool setScenario(std::shared_ptr<const RunScenario> scenario);
    const std::shared_ptr<const RunScenario>& scenario() const {
        return active;
    }
    /// @return The history key of the scenario the state belongs to.
    std::uint64_t historyKey() const {
        return activeKey;
    }
    /// @brief Bring the state to `target` (see the file comment).
    SeekOutcome seek(std::int64_t target, const SeekProgress& progress = {});
    /// @brief Start the scenario's world again at step 0 (Reset Scene / Restart).
    void restart();

    std::int64_t step() const {
        return k;
    }
    double seconds() const;

    /// @brief Draw the current state. @param optical A newer scene for Inspect Lighting, or null.
    std::shared_ptr<const PreviewFrame> render(const RenderRequest& request,
                                               const PreviewScene* optical = nullptr);

    /// @return The simulation (tests and diagnostics); null before a scenario.
    const prkos::aether::EffectSystem* system() const {
        return effects.get();
    }
    const std::vector<prkos::aether::StageReport>& stageReports() const {
        return reports;
    }
    /// @return Local problems of the run ("instance boom: effect furnace-burst is not loaded").
    const std::vector<std::string>& notes() const {
        return runNotes;
    }
    const std::vector<AppliedAction>& applied() const {
        return appliedLog;
    }
    const prkos::aether::SimulationTelemetry& lastStepTelemetry() const {
        return stepStats;
    }

private:
    struct Activation {
        prkos::aether::Handle handle{};
        int ordinal = 0;
        prkos::aether::Transform sent{};
    };
    struct InstanceState {
        std::vector<Activation> activations{};
        bool removed = false;
        bool parentHandled = false;
        std::optional<ScenePose> frozen{};
        std::vector<std::pair<std::string, double>> sentParameters{};
    };

    void newWorld();
    void runStep();
    void startActivation(int instance, int activation, const SceneState& state);
    prkos::aether::Transform transformOf(int instance, int activation, const SceneState& state) const;
    std::vector<prkos::aether::LightSource> sceneSources(const PreviewScene& scene,
                                                         const SceneState& state) const;
    std::vector<MaskSource> maskSources(const PreviewScene& scene, const SceneState& state, bool light) const;
    prkos::aether::GridMap maskMapFor(const prkos::aether::ViewState& view) const;

    RunCallbacks calls{};
    std::shared_ptr<const RunScenario> active{};
    std::uint64_t activeKey = 0;
    std::unique_ptr<prkos::aether::EffectLibrary> library{};
    std::unique_ptr<prkos::aether::EffectSystem> effects{};
    std::vector<prkos::aether::StageReport> reports{};
    std::vector<std::string> runNotes{};
    std::vector<ScheduledAction> schedule{};
    std::size_t nextAction = 0;
    std::vector<InstanceState> instances{};
    std::vector<AppliedAction> appliedLog{};
    prkos::aether::SimulationTelemetry stepStats{};
    prkos::aether::ViewState lastView{};
    prkos::aether::MediumSettings configured{};
    MaskCache stepMasks{}, renderMasks{};
    std::int64_t k = 0;
    std::uint64_t frames = 0;
    double pendingStepsMs = 0;
    int pendingSteps = 0;
};

/// @brief Something the preview cannot do for want of an outside capability, with what it would need.
struct UnavailableFeature {
    std::string feature{}; ///< As the UI names it.
    std::string reason{};  ///< Shown beside the disabled control.
    std::string needs{};   ///< The exact symbol or input that would make it possible.
};
/// @return Every feature of the work order the preview shows as unavailable.
const std::vector<UnavailableFeature>& unavailableFeatures();
} // namespace michelsonMorley
