/// @file
/// @brief A plant: a main stem that may put out side branches, and they branches of their own.
/// @details The main stem is a Growth like any other and grows, to the bit, the line it would grow alone; it
/// has the goal, if there is one. Every side branch has a tip of its own that grows freely by the same rules,
/// as fast and as far as Branching says, and keeps from its own line and from the tips near it.
///
/// Chances to branch come by length and not by time: one at every whole multiple of Branching::spacingH along
/// each branch, measured over the surface. Each is taken or not by a number made from the seed, the branch
/// and the count of the chance, so that the same planting branches in the same places at any frame rate. At a
/// chance that is taken both sides are tried as moves; the better one that leads on becomes a branch and
/// makes its first move of its own in the next tick. A chance that is missed, for whatever reason, does not
/// come back.
///
/// All tips that grow take turns, one move each, within Plant::sideMoves for a tick; who did not get a turn
/// begins in the next and keeps what it is owed. At most Branching::mostTips grow at once: the main stem
/// first, then the older ones. The rest are held where they are and owe nothing.
///
/// Its Preferences hold for all tips, main stem included. What they need to know of the plant, how much has
/// grown in which small cell, is kept for all of it and only while somebody asks: a saturation above 0 or
/// watchCells(). Tips see what was grown before their turn.
///
/// The line of a branch that is done moves to a common store and its tip is free for another. Nothing that
/// has grown is ever given up for something new; when there is no room, there are no more branches.
///
/// @code
///   Plant plant;
///   plant.setRules({.heightM = 1.75, .seed = 37});
///   plant.setBranching({.on = true, .depth = 1});      // takes the memory for it now, none later
///   plant.plant(surfaces, pick.ref, direction);
///   plant.update(surfaces, 1. / 60);                   // every frame
///   for (BranchId id = 0; id < plant.size(); ++id) {
///       plant.branch(id).depth;                        // 0: the main stem
///       plant.line(id).points;                         // to be drawn
///   }
/// @endcode
#pragma once
#include "prkos/rhizome/growth.hpp"

namespace prkos::rhizome {
/// @brief How a plant branches. Lengths are in heights (GrowthRules::heightM).
struct Branching {
    bool on{};
    double spacingH = .65;    ///< From one chance to the next along a branch: .1 to 3.
    double probability = .55; ///< That a chance is taken: 0 to 1.
    double angleDeg = 42;     ///< Between a branch and what it grows from, along the surface: 10 to 85.
    double lengthH = 2.4;     ///< The most a side branch grows: .25 to 8.
    double speed = .75;       ///< Of every side branch, whatever its order, by GrowthRules::rateH: .1 to 1.5.
    int depth = 2;            ///< The highest order: 0 to deepest. The main stem is of order 0.
    int mostTips = 12; ///< So many grow at once, the main stem included while it does: 1 to mostActiveTips.
    static constexpr int deepest = 4, mostActiveTips = 64;
    Branching clamped() const;
    bool operator==(const Branching&) const = default;
};

/// @brief A branch of a plant, by the order in which they came. It stays the same until the plant is cleared.
using BranchId = std::uint32_t;
inline constexpr BranchId mainStem = 0;

struct Branch {
    BranchId parent = none;
    std::uint64_t key{}; ///< Made from the counts of the chances that led to it: the same in every run.
    SurfaceRef origin{}; ///< Where it left its parent, and which way, in the frame of what it grows on.
    Vec3 at{}, towards{};
    double onParentM{}; ///< How far along its parent that is.
    int depth{};
    bool done{};         ///< It grows no more. Never of the main stem.
    bool held{};         ///< It is not its turn: too many grow, or branching is off.
    GrowthState state{}; ///< Of its tip; with `done`, how that ended.
    Cause cause{};
    Closed closed{};
    double lengthM{};
};
/// @brief Why a chance that was taken came to nothing.
enum class Refusal : std::uint8_t {
    None,
    TooMany, ///< Branching::mostTips.
    NoWay,   ///< No surface to either side: Missed::closed.
    NoRoom,  ///< The memory for branches is used up.
};
std::string_view nameOf(Refusal refusal);

class Plant {
public:
    /// The most moves all side branches together make in one tick.
    static constexpr int sideMoves = 256;
    static constexpr std::size_t mostBranches = 2048;

    /// @param points The most points the main stem may have.
    explicit Plant(std::size_t points = 8192);
    Plant(Plant&&) = default; ///< Its tips share what they are judged by: not to be copied.
    Plant& operator=(Plant&&) = default;

    /// @brief As Growth::setRules; the side branches grow by them too.
    void setRules(const GrowthRules& rules);
    const GrowthRules& rules() const {
        return main_.rules();
    }
    /// @brief May change while it grows. What has grown stays; another spacing counts from where each tip is
    /// now.
    void setBranching(const Branching& branching);
    const Branching& branching() const {
        return branching_;
    }

    /// @brief What all of its tips prefer. May change while it grows: it counts from the next choices on.
    void setPreferences(const Preferences& preferences);
    const Preferences& preferences() const {
        return preferences_;
    }
    /// @brief From where the level is looked at: what shows (Appeal) follows from that.
    void setView(const View& view);
    /// @brief Count the length in every cell also while no tip asks for it, to show it.
    void watchCells(const Surfaces& surfaces, bool on);
    const Habitat& habitat() const {
        return *habitat_;
    }
    bool counting() const { ///< Whether habitat().cells holds all of it.
        return counted_;
    }

    /// @brief Begin anew. All branches and counts are gone. @return Whether there is a surface.
    bool plant(const Surfaces& surfaces, const SurfaceRef& at, Vec3 tangent);
    void clear();
    void pause();
    void resume();
    bool paused() const {
        return paused_;
    }
    /// @brief One tick for all of it.
    void tick(const Surfaces& surfaces);
    int update(const Surfaces& surfaces, double seconds);
    /// @brief One tick, also while paused, and paused after it if it was.
    void step(const Surfaces& surfaces);
    /// @brief On to where a branch next chooses. While there are only the main stem's moves to make, as
    /// Growth::stepToDecision; else whole ticks, and not more than some.
    void stepToDecision(const Surfaces& surfaces, BranchId id);

    /// @return The main stem: its goal, its turns, all there is to know about it. Its time passes with
    /// tick().
    Growth& main() {
        return main_;
    }
    const Growth& main() const {
        return main_;
    }

    std::size_t
    size() const { ///< How many branches there ever were, the main stem included; 0: none is planted.
        return branches_.size();
    }
    Branch branch(BranchId id) const;
    /// @return Its tip; null when it is done.
    const Growth* tip(BranchId id) const;
    /// @brief The line of a branch. A page's `first` is an index into these points.
    struct Line {
        std::span<const TrailPage> pages;
        std::span<const TrailPoint> points;
    };
    Line line(BranchId id) const;
    /// @return How far to the next chance to branch; negative: there is none to come.
    double untilChanceM(BranchId id) const;
    /// @return Side branches that are not done, the oldest first.
    std::span<const BranchId> open() const {
        return open_;
    }
    int growing() const; ///< How many tips grow, the main stem included.
    /// @return The length to draw a branch up to between two ticks, as Growth::shownM.
    double shownM(BranchId id, double share) const;
    double shareOfTick() const;

    struct Missed {
        Refusal why = Refusal::None;
        Closed closed{};
        BranchId on = none;
        double alongM{};
    };
    struct Count {
        std::uint64_t ticks{}, chances{}, taken{}, born{}; ///< Chances to branch; those that chance took.
        std::uint64_t tooMany{}, noWay{}, noRoom{};        ///< By Refusal.
        std::uint64_t behind{};                            ///< Ticks whose moves did not do for all.
    };
    const Count& count() const {
        return count_;
    }
    const Missed& missed() const { ///< The last of them.
        return missed_;
    }
    GrowthCost cost() const;         ///< Of all tips together.
    std::size_t points() const;      ///< Of all lines.
    std::size_t bytes() const;       ///< Held for lines and branches; not what habitat() holds.
    std::uint64_t planting() const { ///< Another number after every plant() and clear(): ids begin anew.
        return planting_;
    }

private:
    /// The chances along a branch.
    struct Buds {
        double fromM{};         ///< They are counted from here.
        std::uint32_t passed{}; ///< Since then.
        std::uint32_t count{};  ///< Of the branch.
        double next(double spacingM) const {
            return fromM + (passed + 1.) * spacingM;
        }
    };
    struct Record {
        Branch facts;
        Buds buds;
        std::uint32_t tip = none;                         ///< Into tips_; none: the main stem, or done.
        std::uint32_t point{}, points{}, page{}, pages{}; ///< Of the store, when done.
    };
    struct Tip {
        Growth growth;
        BranchId branch = none; ///< none: free.
    };
    /// Between two ticks, whatever takes memory or a look at everything: how well a new instance shows, and
    /// the cells; begin to count them, count anew what can not be right any more, or stop.
    void prepare(const Surfaces& surfaces);
    GrowthRules sideRules(std::uint64_t key) const;
    std::size_t rooms() const; ///< For side branches that may grow now.
    void takeTurns(const Surfaces& surfaces);
    /// The chances the last move of a branch came by.
    void bud(const Surfaces& surfaces, const Growth& growth, BranchId id);
    void sprout(const Surfaces& surfaces, const Growth& growth, BranchId id, std::uint32_t chance,
                double atM);
    void refuse(Refusal why, BranchId on, double alongM, Closed closed = Closed::Open);
    void sweep(); ///< Put away the tips that are done.
    void close(BranchId id, GrowthState state, Cause cause, Closed closed);

    std::shared_ptr<Growth::Workspace> work_;
    std::shared_ptr<Habitat> habitat_;
    Growth main_;
    Preferences preferences_{};
    bool watched_{}, counted_{},
        judged_{}; ///< Judged: appeal is ready for all that was there at `topology_`.
    std::uint64_t topology_{};
    Branching branching_{};
    bool paused_{};
    double waitingS_{};
    std::vector<Record> branches_;
    std::vector<Tip> tips_;       ///< Never moved: the company points into them.
    std::vector<BranchId> open_;  ///< Side branches that are not done, by age.
    std::vector<BranchId> turns_; ///< Those that grow in this tick.
    std::vector<const Growth*> company_;
    BranchId turn_ = none;           ///< Who begins, when the last tick had not enough moves for all.
    std::vector<TrailPoint> points_; ///< The lines of branches that are done, one after the other.
    std::vector<TrailPage> pages_;
    GrowthCost past_{}; ///< Of the tips that are done.
    Count count_{};
    Missed missed_{};
    std::uint64_t planting_{};
};
} // namespace prkos::rhizome
