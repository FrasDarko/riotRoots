/// @file
/// @brief One plant on a scene, with what it needs to be repeated: where it was planted, its rules, how it
/// branches, what it prefers, its goal, and the lines it grew before, to be compared with.
/// @details The same class runs in the game, in a test and without a window. It adds nothing to how the plant
/// grows; it only feeds it time, measures it and remembers.
///
/// @code
///   Experiment experiment(scene);
///   experiment.setRules(kinds.find("P01")->rules);
///   experiment.plant(*scene->near({54.6, -1.2, 3.8}), {1, 0, 0});
///   experiment.advance(1. / 60);                    // every frame, simulated seconds
///   experiment.setBranching({.on = true, .depth = 1});
///   experiment.keepReference("seed 37");            // the lines so far, as A
///   experiment.reset();                             // the same again
/// @endcode
#pragma once
#include "atlas/rhizome/cover.hpp"
#include "atlas/rhizome/scene.hpp"
#include "prkos/rhizome/plant.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace atlas::rhizome {
/// @brief An experiment in a file: what is planted where, by places of the level and not by numbers that
/// change with a building's shape.
struct Recipe {
    std::string name, level, building; ///< The level file below the assets; the thing's name.
    std::string preset;                ///< Empty: the rules as they are by default.
    Vec3 from{}, towards{};            ///< Level metres.
    std::optional<Vec3> goal;
    std::uint64_t seed = 1;
    rz::Branching branching;     ///< Off, unless the file says how it branches.
    rz::Preferences preferences; ///< Both 0, unless the file says otherwise: as every file did once.
};
/// @throws std::runtime_error naming what is missing.
Recipe loadRecipe(const std::filesystem::path& file);

/// @brief How long the ticks took, of the last few hundred that did something.
class TickTimes {
public:
    void add(double us) {
        us_[count_++ % us_.size()] = float(us);
    }
    void clear() {
        count_ = 0;
    }
    std::size_t count() const {
        return std::min(count_, us_.size());
    }
    struct Summary {
        double median{}, p95{}, p99{}, most{};
    };
    Summary summary() const; ///< Sorts a copy: for a panel that is open or a report.

private:
    std::array<float, 512> us_{};
    std::size_t count_{};
};

class Experiment {
public:
    explicit Experiment(std::shared_ptr<Scene> scene, std::size_t points = 8192);

    Scene& scene() {
        return *scene_;
    }
    const Scene& scene() const {
        return *scene_;
    }
    const rz::Plant& plant() const {
        return plant_;
    }
    const rz::Growth& growth() const { ///< The main stem.
        return plant_.main();
    }
    rz::Growth& growth() {
        return plant_.main();
    }

    void setRules(const rz::GrowthRules& rules) {
        plant_.setRules(rules);
    }
    void setBranching(const rz::Branching& branching) {
        plant_.setBranching(branching);
    }
    /// @brief What a new experiment prefers.
    static constexpr rz::Preferences usual{.wallAffinity = .8, .saturation = .6};
    void setPreferences(const rz::Preferences& preferences) {
        plant_.setPreferences(preferences);
    }
    /// @brief Whether the cells the plant lies in are wanted, also when it does not prefer empty ones.
    void showCells(bool on) {
        plant_.watchCells(scene_->surfaces, on);
    }
    void pause() {
        plant_.pause();
    }
    void resume() {
        plant_.resume();
    }
    /// @brief Plant, and remember where. The line there was is gone.
    bool plant(const rz::SurfaceRef& at, Vec3 towards);
    /// @brief Set a goal, or take it away.
    void aim(const std::optional<rz::SurfaceRef>& goal);
    /// @brief Plant again at the same place with the rules and the goal of now. @return Whether there is one.
    bool reset();
    void clear();
    /// @brief The recipe's rules, place and goal. @return What of it is not in the scene; empty: all is.
    std::string follow(const Recipe& recipe, const rz::GrowthRules& rules);

    /// @brief Let simulated time pass, `speed` times as fast, in at most `ticksAtOnce` ticks.
    int advance(double seconds);
    void step();
    void toDecision();

    /// @brief The branch that is looked at closely; the main stem until another is chosen.
    rz::BranchId selected() const {
        return selected_ < plant_.size() ? selected_ : rz::mainStem;
    }
    void select(rz::BranchId id) {
        selected_ = id;
    }
    /// @return The branch whose line is drawn nearest to a place of the picture, within `reachM`.
    std::optional<rz::BranchId> branchNear(prkos::math::Vec2 drawn, double reachM) const;

    /// @brief Keep the lines so far to compare the next ones with. Nothing of them grows.
    void keepReference(std::string label);
    struct Reference {
        std::string label;
        rz::GrowthRules rules;
        rz::Branching branching;
        rz::Preferences preferences;
        Cover cover;                        ///< Nothing for lines that were not grown here.
        double lengthM{};                   ///< Of the main stem.
        std::size_t branches{};             ///< Side branches.
        std::vector<rz::TrailPoint> points; ///< Of all branches, one after the other.
        std::vector<rz::TrailPage> pages;
        std::uint64_t serial{}; ///< Another number for every one that is kept.
    };
    /// @brief Any other lines to compare with.
    void keep(Reference lines) {
        lines.serial = ++kept_;
        reference = std::move(lines);
    }
    std::optional<Reference> reference;

    double speed = 1;
    /// It pauses once all its branches together are so long, metres; 0: never. For comparing two of a length.
    double pauseAtM{};
    int ticksAtOnce = 400;
    double lateS() const { ///< Simulated time still to be grown because of `ticksAtOnce`.
        return lateS_;
    }
    TickTimes times;
    const std::optional<Anchor>& origin() const {
        return origin_;
    }
    const std::optional<rz::SurfaceRef>& goal() const {
        return goal_;
    }

private:
    template <class Work> void timed(Work&& work);

    std::shared_ptr<Scene> scene_;
    rz::Plant plant_;
    rz::BranchId selected_ = rz::mainStem;
    std::uint64_t kept_{};
    std::optional<Anchor> origin_;
    std::optional<rz::SurfaceRef> goal_;
    double lateS_{};
};
} // namespace atlas::rhizome
