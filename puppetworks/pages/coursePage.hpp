/// @file
/// @brief The Course page: the playground of the animation prototype, on the play library - a course drawn
/// and edited with the mouse, batters and Crawlers playing on it, and every tuning of the game in panels.
/// @details What `src/playground.js` shows, rebuilt:
///
/// - **The course** (workbench/courseEditing.hpp, courseView.hpp): solid shapes over a metre grid, edited
/// with
///   the Rectangle, Polygon, Freehand, Erase and Place player tools, snapping, zoom at the cursor, pan with
///   the right or middle button, Follow player, Undo (100 deep), the four level files and "Flat floor only",
///   Export / Import of JSON by a path. An edit rasterises the course again and the session goes on on it
///   (workbench/playfield.hpp); a level or "Place player" respawns.
/// - **The session** (play library): batters and Crawlers in the counts the Players group sets, each driven
/// by
///   a control source (the keyboard, then a gamepad) through `prkos::input`; Pitch a pod, Clear the pods,
///   Pause, 1x, 1/4x, 1/10x, respawn.
/// - **The drawing** (view/playView.hpp, playOverlay.hpp): the characters as lit models, the course and the
///   overlay over them on one transform: the seeds, their paths and the release's prediction, the strike's
///   trail and contact, hit marks.
/// - **The panels** from the play library's slider tables (Crawler, Bat swing, Seed pod, Hit timing), with
/// the
///   movement cards the Curves page shows (`MovementCards`, on the same shared tuning), and the reaction
///   test.
/// - **Movement Analysis** (workbench/movementAnalysis.hpp): what the batter can do as tuned now, measured by
///   PuppetMaster on courses of its own; its table, its ways drawn over the course from where she last stood,
///   and Export JSON for Foundry.
///
/// Keys: those of the game (arrows or A D, Space Z K W up, Shift, C, J X, B, R, Tab), and the editor's:
/// 1-5 the tools, Enter closes a polygon, Backspace takes its last corner back, Esc drops a shape, Ctrl+Z
/// undoes, P pauses.
///
/// `--demo` runs the analysis and plays a script: a pod pitched and hit, a run and a jump, then a rectangle
/// and a freehand shape added to the course by the same editor calls the mouse makes.
#pragma once
#include "pages/layersPanel.hpp"
#include "pages/movementCards.hpp"
#include "pages/page.hpp"
#include "stage/machines.hpp"
#include "view/playView.hpp"
#include "workbench/courseEditing.hpp"
#include "workbench/courseView.hpp"
#include "workbench/movementAnalysis.hpp"
#include "workbench/playInfo.hpp"
#include "workbench/playfield.hpp"
#include "workbench/reactionTest.hpp"
#include "workbench/sharedTuning.hpp"
#include "workbench/swingMarks.hpp"

#include "prkos/input/controls.hpp"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace puppetworks {
namespace stage = seedAndSprocket::stage;

class CoursePage final : public Page {
public:
    explicit CoursePage(PageContext& context);
    std::string_view name() const override {
        return "course";
    }
    std::string_view title() const override {
        return "Course";
    }
    void frame(const PageFrame& frame) override;

private:
    // what a frame does
    void run(const PageFrame& frame);
    void demoStep(double from, double to);
    void restartDemo();
    void sync();
    void shortcuts(const PageFrame& frame);
    void drawView(const PageFrame& frame, ImVec2 size);
    std::string hudLine() const;
    // the course
    void toolbar();
    void loadLevel(seedAndSprocket::play::Course course);
    void loadFile(const std::filesystem::path& path);
    // the panels
    void playback(const PageFrame& frame);
    void playersPanel();
    void crawlerPanel();
    void swingPanel();
    void settingsPanel();
    void podPanel();
    void timingPanel();
    void analysisPanel();
    void viewPanel();

    PageContext& context_;
    SharedTuning& shared_;
    MovementCards cards_;
    LayersPanel layers_;
    std::filesystem::path assets_;
    CourseEditor editor_;
    std::uint64_t seen_ = 0;
    PlayCamera camera_;
    std::unique_ptr<Playfield> field_;
    stage::Machines& machines_;
    PlayView view_;
    ViewSettings light_;

    seedAndSprocket::play::PlayActions actions_;
    std::array<prkos::input::Controls, 2> controls_;
    std::array<prkos::input::ActionFrame, 2> frames_{};

    std::vector<SwingTrail> trails_;
    EventMarks marks_;
    ReactionTest test_;
    MovementAnalysis analysis_;
    bool ways_ = true;             ///< The measured ways are drawn ...
    prkos::math::Vec2 waysFrom_{}; ///< ... from where the batter last stood on the ground ...
    int waysTo_ = 1;               ///< ... the way she faced: 1 right, -1 left.
    char profilePath_[512]{};
    char tuningPath_[512]{};
    bool tuningFollows_ = false; ///< The file is written again at every change.
    std::string tuningWritten_;  ///< Its text as last written or opened.
    std::string tuningMessage_;
    std::string profileMessage_;
    bool testKeysWere_ = false;
    double clock_ = 0;

    prkos::input::Controls scripted_;
    prkos::input::ActionScript demo_;
    bool demoPlaying_ = false;
    double demoSeconds_ = 0;
    int demoEdits_ = 0;
    double demoAnchorX_ = 0; ///< Where the batter stood when the script began to draw.

    bool boxes_ = false, crawlerWay_ = false;
    int rateIndex_ = 0;
    char path_[512]{};
    std::string message_;
    ImVec2 viewSize_{};
};

} // namespace puppetworks
