/// @file
/// @brief The window's A/B comparison (work order 11): A pinned from the shown frame, B the current preview
/// or a run's capture, the runs of presets and of Re-run A through the preview's one worker in turn, the
/// documents' apply lock held while they run, the user's session put back after them, the pictures for
/// the viewport (toggle, split, side by side, the difference), and export to the local folder.
/// @details Owned by the `Workbench` (it is shared by every workspace: the viewport's A/B button opens it
/// anywhere; the Lighting workspace has its full panel). The rules live in studio/comparison.hpp and
/// studio/compareSession.hpp; this object only holds the state and drives the preview:
///
/// - `pinA` takes the shown frame when it is paused and current: a clean capture with its locked inputs.
///   B follows the current preview (captured whenever a new current result or other display settings
///   arrive) until a run's slot is chosen as B.
/// - `run` (presets, Re-run A, the fog modes of 06.3) puts complete jobs in a queue and gives them to the
///   preview one at a time (`Preview::runAside`): A, then B. While they run, the clock is paused, the
///   documents' apply lock is held (a new revision is prepared and waits, 04.2) and nothing of the user's
///   is touched; after the last one the user's selection and playback come back and the lock is released
///   (unless the user holds it with `setLocked`). Results that are not the job's own state are run again,
///   then marked incomplete (`checkResult`).
/// - Textures of A, B and the difference are uploaded when they change, never per frame.
///
/// UI thread only.
///
/// @code
///   CompareBench& ab = bench.compare();
///   if (std::string why = ab.pinA(bench); !why.empty()) { note(why); }
///   ab.open = true;                                           // the viewport shows A and B
///   ab.runFogModes(bench);                                    // A ambient fog, B R-HRC, no medium
///   ab.update(bench);                                         // each frame (the workbench does it)
/// @endcode
#pragma once
#include "studio/compareSession.hpp"
#include "view/screenTexture.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace michelsonMorley {
class Workbench;
struct Selection;

class CompareBench {
public:
    enum class Mode { Toggle, Split, SideBySide, Difference };
    explicit CompareBench(SDL_Renderer* renderer);

    // ---- How it is looked at (never part of a capture) ----------------------------------------------------
    bool open = false; ///< The viewport shows the comparison.
    Mode mode = Mode::Split;
    float split = .5f;  ///< Split: share of the picture's width showing A.
    bool showA = false; ///< Toggle: A (else B).
    DifferenceSpace space = DifferenceSpace::LinearHdr;
    float differenceGain = 0; ///< Not positive: automatic.

    // ---- What is compared -------------------------------------------------------------------------------
    const std::optional<CompareSlot>& a() const {
        return slotA;
    }
    const std::optional<CompareSlot>& b() const {
        return slotB;
    }
    /// @return Whether B follows the current preview.
    bool bLive() const {
        return followCurrent;
    }
    /// @return The slots of the last runs, in their order.
    const std::vector<CompareSlot>& runs() const {
        return ran;
    }
    /// @return A against B, once both exist.
    const std::optional<Comparison>& comparison() const {
        return compared;
    }
    /// @return The difference picture of the current space and gain (empty with its reason as label).
    const DisplayImage& difference() const {
        return diff;
    }
    /// @return The result of the last Re-run A: whether it matched, and what differed.
    struct Rerun {
        bool done = false, matches = false;
        std::vector<InputDifference> inputs{};
        ImageDifference hdr{};
    };
    const Rerun& rerun() const {
        return again;
    }

    /// @brief Pin A: the shown frame, paused and current. @return Empty, or why not.
    std::string pinA(Workbench& bench);
    void clearA();
    /// @brief A run's slot as A or B (B stops following the preview).
    void chooseA(std::size_t run);
    void chooseB(std::size_t run);
    /// @brief B follows the current preview again.
    void followPreview();
    /// @brief Swap A and B (B stops following).
    void swap();

    // ---- Runs -------------------------------------------------------------------------------------------
    /// @return The experiment presets of 11.3 built on A (else on the current preview).
    std::vector<ExperimentPreset> presets(const Workbench& bench) const;
    /// @brief Run a preset's variants at A's step (else the clock's); A and B become the first two.
    std::string runPreset(Workbench& bench, const std::string& id);
    /// @brief 06.3 step 5: the current state with ambient fog (A), R-HRC (B) and no medium.
    std::string runFogModes(Workbench& bench);
    /// @brief Run A again from its own inputs and compare it with A.
    std::string rerunA(Workbench& bench);
    /// @brief Stop the runs; the session comes back.
    void cancel(Workbench& bench);
    /// @return Whether runs are out; what runs ("ambient fog, 2 of 3").
    bool running() const {
        return !queue.empty();
    }
    const std::string& status() const {
        return progress;
    }

    // ---- The apply lock (04.2) ------------------------------------------------------------------------
    /// @brief Hold the documents' apply lock while comparing (new revisions wait), or release it.
    void setLocked(Workbench& bench, bool locked);
    bool locked() const {
        return userLock;
    }
    /// @return The documents whose newer valid revision waits for the lock to end.
    std::vector<std::string> waiting(const Workbench& bench) const;

    // ---- Export ---------------------------------------------------------------------------------------
    /// @brief Clean PNGs of A and B with their JSON descriptions and the comparison's, in
    /// `<local>/captures/`. @return The comparison's JSON file (or A's alone), empty with `error` set.
    std::filesystem::path exportCaptures(Workbench& bench, std::string* error);

    // ---- Each frame -------------------------------------------------------------------------------------
    void update(Workbench& bench);
    view::ScreenTexture& textureA() {
        return *texA;
    }
    view::ScreenTexture& textureB() {
        return *texB;
    }
    view::ScreenTexture& textureDifference() {
        return *texDiff;
    }

private:
    struct SessionState {
        std::map<std::string, std::vector<std::string>> selections{};
        bool playing = false;
        std::int64_t step = 0;
        bool inspecting = false;
    };
    std::string start(Workbench& bench, std::vector<CompareJob> jobs, std::string title, int chooseA,
                      int chooseB, bool rerunOfA);
    void submitFront(Workbench& bench);
    void finish(Workbench& bench);
    void restore(Workbench& bench);
    CaptureLabels labels(Workbench& bench, const RunScenario& scenario, std::string label,
                         const PreviewFrame& frame) const;
    CompareSlot shownSlot(Workbench& bench, std::string name) const;
    void changed();
    void applyLock(Workbench& bench);

    std::unique_ptr<view::ScreenTexture> texA, texB, texDiff;
    std::optional<CompareSlot> slotA{}, slotB{};
    bool followCurrent = true;
    std::uint64_t bKey = 0;
    std::vector<CompareSlot> ran{};
    std::optional<Comparison> compared{};
    DisplayImage diff{};
    std::uint64_t diffKey = 0;
    Rerun again{};

    std::deque<CompareJob> queue{};
    std::vector<CompareSlot> finished{};
    std::size_t total = 0;
    std::string title{}, progress{};
    int pickA = 0, pickB = 1;
    bool rerunning = false;
    SessionState saved{};
    bool userLock = false, lockHeld = false; ///< The user's wish; whether this object set the lock.
    std::uint64_t serial = 1, uploaded = 0;
    std::uint64_t textures = 0; ///< The workbench's texture generation the textures were made in.
};
} // namespace michelsonMorley
