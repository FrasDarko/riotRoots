/// @file
/// @brief The A/B comparison as the window runs it (work order 11.2): slots holding a capture with what
/// made it, the runs the comparison asks the preview's worker for (one at a time: A, then B), whether a
/// run's result may become a capture, the difference image, and the description exported beside a PNG.
/// @details A **slot** is a `Capture` (studio/comparison.hpp) with the scenario, request, display settings
/// and step that made it, so it can be run again, and the picture as it was looked at. `Pin A` takes the
/// slot of the preview's shown frame; B is the current preview or a slot of a run.
///
/// **Runs** (`CompareJob`) are complete scenarios and requests: an experiment preset's variants, or a slot
/// run again (Re-run A). The window gives them to the one preview worker in turn, never in parallel (11.2
/// point 4), from an empty world at step 0 to their step; optical-only variants share one history and are
/// only drawn again. `checkResult` decides what a result is worth (13.2, A/B): a failed run, a step short of
/// the target, or a history other than the job's own (its seed or a revision changed while it was being
/// prepared) is run again with the job's own inputs while attempts remain, then kept only as an incomplete
/// capture that says why.
///
/// **Shown frames** carry reasons of their own (`shownFrameNotes`): with Inspect Lighting the optical inputs
/// of an edited scene are drawn over a kept history, which the scenario alone cannot repeat.
///
/// **The difference image** exists only for comparable grids (`compareHdr` / `compareDisplay` decide) and
/// says which space it shows: linear HDR before exposure and tone mapping, or the display picture after them.
///
/// **Export** writes a clean PNG (the display picture: sRGB 8-bit after the display conversion) and this
/// JSON beside it; the linear HDR is not saved, and the description says so (11.3, Export).
///
/// @code
///   using namespace michelsonMorley;
///   std::vector<CompareJob> jobs = presetJobs(presets[0], clock.step());
///   std::uint64_t g = preview.runAside(jobRequest(jobs[0]));
///   // later, with the published result r of generation g:
///   ResultCheck check = checkResult(*r, jobs[0]);
///   if (check.use == ResultUse::Retry) { ++jobs[0].attempts; preview.runAside(jobRequest(jobs[0])); }
///   DisplayImage diff = differenceImage(a.capture, b.capture, DifferenceSpace::LinearHdr, 0);
///   writeOwnFile(folder / (stem + ".json"), captureDescription(a.capture, stem + ".png").dump(2));
/// @endcode
#pragma once
#include "studio/comparison.hpp"
#include "studio/previewWorker.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
/// @brief A capture with what made it, so it can be run again.
struct CompareSlot {
    std::string name{};
    Capture capture{};
    std::shared_ptr<const RunScenario> scenario{};
    RenderRequest render{};
    DisplaySettings display{};
    std::int64_t step = 0;
    DisplayImage shown{}; ///< The picture as it was looked at (its channel, or the final picture).
    std::string note{};   ///< What else this side changed, or what it cannot show.
    bool exact = true;    ///< False when more than the experiment's subject changed.
};
/// @brief One run the comparison asks the preview's worker for.
struct CompareJob {
    std::string name{};
    std::shared_ptr<const RunScenario> scenario{};
    RenderRequest render{};
    DisplaySettings display{};
    std::int64_t step = 0;
    std::string note{};
    bool exact = true;
    int attempts = 0; ///< Runs of it made so far.
};
/// @return The worker's request for a job: its own scenario and step, drawn, no Inspect Lighting.
PreviewRequest jobRequest(const CompareJob& job);
/// @return The jobs of an experiment preset at a step, in its variants' order (none when unavailable).
std::vector<CompareJob> presetJobs(const ExperimentPreset& preset, std::int64_t step);
/// @return A job that runs a slot again with its own inputs (Re-run A).
CompareJob rerunJob(const CompareSlot& slot, std::string name);
/// @return The slot of a job's accepted result.
CompareSlot slotOf(const CompareJob& job, const PreviewResult& result, const CaptureLabels& labels);

/// @brief What to do with a result of a job.
enum class ResultUse {
    Capture,   ///< It is the job's state: capture it.
    Retry,     ///< Not the job's state: run the job again with its own inputs.
    Incomplete ///< Still not: keep what there is, marked with the reason (or nothing without a frame).
};
struct ResultCheck {
    ResultUse use = ResultUse::Capture;
    std::string reason{};
};
/// The most runs of one job: a result that does not match is run once more, then marked.
inline constexpr int compareAttempts = 2;
/// @brief Whether a result of a job (after `job.attempts` runs) may become its capture (see the file
/// comment).
ResultCheck checkResult(const PreviewResult& result, const CompareJob& job);
/// @return Why a capture of a frame the preview showed cannot be repeated from its scenario, beyond
/// `capture`'s own reasons.
std::vector<std::string> shownFrameNotes(const PreviewFrame& frame, const RunScenario& scenario);

enum class DifferenceSpace { LinearHdr, Display };
/// @return |A - B| per pixel for the screen, the largest channel per pixel as grey, times `gain` (not
/// positive: automatic, the largest difference to white); labelled with its space and display scale. Empty,
/// with the reason as its label, when the grids are not comparable.
DisplayImage differenceImage(const Capture& a, const Capture& b, DifferenceSpace space, float gain);

/// @return The description exported beside a capture's PNG: what the image holds (the display conversion;
/// the linear HDR is not saved), the locked inputs, and why it is incomplete.
nlohmann::ordered_json captureDescription(const Capture& capture, std::string_view imageFile);
/// @return The description of a comparison: both captures, the differing inputs (logical first), the image
/// differences with their spaces, and the incomplete marks.
nlohmann::ordered_json comparisonDescription(const Comparison& comparison, const Capture& a, const Capture& b,
                                             std::string_view imageA, std::string_view imageB);
/// @return A file name stem from a time stamp and a label, with only letters, digits, '-' and '_'.
std::string exportStem(std::string_view stamp, std::string_view label);
/// @return The pictures a scenario's effects use (textures' `path` and `emission`), content-relative, sorted,
/// each once: the resources a capture is bound to (11.1).
std::vector<std::string> resourcePaths(const RunScenario& scenario);
} // namespace michelsonMorley
