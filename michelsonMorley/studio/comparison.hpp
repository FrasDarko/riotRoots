/// @file
/// @brief A/B comparison: captures with their locked inputs, the list of differing inputs, image differences
/// only where they mean something, and the experiment matrix of work order 11.3 as presets.
/// @details A capture (`Pin A`, work order 11.1) is a frame's clean images and everything that decided them:
/// app and engine version, effect revisions and resources, the scene's revision and seeds, the fixed step,
/// the target step and its warm-up, the event schedule, the camera and its path, exposure and display
/// settings, the output, the requested quality and the plan Aether accepted, the channel and the device.
/// Images are clean: Aether over the stand-in scene, never with the UI's overlays.
///
/// `compare(A, B)` lists the differing inputs first (logical ones decide the picture; labels and the device
/// note do not), then compares images only on equal grids: the linear HDR before exposure and tone mapping,
/// and the display picture after them, each labelled with its space. A capture is incomplete when something
/// happened that the inputs cannot repeat (a lowered plan, a refused or late event, an effect replaced
/// while the run played, a missing effect); the reasons travel with it and with every comparison using it.
///
/// Every run of the preview starts from an empty world at step 0, so a capture's warm-up is its step and a
/// cold start and a steady state differ only by the step (11.2.3). Re-running A must give equal logical
/// inputs and, on this CPU reference, the same images (`rerunMatches`).
///
/// The presets build their variants as complete scenarios and requests; optical-only variants share one
/// history (the worker re-renders the same state), the others build their own. What Aether cannot vary on
/// its own (only the transfer grid, a 3D shadow resolution, a temporal filter) is marked inexact or
/// unavailable with the input it would need.
///
/// @code
///   using namespace michelsonMorley;
///   Capture a = capture(*resultA->frame, *scenarioA, requestA, displayA, resultA->applied, {.label = "A"});
///   Capture b = capture(*resultB->frame, *scenarioB, requestB, displayB, resultB->applied, {.label = "B"});
///   Comparison c = compare(a, b);
///   for (const InputDifference& d : c.inputs) list(d.field, d.a, d.b, d.logical);
///   if (c.hdr.comparable) show(c.hdr.space, c.hdr.maxAbs, c.hdr.differing);
///   for (const ExperimentPreset& p : experimentPresets({scenario, request, display}, {})) offer(p);
/// @endcode
#pragma once
#include "studio/display.hpp"
#include "studio/hashing.hpp"
#include "studio/previewRun.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
/// @brief What the app knows about a capture beyond the run (the head-less side cannot know it).
struct CaptureLabels {
    std::string label = "A";                                          ///< Not logical.
    std::string appVersion = "unknown";                               ///< E.g. "michelson-morley 0.18.0".
    std::string engineVersion = "unknown";                            ///< Prkos Engine (Aether).
    std::vector<std::pair<std::string, ContentHash>> resources{};     ///< Pictures the effects use, by path.
    std::string device = "CPU reference (renderReference); GPU: N/A"; ///< Not logical.
};

/// @brief The locked inputs of a capture as JSON (fixed key order; the description exported beside the
/// image). Keys "label" and "device" are not logical.
struct CaptureInputs {
    nlohmann::ordered_json json = nlohmann::ordered_json::object();
};

/// @brief A clean capture: inputs, linear HDR and the display picture.
struct Capture {
    CaptureInputs inputs{};
    prkos::aether::GridMap map{};                  ///< The output's grid.
    prkos::aether::Grid<prkos::aether::Rgb> hdr{}; ///< Linear HDR over the stand-in scene, bloom included.
    DisplayImage display{};                        ///< After exposure, tone mapping and sRGB.
    std::vector<std::string> incomplete{};         ///< Why it cannot be repeated exactly; empty: it can.
};
/// @return The capture of a drawn frame. @param applied The scene actions the run applied up to the frame.
Capture capture(const PreviewFrame& frame, const RunScenario& scenario, const RenderRequest& request,
                const DisplaySettings& display, std::span<const AppliedAction> applied = {},
                const CaptureLabels& labels = {});
/// @brief Add a reason the capture is incomplete (e.g. the app noticed a reloaded resource).
void markIncomplete(Capture& capture, std::string reason);

/// @brief One input that differs, as text.
struct InputDifference {
    std::string field{};  ///< JSON pointer into the inputs, e.g. "/scene/seed", "/effects/explosion".
    std::string a{}, b{}; ///< "missing" when absent on that side.
    bool logical = true;
};
/// @return The differing inputs, logical ones first, each group in field order.
std::vector<InputDifference> differences(const CaptureInputs& a, const CaptureInputs& b);
/// @return Whether the inputs have no logical difference.
bool sameLogicalInputs(const CaptureInputs& a, const CaptureInputs& b);

/// @brief A per-pixel difference of two images, or why there is none.
struct ImageDifference {
    bool comparable = false;
    std::string reason{}; ///< When not comparable.
    std::string space{};  ///< "linear HDR (...)" or "display (sRGB 8-bit, after exposure and tone mapping)".
    double maxAbs = 0, meanAbs = 0, rms = 0; ///< Over all channels of all pixels; display values in 0..1.
    std::size_t differing = 0;               ///< Pixels with any channel apart by more than the threshold.
    std::size_t pixels = 0;
};
/// @param threshold Linear units.
ImageDifference compareHdr(const Capture& a, const Capture& b, double threshold = 1e-6);
/// @param threshold In 0..1 (the default: any change of an 8-bit value).
ImageDifference compareDisplay(const Capture& a, const Capture& b, double threshold = .5 / 255);

struct Comparison {
    std::vector<InputDifference> inputs{};
    ImageDifference hdr{}, display{};
    std::vector<std::string> incomplete{}; ///< From both captures, marked "A: " and "B: ".
    bool complete() const {
        return incomplete.empty();
    }
};
Comparison compare(const Capture& a, const Capture& b);
/// @return Whether a re-run of A is A: equal logical inputs and an equal linear image (11, completion).
bool rerunMatches(const Capture& a, const Capture& again);

/// @brief The setup an experiment varies.
struct ExperimentBase {
    RunScenario scenario{};
    RenderRequest render{};
    DisplaySettings display{};
};
/// @brief What some presets need from the user.
struct ExperimentSubjects {
    std::optional<EffectText> revisionA{},
        revisionB{};                 ///< Two revisions of one effect ("what did the tool change").
    std::int64_t changeStep = 60;    ///< When the temporal-trail change happens.
    std::string obstacle{}, light{}; ///< What it moves or turns off; empty: the first one.
};
/// @brief One side of an experiment: a complete scenario and request.
struct ExperimentVariant {
    std::string name{};
    RunScenario scenario{};
    RenderRequest render{};
    DisplaySettings display{};
    bool exact = true;  ///< False when more than the preset's subject changed (see note).
    std::string note{}; ///< What else changed, or what this side cannot show.
};
struct ExperimentPreset {
    std::string id{}, question{}, varies{}, heldEqual{};
    bool available = true;
    bool opticalOnly = false;  ///< All variants share one history: re-render the same state.
    std::string unavailable{}; ///< Why not, and the input it would need.
    std::vector<ExperimentVariant> variants{};
};
/// @return The six experiments of 11.3, built on `base`.
std::vector<ExperimentPreset> experimentPresets(const ExperimentBase& base,
                                                const ExperimentSubjects& subjects);
} // namespace michelsonMorley
