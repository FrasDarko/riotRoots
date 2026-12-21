/// @file
/// @brief The Lighting workspace's rules (work order 06): the channels and what each shows on which grid
/// with which display scale, the contribution switches with their scope and owner, the picture before the
/// screen conversion, the pixel probe over a kept frame, the full-wall occlusion check and the first
/// repeatable experiment (06.3) as scene commands.
/// @details **Channels and switches are kept apart** (06.2). A channel only chooses what is looked at: the
/// run keeps the diagnostic images it needs and nothing simulated or drawn changes. A contribution switch
/// changes what is drawn (`RenderRequest`, `DisplaySettings`) or, for the Obstacles master switch, what
/// is simulated (a replay). Every switch names its scope and its owner: the preview owns its switches and
/// the screen conversion (no game renderer is connected: "Aether only"), a scene document owns its own
/// settings (a light's `enabled`, the fog's `visible`, the look's bloom share).
///
/// **The probe** reads a frame the worker drew and kept (`probeFrame`, for hovering: no new render) or
/// the reading the run made with `RenderRequest::probe` (a click: the medium's density and velocity and
/// the obstacle masks too, which only the run holds). Readings belong to one paused frame: while the clock
/// plays, or when the shown picture is of another step, the probe is unavailable with that reason.
///
/// **The full-wall check** (06.3, completion): with one isolated source left of an opaque wall that spans
/// the whole extended area across, the raw R-HRC field behind the wall must stay within the format's
/// tolerance of nothing: the largest raw value behind it at most `front * tolerance`, where `front` is the
/// mean raw value between the source and the wall. The tolerance is one step of the light image's format
/// on the GPU path (RGBA16F: 2^-10 of the value). Ambient light is not part of the raw field (Aether adds
/// it in the film), bloom is the screen's; other sources and effects make the check not isolated, and
/// missing data make it unmeasured: neither is ever reported as passed.
///
/// **The first experiment** (06.3) builds its own scene document (`first-experiment`), step by step with
/// the scene commands of studio/sceneEdit.hpp: a uniform still medium and a small finite source on the
/// left; a full opaque wall across the extended area; the matching slit wall with three resolvable
/// openings; furnace-burst at the source's place, looked at at its flash; A/B of ambient fog and the
/// transfer (and no medium); the order of the diagnostic channels. Camera, exposure, time (one step for
/// the whole experiment) and seed are locked by it (`ExperimentLocks`).
///
/// @code
///   using namespace michelsonMorley;
///   for (const ChannelInfo& c : lightingChannels()) { offer(c.title, c.scale); }
///   ProbeReading hover = probeFrame(*result->frame, pointer);          // no render
///   for (const ProbeLine& l : probeLines(hover, false)) { row(l.name, l.value, l.where); }
///   PreviewScene step2 = experimentScene(2);                             // source, medium, full wall
///   OcclusionCheck c = checkFullWall(*result->frame, step2, experimentLight, experimentWall);
///   if (c.measured && c.isolated) { show(c.behind, c.front, c.tolerance, c.passed); }
/// @endcode
#pragma once
#include "studio/display.hpp"
#include "studio/previewRun.hpp"
#include "studio/previewScene.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
// ---- Channels (06.2)
// ---------------------------------------------------------------------------------------

/// @brief What the viewport can show: the finished picture, the picture before the screen conversion,
/// the clean picture (no overlays), and Aether's diagnostic views.
enum class LightingChannel {
    Final,
    LinearHdr, ///< Aether over the stand-in scene (bloom included when on) before exposure and tone mapping.
    Clean,     ///< The final picture without handles, outlines, the grid or labels.
    Emission,
    Coverage,
    Density,
    Velocity,
    Transmittance,
    Light, ///< The raw R-HRC field.
    Film,  ///< The lit fog alone.
    Sharp,
    Soft,
    Bloom
};
struct ChannelInfo {
    LightingChannel channel = LightingChannel::Final;
    prkos::aether::View view = prkos::aether::View::Final; ///< The Aether view the run is asked for.
    const char* name = "";  ///< Short, for --channel and the session ("final", "hdr", "light", ...).
    const char* title = ""; ///< "Light (raw R-HRC)".
    const char* group = ""; ///< The row of 06.2's table it belongs to ("Output", "Lighting", ...).
    const char* shows = ""; ///< What it shows and what it helps to find.
    const char* scale = ""; ///< How it is brought to the screen (a display scale, never a measurement).
    const char* grid = "";  ///< The grid it lies on.
};
/// @return The thirteen channels in the selector's order.
std::span<const ChannelInfo> lightingChannels();
const ChannelInfo& channelInfo(LightingChannel channel);
/// @return The channel the preview shows for its view settings.
LightingChannel shownChannel(prkos::aether::View view, bool linearHdr, bool clean);
/// @return The channel of a name (`ChannelInfo::name` or Aether's view name, any case), or nothing.
std::optional<LightingChannel> channelNamed(std::string_view name);

/// @return The composed linear HDR before exposure and tone mapping, for the screen: multiplied by a
/// display scale (automatic: the brightest value to white), clipped and sRGB-encoded; labelled so.
DisplayImage displayLinearHdr(const PreviewFrame& frame, const DisplaySettings& settings, ChannelScale scale);

// ---- Contribution switches (06.2)
// --------------------------------------------------------------------------

/// @brief The fog mode of the two switches "Fog" and "R-HRC": no fog, ambient fog, or the transfer.
prkos::aether::FogMode fogModeFor(bool fogShown, bool transfer);
inline bool fogShown(prkos::aether::FogMode mode) {
    return mode != prkos::aether::FogMode::None;
}
inline bool transferShown(prkos::aether::FogMode mode) {
    return mode == prkos::aether::FogMode::Transfer;
}

/// @brief One switch of the contributions, with its scope and owner (or why it is unavailable).
struct ContributionSwitch {
    const char* id = "";    ///< "rhrc", "fog", "emission", "sceneLights", "bloom", "particles", ...
    const char* title = ""; ///< As the UI names it.
    const char* scope = ""; ///< What it changes: the picture, the screen conversion, the history.
    const char* owner = ""; ///< Who keeps the setting (the preview, the scene document).
    bool replays = false;   ///< Changing it recomputes the history.
    bool available = true;
    const char* reason = ""; ///< Unavailable: why, and what it would need.
};
/// @return The switches of 06.2, the available ones first, then those shown disabled with their reasons.
std::span<const ContributionSwitch> contributionSwitches();
const ContributionSwitch& contributionSwitch(std::string_view id);

// ---- Probe (06.2)
// ------------------------------------------------------------------------------------------

/// @return Empty when a probe reading may be shown for the picture now, else why not: the clock plays, no
/// frame yet, the picture is of another step than the clock's or still being updated.
std::string probeUnavailable(bool playing, const PreviewFrame* frame, std::int64_t clockStep, bool current);
/// @return What a kept frame holds under a plane point, without the run: the output's cell and value, the
/// transfer's cell with emission, coverage, densities, transmittance and the raw light when the frame kept
/// its views. Medium density, velocity and masks stay empty (only the run has them: a click probe).
ProbeReading probeFrame(const PreviewFrame& frame, WorldPoint at);
/// @brief One line of a probe reading for people.
struct ProbeLine {
    std::string name{};  ///< "Raw light (R-HRC)".
    std::string value{}; ///< The raw value, or "not available".
    std::string where{}; ///< Grid and cell: "transfer 412 x 232, cell (130, 116), 0.04 m".
    bool available = true;
    std::string reason{}; ///< When not available.
};
/// @param fromRun The reading came from the run (a click), so the medium and masks were read.
std::vector<ProbeLine> probeLines(const ProbeReading& reading, bool fromRun);

// ---- The full-wall check (06.3)
// ----------------------------------------------------------------------------

/// @return The extended area of a scene: the camera's visible rectangle at its reference viewport, grown by
/// the margin on every side (sources and obstacles there still count).
prkos::aether::PlaneRect extendedArea(const PreviewScene& scene);

struct OcclusionCheck {
    bool measured = false;                  ///< The frame held the raw field to measure.
    std::string unavailable{};              ///< Why it was not measured.
    bool isolated = false;                  ///< Only the one source lights the field, and the wall is full.
    std::vector<std::string> notIsolated{}; ///< What else contributes, or what is wrong with the wall.
    double front = 0;                       ///< Mean raw value (brightest channel) between source and wall.
    double behind = 0;                      ///< Largest raw value behind the wall.
    int frontCells = 0, behindCells = 0;
    double tolerance = 0; ///< Relative to `front`.
    std::string format{}; ///< Where the tolerance comes from.
    bool passed = false;  ///< Measured, isolated, and behind <= front * tolerance.
    prkos::aether::PlaneRect frontArea{}, behindArea{};
};
/// @param scene The scene as drawn (with Inspect Lighting: the inspected one).
/// @param request What the frame was drawn with (the scene lights and the transfer must be on).
OcclusionCheck checkFullWall(const PreviewFrame& frame, const PreviewScene& scene, std::string_view lightId,
                             std::string_view wallId, const RenderRequest& request);

// ---- The first experiment (06.3)
// ---------------------------------------------------------------------------

inline constexpr std::string_view experimentSceneId = "first-experiment";
inline constexpr std::string_view experimentLight = "source";
inline constexpr std::string_view experimentWall = "wall";
inline constexpr std::string_view experimentSlits = "slits";
inline constexpr std::string_view experimentBurst = "burst";
inline constexpr std::string_view experimentEffect = "furnace-burst";
/// The one step the whole experiment looks at: furnace-burst's flash.
inline constexpr std::int64_t experimentStepIndex = 9;

/// @brief One step of the guided experiment.
struct ExperimentStep {
    int number = 0;
    std::string title{};
    std::string doThis{};                    ///< What the step sets up.
    std::string expect{};                    ///< What to see.
    std::vector<LightingChannel> channels{}; ///< In the order to look at them; the first is shown.
    prkos::aether::FogMode fog = prkos::aether::FogMode::Transfer;
    bool measuresWall = false; ///< Step 2: the full-wall check.
    bool compares = false;     ///< Step 5: A/B of fog modes.
};
/// @return The six steps of 06.3.
const std::vector<ExperimentStep>& firstExperimentSteps();
/// @return The experiment's scene for a step (1 to 6), built with the scene commands: every step starts
/// from the same empty scene, so a step always gives the same scene.
PreviewScene experimentScene(int step);
/// @return The slit wall's openings in cells of a transfer grid (each must be resolvable: 4 or more).
double openingCells(const PreviewScene& scene, double transferCellM);

/// @brief What the experiment holds fixed, taken when it is set up.
struct ExperimentLocks {
    SceneCamera camera{};
    float exposureEv = 0;
    bool bloom = false;
    std::int64_t step = experimentStepIndex;
    std::uint32_t seed = 0;
};
/// @return What differs from the locks now (empty: all held).
std::vector<std::string> brokenLocks(const ExperimentLocks& locks, const SceneCamera& camera,
                                     const DisplaySettings& display, std::int64_t step, std::uint32_t seed);
} // namespace michelsonMorley
