/// @file
/// @brief RHIZOME in the running game: one experiment on the level's buildings, the panel that controls it
/// and the lines it shows.
/// @details The panel only reads what the last step left and queues what is to be done; Runtime does that on
/// the boundary between frames (obey()). The experiment lives on while the panel is closed. Without one
/// nothing is cast, stepped or drawn.
/// @code
///   RhizomeConsole console(assets, [&] { return levelScene(document, terrain, name); }); // on a worker
///   console.ask({.what = Order::Enable});
///   console.obey();  console.grow(seconds);  console.gather();              // once a frame
/// @endcode
#pragma once
#include "atlas/rhizome/experiment.hpp"
#include "atlas/rhizome/presets.hpp"
#include "atlas/rhizome/runner.hpp"
#include "atlas/rhizomeLines.hpp"
#include "prkos/geometry/camera.hpp"
#include <array>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atlas {
struct Scene;
class RhizomeConsole {
public:
    using Source = std::function<std::shared_ptr<rhizome::Scene>()>;
    struct Order {
        enum What {
            Enable,
            Disable,
            Plant, ///< At `at`, towards `towards`.
            Goal,
            ClearGoal,
            Turn,
            Run,
            Pause,
            Step,
            Decision,
            Reset,
            Clear,
            Rules,
            Branching,
            Preferences,
            Select, ///< The branch `branch`, to be looked at closely.
            Speed,
            Keep,  ///< The lines so far as the reference.
            Match, ///< Whether what grows pauses once it is as long as the reference: `value`.
            Forget,
            Follow,  ///< The recipe `text`, a file below the assets.
            Compare, ///< `line`, of a test, as the reference.
        } what{};
        prkos::rhizome::SurfaceRef at{};
        prkos::rhizome::Vec3 towards{};
        prkos::rhizome::GrowthRules rules{};
        prkos::rhizome::Branching branching{};
        prkos::rhizome::Preferences preferences{};
        prkos::rhizome::BranchId branch{};
        double value{};
        std::string text{};
        std::shared_ptr<const rhizome::Line> line{};
    };
    /// What the next press in the scene does.
    enum class Tool { None, Plant, Goal, Turn, Select };

    RhizomeConsole(std::filesystem::path assets, Source source);
    ~RhizomeConsole();
    void ask(Order order) {
        orders_.push_back(std::move(order));
    }
    /// @brief Do what was asked for. Between two frames.
    void obey();
    void grow(double seconds);
    /// @brief The lines of this frame.
    void gather();
    std::span<const prkos::paint::LineSpan> spans() const {
        return lines_.spans();
    }
    /// @return Whether there is something that must go on while no panel is open.
    bool alive() const {
        return bool(live_) || loading_.valid() || !orders_.empty();
    }
    /// @brief Wait for the scene, follow a recipe and let `seconds` pass at once: for a picture.
    void show(const std::filesystem::path& recipe, double seconds);
    /// @brief Choose layers and the tab of the panel by name, as "borders,plan,inspector", or run tests:
    /// "ten", or one by its key as "tests,MOVE-09/lower-left"; or select a branch, as "inspector,branch-7";
    /// or "compare": what has grown becomes A, and the same grows again to its length with the usual
    /// preferences.
    /// @throws std::invalid_argument for a name that is none of these.
    void look(std::string_view names);

    /// @brief The pointer over the scene, level metres as drawn: for planting by a press and a drag.
    void hover(prkos::math::Vec2 drawn);
    bool press(prkos::math::Vec2 drawn); ///< @return Whether the tool took it.
    void release(prkos::math::Vec2 drawn);
    void drop() { ///< Put the tool away.
        tool = Tool::None;
        dragged_.reset();
    }
    Tool tool = Tool::None;

    void panel(); ///< Dear ImGui, in the window that is open.
    void overlay(const Scene& scene);
    RhizomeLayers layers;
    double gatherMs{};
    prkos::paint::LineWork lineWork{}; ///< What its lines cost the renderer lately, for the panel.

private:
    void enable(bool wait);
    void ready();
    void match(); ///< Let what was just planted pause at the length of the reference, if that is wanted.
    void experimentTab();
    void rulesTab();
    void preferencesGroup();
    void branchingGroup();
    void comparison(); ///< The reference beside what grows now.
    void inspectorTab();
    void preferenceFacts(const prkos::rhizome::Growth& tip); ///< What it stands on, for what it prefers.
    void branchFacts(); ///< Of the branch that is selected, and which that is.
    void costTab();
    void testsTab();
    void testDetails(const rhizome::RunResult& result);
    void runTests(std::vector<rhizome::CaseKey> keys);
    bool comparable(const rhizome::RunResult& result) const; ///< Its line lies on this level's buildings.
    void compare(const rhizome::Line& line);
    prkos::rhizome::Pick under(prkos::math::Vec2 drawn) const;

    std::filesystem::path assets_;
    Source source_;
    rhizome::Presets presets_;
    std::future<std::shared_ptr<rhizome::Scene>> loading_;
    std::unique_ptr<rhizome::Experiment> live_;
    std::vector<Order> orders_, doing_;
    RhizomeLines lines_;
    prkos::rhizome::GrowthRules rules_;   ///< As the panel shows them; sent when they change.
    prkos::rhizome::Branching branching_; ///< Likewise.
    prkos::rhizome::Preferences preferences_ = rhizome::Experiment::usual;
    int preset_ = 0;
    int tab_ = -1; ///< To be opened next; -1: as the user left it.
    struct Drag {
        prkos::rhizome::SurfaceRef at;
        prkos::rhizome::Vec3 from, to; ///< In the instance's frame.
    };
    std::optional<Drag> dragged_;
    /// What grows now, measured again once it is so much longer or stands.
    struct Measured {
        rhizome::Cover cover;
        std::uint64_t planting{};
        double untilM{};
    } measured_;
    int shownTest_{};   ///< Which line of a test is to be shown in the level.
    bool match_ = true; ///< What is grown to compare pauses at the length of the reference.
    prkos::rhizome::Pick hovered_{};
    std::string message_;
    std::array<bool, 16> locked_{};
    // Made when the first test is run, on scenes of its own; the runner is broken off before the rest goes.
    std::unique_ptr<rhizome::Library> library_;
    std::unique_ptr<rhizome::Runner> runner_;
    rhizome::CaseKey selected_;
};
} // namespace atlas
