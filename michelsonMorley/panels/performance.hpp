/// @file
/// @brief The Performance workspace (work order MM_10 and MM_12): the Profile Inspector and its passes
/// table, and the Performance Lab (configure, start, cancel, export, live graphs, percentiles).
/// @details Three pieces, each drawn by the workspace in panels/performanceWorkspace.cpp:
///
/// - `ProfilePanel` (panels/profilePanel.cpp): the quality profile the preview uses for its paused pictures.
///   It follows the active profile document (`Workbench::activeDocument(DocumentKind::Profile)`), or, with
///   none open, a profile made from what the preview uses now (Medium at the start). Settings are edited as
///   a proposal (`ProfileEdit`): the passes table shows what it would change, and it is applied on release
///   (or by Apply) when valid; a refused proposal leaves the last valid profile applied and says why. An
///   applied profile goes into the profile document's working text (one history entry; Save Profile writes
///   it) and into the preview (`Preview::setQuality`, `setPausedOutput`). The panel follows every frame
///   (`Workspace::background`), whichever workspace is shown; a quality or size another control gave the
///   preview is taken as the applied profile rather than fought.
/// - `LabPanel` (panels/labPanel.cpp): a series described from the scene, the effect, the profile and the
///   counts, run by a `LabRunner` on its own thread. Before it starts the session is written and the
///   preview paused; while it runs the measured inputs cannot be edited; when it ends (seen every frame,
///   whichever workspace is shown) the preview carries on as it was.
/// - The workspace itself: the Lab's setup on the left, the Profile Inspector on the right, the passes
///   table and the Lab's graphs and table in the bottom strip, Start / Cancel / Export in the toolbar.
///
/// The functions at the end let the demos (app/performanceDemo.cpp) drive the workspace.
///
/// @code
///   ProfilePanel profile;  LabPanel lab;
///   // each frame, whichever workspace is shown (Workspace::background):
///   profile.follow(bench);  lab.follow(bench);
///   profile.inspector(bench);   // right column
///   profile.passes(bench);      // bottom tab
///   lab.setup(bench, profile);  lab.results(bench);
/// @endcode
#pragma once
#include "studio/document.hpp"
#include "studio/labRunner.hpp"
#include "studio/previewInputs.hpp"
#include "studio/profilePasses.hpp"

#include "toolkit/graphEditor.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace michelsonMorley {
class Workbench;
class Workspace;

class ProfilePanel {
public:
    /// @brief Follow the active profile document and keep the preview on the applied profile.
    void follow(Workbench& bench);
    /// @brief The Profile Inspector: the document, Aether's profiles, the settings, Apply / Revert / Reset.
    void inspector(Workbench& bench);
    /// @brief The passes table of 10.2 for every target Aether plans, requested, accepted and proposed.
    void passes(Workbench& bench);
    /// @return The profile applied to the preview.
    const QualityProfileDocument& applied() const;
    /// @brief Propose a memory budget and apply it at once (the demos).
    void applyMemory(Workbench& bench, std::optional<std::uint64_t> bytes);

private:
    void adopt(Workbench& bench, const QualityProfileDocument& profile, bool fresh);
    void apply(Workbench& bench);
    void released(Workbench& bench);
    void documentRow(Workbench& bench);
    void settings(Workbench& bench);
    void summary(Workbench& bench);
    const PlanComparison& plan(Workbench& bench, const QualityProfileDocument& profile, bool proposal);

    std::optional<ProfileEdit> edit{};
    DocumentId document = 0;  ///< The profile document followed (0: none).
    ContentHash textRead = 0; ///< Its working text when last read.
    std::vector<std::string> refused{};
    std::string refusedWhat{};
    bool applyOnRelease = true;
    bool planAtReference = false; ///< The table at the game's reference viewport instead of the output.
    std::string hoveredGroup{};
    QualityChoice pushedChoice{}; ///< What the preview was last given (or found using).
    prkos::aether::GridSize pushedOutput{};
    struct Cached {
        std::uint64_t key = 0;
        PlanComparison plan{};
    } appliedPlan{}, proposedPlan{};
    std::map<ContentHash, std::vector<TargetComponents>> components{};
};

class LabPanel {
public:
    LabPanel();
    /// @brief Take new samples, and restore the preview when a series has ended.
    void follow(Workbench& bench);
    /// @brief Configure (left column): scene, effect, profile, counts, repetitions, warm-up, frames, layout.
    void setup(Workbench& bench, const ProfilePanel& profile);
    /// @brief Start / Cancel / Export and the progress (toolbar and setup).
    void commands(Workbench& bench, const ProfilePanel& profile, bool compact);
    /// @brief Live graphs of CPU step and render ms per frame (GPU N/A) and the percentile table.
    void results(Workbench& bench);
    bool running() const {
        return runner.running();
    }
    bool hasReport() const {
        return runner.report() != nullptr;
    }
    /// @brief A short series for the demos: these counts, few frames, Low at a small output.
    bool startShort(Workbench& bench, const ProfilePanel& profile, const std::string& effect,
                    std::vector<int> counts, int frames);
    /// @brief Cancel the series being measured (as the Cancel button does).
    void cancel() {
        runner.cancel();
    }
    /// @brief Continue the cancelled series (as the Continue button does). @return Whether it started.
    bool resume(Workbench& bench);
    /// @return The current or last run's progress, and its report once it ended (demos and tests).
    LabProgress progress() const {
        return runner.progress();
    }
    std::shared_ptr<const LabReport> report() const {
        return runner.report();
    }

private:
    std::shared_ptr<const SeriesDescription> describe(Workbench& bench, const ProfilePanel& profile,
                                                      std::string* missing);
    /// @return The chosen effect's text (an open document's active revision, else its file), or null.
    const EffectText* effectText(Workbench& bench, std::string* missing);
    std::vector<int> chosenCounts() const;
    bool start(Workbench& bench, const ProfilePanel& profile);
    /// @brief What Start and Continue do before the run: write the session and pause the preview.
    void pausePreview(Workbench& bench);
    void exportReport(Workbench& bench);
    void graphs(Workbench& bench, float width, float height);
    void table(Workbench& bench);
    void target(Workbench& bench);

    // Configure (fixed into the description at Start).
    std::string label = "lab series";
    int sceneChoice = 0;   ///< 0: the preview's scene; else 1 + index into the open scene documents.
    std::string effect{};  ///< Effect id.
    int profileChoice = 0; ///< 0: the applied profile; 1..4: Aether's Low..Ultra.
    bool useProfileOutput = true;
    prkos::aether::GridSize output{480, 270};
    std::vector<int> standardCounts{1, 5, 10, 25, 50, 100};
    std::vector<bool> countOn{};
    bool control = true;
    int repetitions = 3;
    int warmUpSteps = 30;
    int measuredFrames = 60;
    int layoutSeed = 1;
    bool staggered = false;
    double staggerSeconds = .05;
    double spread = .8;
    int instanceCapacity = 4096, particleCapacity = 65536;
    FogTransferTarget fogTarget{};

    // The run.
    LabRunner runner{};
    std::vector<LabSample> samples{};
    std::uint64_t samplesOf = 0; ///< runSerial() the samples belong to.
    struct Restore {
        bool pending = false;
        bool playing = false;
    } restore{};
    bool playedDuring = false; ///< The preview was played while the series ran.
    std::uint64_t plannedKey = 0;
    PlannedCounts planned{};
    std::string plannedMissing{};
    CollectedEffects collected{}; ///< The effect texts found last (effectText points into it).
    std::string exported{};
    toolkit::Graph stepGraph{}, renderGraph{}, gpuGraph{};
    toolkit::GraphDrag stepDrag{}, renderDrag{}, gpuDrag{};
    std::size_t graphedSamples = ~std::size_t(0);
    double graphedTarget = 0;
};

/// @return The Performance workspace (panels/performanceWorkspace.cpp).
std::unique_ptr<Workspace> makePerformanceWorkspace();
/// @brief The demos' hooks; a workspace other than Performance ignores them.
/// @param tab 0: Passes, 1: Lab.
void showPerformanceTab(Workspace& workspace, int tab);
void applyProfileMemory(Workspace& workspace, Workbench& bench, std::optional<std::uint64_t> bytes);
bool startShortSeries(Workspace& workspace, Workbench& bench, const std::string& effect,
                      std::vector<int> counts, int frames);
/// @return Whether the Lab has a report and is not running.
bool seriesEnded(const Workspace& workspace);
} // namespace michelsonMorley
