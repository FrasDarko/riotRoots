/// @file
/// @brief The preview as the window runs it: which scene plays (Preview Solo or the scene itself), the
/// scenario built from the documents, the one clock and seed, the request sent to the worker each time its
/// inputs change, and the newest result turned into the picture on the screen.
/// @details One `Preview` per window, owned by the `Workbench`, shared by every workspace: switching
/// workspaces never touches it. Per frame (`update`, on the UI thread, never blocking):
///
/// 1. **Scenario.** When something that decides it changed (the mode, the base scene, a new active
///    revision of an effect, a file read, mutes, quality, seed, preview events, overrides), the effect texts
///    are collected (`EffectSources`), brought into the history by the rule of `updatePreviewEffects` (a
///    live revision while playing, a replay to the current step while paused), and a new `RunScenario` is
///    made. The worker replays only when its history key changes.
/// 2. **Clock.** `PreviewClock::advance` with the frame's time and the worker's reached step: one
///    accumulator, never far ahead of the picture. A loop wrap folds live revisions in (the pass starts
///    with the newest texts).
/// 3. **Request.** During playback use a 480 x 270 Low output. Pausing restores the chosen output
///    and profile. Submit only when inputs change, including display controls for GPU playback.
/// 4. **Result.** The viewport copies a GPU picture or uploads the bytes produced by `displayFinal`
///    or `displayChannel` when `pictureSerial` changes.
///
/// Preview Solo plays one effect alone at the origin of the base scene (`soloScene`: camera, fog,
/// obstacles and lights kept; the base scene itself untouched). Scene mode plays the base scene as it is
/// (the Scene workspace sets it from its document). Before either, the base scene plays with no instance,
/// so Aether's library and system exist from the start ("Aether connected").
///
/// **Edits while paused** (05.4 point 5). `editBaseScene` is the same scene edited (the workbench calls it
/// when the scene document's text changes). What the edit reaches (`editReach`) decides, by
/// `pausedEditAction`: a geometry edit while paused turns on Inspect Lighting by default (the kept state
/// is drawn with the edited scene's lights, optical masks and fog look: no births, no replay; collisions
/// and flow keep the history's geometry), a history edit replays, an optical edit only renders (or updates
/// an inspection that is on). Inspect Lighting needs the shown state at the clock's step; it ends when the
/// clock moves or plays, on Replay Scene, and as soon as anything else that decides the history changes
/// (seed, effects, quality, mutes, preview events, the Obstacles switch): the scenario's history key with
/// the inspected scene's history put back must stay the one the inspection began on.
///
/// @code
///   Preview preview({.callbacks = {.images = probe, .sampler = sampler, .contentRoot = root}});
///   preview.setBaseScene(neutral, "michelsonMorley/scenes/neutral.scene.json");
///   preview.solo("furnace-burst");
///   // each frame:
///   preview.update(frameSeconds, store, catalog, sources);
///   if (preview.pictureSerial() != uploaded) { texture.upload(preview.picture()...); }
///   preview.clock().seekStep(25);  preview.clock().play();
/// @endcode
#pragma once
#include "studio/clock.hpp"
#include "studio/display.hpp"
#include "studio/previewInputs.hpp"
#include "studio/previewWorker.hpp"
#include "studio/sceneEdit.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace michelsonMorley {
enum class PreviewMode {
    Empty, ///< The base scene without instances: nothing previewed yet.
    Solo,  ///< One effect alone at the origin of the base scene.
    Scene  ///< The base scene as it is.
};

/// @brief What the user looks at and which contributions are drawn (06.2): none of it changes the history.
struct PreviewView {
    prkos::aether::View channel = prkos::aether::View::Final;
    prkos::aether::FogMode fog = prkos::aether::FogMode::Transfer;
    bool rhrcOcclusion = true;
    bool sceneLights = true;
    bool effectLights = true;
    bool directParticles = true;
    bool prerendered = true; ///< Textured sprites (atlas, flipbook cells) drawn.
    std::optional<WorldPoint> probe{};
    ChannelScale scale{};
    /// With the Final channel: the linear HDR before exposure and tone mapping (`displayLinearHdr`).
    bool linearHdr = false;
    /// The picture without overlays (handles, outlines, the grid, labels): the clean view of 06.2.
    bool clean = false;
    /// Who draws the picture: the CPU reference or Aether's GPU passes (the frame says who did).
    Renderer renderer = Renderer::Gpu;
    prkos::aether::GridSize playbackLightLimit{128, 84};
    bool playbackLocalLights = true;
    bool operator==(const PreviewView&) const = default;
};

/// @brief What a paused edit of the scene's geometry does (05.4 point 5).
enum class PausedEdits {
    InspectLighting, ///< The new optical result over the kept state (no births, no replay): the default.
    ReplayScene      ///< The history is recomputed with the new geometry at once.
};

struct PreviewSetup {
    RunCallbacks callbacks{};
    bool gpuDisplay = false;
    prkos::aether::GridSize pausedOutput{640, 360};
    prkos::aether::GridSize playingOutput{480, 270};
    /// The picture's quality while playing (the simulation keeps the chosen one).
    QualityChoice playingPicture{.profile = prkos::aether::Profile::Low};
};

class Preview {
public:
    explicit Preview(PreviewSetup setup);

    // ---- What plays -------------------------------------------------------------------------------------
    /// @brief The scene Solo builds on and Scene mode plays (a copy is kept).
    void setBaseScene(PreviewScene scene, std::string source);
    const PreviewScene& baseScene() const {
        return base;
    }
    /// @return Where the base scene came from ("michelsonMorley/scenes/neutral.scene.json", "built-in").
    const std::string& baseSource() const {
        return baseFrom;
    }
    /// @brief The same scene edited (see the file comment): Inspect Lighting, a replay or a render.
    void editBaseScene(PreviewScene scene, std::string source);
    /// @return What the last `editBaseScene` reached.
    EditReach lastEditReach() const {
        return lastReach;
    }
    /// @brief Switch the preview's clock and temporary edits with its owning document.
    void useDocument(DocumentId id, double initialSeconds = 0);
    void forgetDocument(DocumentId id);
    void clearPlayback();
    /// @brief Preview Solo of an effect.
    void solo(std::string effectId);
    /// @brief Play the base scene as it is.
    void playScene();
    PreviewMode mode() const {
        return playing;
    }
    const std::string& soloEffect() const {
        return soloId;
    }
    /// @return The scene the run plays now (the solo scene in Solo mode).
    const PreviewScene& scene() const {
        return played;
    }
    /// @return The instance an Artist edit in Solo mode tunes ("solo"), or empty.
    std::string soloInstance() const {
        return playing == PreviewMode::Solo ? "solo" : "";
    }

    // ---- Clock, seed, quality -------------------------------------------------------------------------
    PreviewClock& clock() {
        return time;
    }
    const PreviewClock& clock() const {
        return time;
    }
    SeedControl& seed() {
        return seedControl;
    }
    const SeedControl& seed() const {
        return seedControl;
    }
    /// @brief A new seed (Randomize, or typed): the history replays with it.
    void setSeed(std::uint32_t seed);
    /// @brief The chosen quality (simulation and the paused picture).
    void setQuality(QualityChoice quality);
    const QualityChoice& quality() const {
        return chosen;
    }
    void setPausedOutput(prkos::aether::GridSize output);
    /// Return to CPU display conversion if the compositor cannot accept the GPU image.
    void disableGpuDisplay() {
        config.gpuDisplay = false;
    }
    prkos::aether::GridSize pausedOutput() const {
        return config.pausedOutput;
    }
    const PreviewSetup& setup() const {
        return config;
    }

    // ---- Preview-only controls (never in a document) -----------------------------------------------------
    PreviewView view{};
    DisplaySettings display{};
    /// @brief Mute or unmute an emitter of an effect in the preview.
    void setMuted(const std::string& effect, const std::string& emitter, bool muted);
    /// @brief Solo emitters of an effect: every other emitter (but those they spawn into) is muted.
    void setSoloEmitters(const std::string& effect, std::set<std::string> emitters);
    const std::set<std::string>& muted(const std::string& effect) const;
    const std::set<std::string>& soloEmitters(const std::string& effect) const;
    /// @brief A temporary preview value of a parameter on an instance (top of the value chain).
    void setOverride(const std::string& instance, const std::string& parameter, std::optional<double> value);
    std::optional<double> overrideOf(const std::string& instance, const std::string& parameter) const;
    /// @brief Stop Emission / Remove Instance at the current step (they belong to the history).
    void addEvent(PreviewAction action, const std::string& instance);
    const std::vector<PreviewEvent>& events() const {
        return previewEvents;
    }
    /// @brief Clear temporary events and overrides, fold live revisions and rewind.
    void resetScene();
    /// @brief Replay to Current Time: live revisions folded into the history.
    void replayToCurrentTime();
    /// @return Whether edits made while playing are waiting as live revisions.
    bool hasLiveRevisions() const {
        return !effects.live.empty();
    }
    /// @brief Inspect Lighting: render the kept state with the optical inputs of `edited` (null: off).
    /// `edited` is a scene as played (in Solo mode the solo scene). Usually `editBaseScene` decides.
    void inspect(std::shared_ptr<const PreviewScene> edited);
    const std::shared_ptr<const PreviewScene>& inspected() const {
        return inspectScene;
    }
    bool inspecting() const {
        return inspectScene != nullptr;
    }
    /// @return The step Inspect Lighting shows (meaningful while `inspecting()`).
    std::int64_t inspectedStep() const {
        return inspectStep;
    }
    /// @brief Replay Scene: end Inspect Lighting, so the history is recomputed with the scene as it is.
    void replayScene() {
        inspect(nullptr);
    }
    /// @brief What a paused geometry edit does from now on (a preview control, never saved).
    void setPausedEdits(PausedEdits choice);
    PausedEdits pausedEdits() const {
        return pausedChoice;
    }
    /// @brief The Obstacles master switch (05.1 point 6; a preview control, never saved): off, no obstacle
    /// enters any mask (light, collision, front), whatever its own roles say. It changes the history.
    void setObstacles(bool on);
    bool obstacles() const {
        return obstaclesOn;
    }

    // ---- Comparison runs (11.2) --------------------------------------------------------------------------
    /// @brief Run a request of the comparison (a preset's variant, A again) on the preview's worker. While
    /// it is out the preview submits none of its own, keeps showing its last picture and never takes a
    /// comparison result for its own; Inspect Lighting ends (the run replaces the kept state). One at a
    /// time: a new one replaces the one out. @return Its generation.
    std::uint64_t runAside(PreviewRequest request);
    /// @return The published result of the comparison's request, or null while it runs.
    const std::shared_ptr<const PreviewResult>& asideResult() const {
        return asideDone;
    }
    /// @brief Back to the preview's own requests: the next update submits the current one again.
    void endAside();
    bool runningAside() const {
        return asideOut != 0;
    }
    /// @return The request the shown result answers while `current()` (Pin A, B = current).
    const PreviewRequest& submittedRequest() const {
        return lastRequest;
    }

    // ---- Each frame -------------------------------------------------------------------------------------
    /// @brief Steps 1 to 4 of the file comment. Never blocks.
    void update(double frameSeconds, const DocumentStore& store, const Catalog& catalog,
                EffectSources& sources);
    /// @brief The pictures changed on disk: draw again (the history stays).
    void picturesChanged() {
        ++pictureStamp;
    }

    // ---- What is shown ----------------------------------------------------------------------------------
    /// @return Whether Aether's library and system exist (the worker's), for "Aether connected".
    bool connected() const {
        return worker.aetherReady();
    }
    const std::shared_ptr<const PreviewResult>& result() const {
        return shown;
    }
    /// @return Whether the shown result answers the newest request (else the picture is being updated).
    bool current() const;
    /// @return Size and mapping. During GPU playback the pixels live in the result's gpuPicture.
    const DisplayImage& picture() const {
        return image;
    }
    /// @return Grows whenever `picture()` changes.
    std::uint64_t pictureSerial() const {
        return imageSerial;
    }
    WorkerProgress progress() const {
        return worker.progress();
    }
    /// @return The step the newest result reached.
    std::int64_t reachedStep() const {
        return worker.reachedStep();
    }
    const CollectedEffects& collected() const {
        return found;
    }
    const std::shared_ptr<const RunScenario>& scenario() const {
        return made;
    }
    /// @return Time the clock dropped in all because the preview could not keep up, seconds.
    double droppedSeconds() const {
        return time.droppedSeconds();
    }
    /// @return Whether a result for the newest request has been shown (captures wait for it).
    bool settled() const;
    /// @return The last tick of the clock.
    const ClockTick& lastTick() const {
        return tick;
    }

private:
    void rebuildScenario(const DocumentStore& store, const Catalog& catalog, EffectSources& sources);
    /// @return The scene a base scene is played as in the current mode (Solo, Scene, Empty).
    PreviewScene playedFrom(const PreviewScene& scene) const;
    std::uint64_t scenarioInputs(const DocumentStore& store, const Catalog& catalog,
                                 const EffectSources& sources) const;
    void makePicture();
    void changed() {
        ++serial;
    }

    PreviewSetup config;
    PreviewWorker worker;
    PreviewClock time{};
    struct Playback {
        PreviewClock clock{};
        std::vector<PreviewOverride> values;
        std::vector<PreviewEvent> events;
        std::map<std::string, std::set<std::string>> muted, soloed;
    };
    DocumentId owner = 0;
    std::map<DocumentId, Playback> parked;
    SeedControl seedControl{};
    QualityChoice chosen{};
    PreviewScene base{};
    std::string baseFrom = "built-in";
    PreviewScene played{};
    PreviewMode playing = PreviewMode::Empty;
    std::string soloId{};
    std::map<std::string, std::set<std::string>> mutes{}, solos{};
    std::vector<PreviewOverride> overrides{};
    std::vector<PreviewEvent> previewEvents{};
    std::shared_ptr<const PreviewScene> inspectScene{};
    std::uint64_t inspectSerial = 0;
    std::shared_ptr<const PreviewScene> inspectFrom{}; ///< The played scene whose history it keeps.
    std::uint64_t inspectKey = 0; ///< The scenario's history key when the inspection began.
    std::int64_t inspectStep = 0; ///< The step it began at.
    PausedEdits pausedChoice = PausedEdits::InspectLighting;
    EditReach lastReach = EditReach::None;
    bool obstaclesOn = true;

    std::uint64_t serial = 1;       ///< Grows with every change of the inputs owned here.
    std::uint64_t builtFrom = 0;    ///< scenarioInputs() of the scenario made last.
    std::uint64_t pictureStamp = 0; ///< Grows when pictures changed on disk.
    PreviewEffects effects{};
    CollectedEffects found{};
    std::shared_ptr<const RunScenario> made{};
    std::uint64_t scenarioSerial = 0; ///< Grows with each scenario made.
    std::uint64_t submittedKey = 0;
    std::uint64_t submittedGeneration = 0;
    ClockTick tick{};

    std::shared_ptr<const PreviewResult> shown{};
    PreviewRequest lastRequest{};
    std::uint64_t asideOut = 0;                 ///< The comparison's request out, or 0.
    std::set<std::uint64_t> asideGenerations{}; ///< The comparison's requests: never the shown result.
    std::shared_ptr<const PreviewResult> asideDone{};
    std::uint64_t pictureKey = 0;
    DisplayImage image{};
    std::uint64_t imageSerial = 0;
};
} // namespace michelsonMorley
