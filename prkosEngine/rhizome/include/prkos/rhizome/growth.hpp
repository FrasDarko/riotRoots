/// @file
/// @brief One tip that grows over surfaces: where it is planted, how it chooses its way, when it stops and
/// why.
/// @details It lives on a clock of its own of fixed ticks, so that the same planting grows the same line
/// whatever the frame rate, and measures its way over the surface: rate times time is owed, moves pay it off.
/// Every so often (GrowthRules::decideH) it chooses a direction: a fan of candidates is ranked by how well
/// each goes on, follows what is built, nears the goal and wanders; the best two are tried as moves and the
/// better one is taken. What can not be grown on never wins, whatever its rank.
///
/// A tip that can not go on says why (state(), cause()) and owes nothing while it waits. It never jumps,
/// never lets go of the surface, and leaves everything behind it as it was.
///
/// With a goal it is held to coming nearer, over the surface. It keeps away from where it lately was, and
/// when it has grown a while without headway (withoutHeadwayM()) it tries three things in turn
/// (Recovery): it listens less to its own nature, then to nothing but the goal, then looks for another way
/// out. When none helps it stops for good (GrowthState::Dormant). Winding round a rib is not mistaken for
/// going round in circles: it is only judged after a whole turn, and by then a screw has come nearer.
///
/// It may have preferences: for surfaces that show (prkos/rhizome/appeal.hpp) and for places where little has
/// grown yet (prkos/rhizome/occupancy.hpp). They only shift which of the ways that lead on it takes. No
/// surface is closed by them, a goal is reached over whatever lies between, and with both at 0 nothing is
/// looked at and the line is the same to the bit.
///
/// Several tips of one plant take turns: prkos/rhizome/plant.hpp.
///
/// @code
///   Growth growth;                                    // takes its memory now, none later
///   growth.setRules({.heightM = 1.75, .seed = 37});
///   growth.plant(surfaces, pick.ref, direction);
///   growth.setGoal(surfaces, other);                  // or none: it grows freely
///   growth.update(surfaces, 1. / 60);                 // every frame; or tick() on a clock of the caller's
///   growth.state();                                   // Growing, Reached, Blocked, ...
///   growth.trail();                                   // to be drawn
///   growth.decision();                                // the last choice, with all it was made of
/// @endcode
#pragma once
#include "prkos/rhizome/appeal.hpp"
#include "prkos/rhizome/occupancy.hpp"
#include "prkos/rhizome/route.hpp"
#include "prkos/rhizome/trail.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <string_view>

namespace prkos::rhizome {
enum class GrowthState : std::uint8_t {
    Empty, ///< Nothing is planted.
    Growing,
    Paused,          ///< By hand. step() still makes single ticks.
    Blocked,         ///< No way on from here. A turn, a goal or a change of what touches it sets it going.
    NoRoute,         ///< Nothing leads to the goal. It is not searched for again until something changes.
    Reached,         ///< At the goal.
    Suspended,       ///< What it stands on is gone or has parted; it goes on when that is back.
    CapacityReached, ///< Its memory or its longest length is used up. Nothing of the line was given up for
                     ///< it.
    InvalidSurface,  ///< The surface is broken here; it stands where it last was sound.
    Dormant, ///< There is a way to the goal, but every Recovery failed to get it nearer. Another goal,
             ///< a turn, or a change that makes the way another one wakes it.
};
inline constexpr std::size_t growthStateCount = 10;
/// @brief Why it does not go on, more closely than its state.
enum class Cause : std::uint8_t {
    None,
    NoWayOn,   ///< Every way on is closed: Growth::closed().
    NoHeadway, ///< It moved without getting anywhere.
    NoRoute,
    NoRoom,     ///< The memory for its line is used up.
    LongEnough, ///< GrowthRules::longestH.
    OwnerGone,
    Parted,      ///< Two things its line passes between no longer touch.
    Regenerated, ///< What it stood on was built anew and is no longer the same there.
    Broken,
    TooDeep, ///< A side branch of an order that is no longer allowed (Branching::depth).
};
std::string_view nameOf(GrowthState state);
std::string_view nameOf(Cause cause);

/// @brief What a tip does that does not get nearer to its goal. Each comes once for a goal, in this order,
/// and stays until the next one or the goal.
enum class Recovery : std::uint8_t {
    None,
    Calmer,    ///< It wanders no more, and what else pulls it pulls less.
    Straight,  ///< Only the goal pulls.
    Elsewhere, ///< As before, by another way that does without the gate it did not get through.
};
inline constexpr int mostAttempts = 3;
std::string_view nameOf(Recovery recovery);

/// @brief What pulls a direction. The order is that of Candidate::factor and Decision::weight.
enum class Factor : std::uint8_t {
    Ahead,   ///< To go on as before.
    Axis,    ///< Along the rib or the wall.
    Edge,    ///< Along the nearest edge or corner, and near it.
    Climb,   ///< Up.
    Wrap,    ///< Round a rib, as a screw.
    Goal,    ///< Towards the next portal on the way to the goal.
    Organic, ///< To the side the wandering of its kind asks for.
};
inline constexpr std::size_t factorCount = 7;
std::string_view nameOf(Factor factor);

/// @brief How it grows. Lengths are shares of `heightM`; weights 0 to 1, where 0 switches a pull off.
struct GrowthRules {
    double heightM = 1.75; ///< The heroine's height: the measure of all lengths here.
    double rateH = .25;    ///< Per second.
    double tickS = .1;
    int substeps = 16;        ///< The most moves in one tick. What is owed beyond stays owed.
    double decideH = .04;     ///< So far apart it chooses its way.
    double turnDegPerH = 300; ///< The most it turns.
    int candidates = 7;       ///< 3 to mostCandidates, odd.

    double ahead = .40;
    double structure = .20; ///< Times the two below: how much what is built counts at all.
    double axis = 1, edge = .5;
    double climb = 0, wrap = 0;
    double goal = .25; ///< Counts only while there is a goal.
    double organic = .15;

    double wideTurnDeg = 20, wideH = 1.5; ///< The slow wandering: how far to either side, over what length.
    double fineTurnDeg = 6, fineH = .25;  ///< The quick one on top.
    double spiralH = 1.2;                 ///< How far along a rib one turn round it takes.
    int hand = 1;                         ///< 1: a right-handed screw, -1: a left-handed one.
    double edgeReachH = .6;               ///< Edges further away do not pull.
    bool innerOnly{};                     ///< Only corners it stands in pull, not edges it stands on.
    double fewerVisits = 0;               ///< How much a portal it lately went through puts it off, per time.
    double apart = 0; ///< Growing freely: how much it keeps from where it and its company lately were.

    double goalH = .03;     ///< So near over the surface is there.
    double longestH = 0;    ///< It stops at this length; 0: only for want of memory.
    std::uint64_t seed = 1; ///< Of the wandering.
    bool operator==(const GrowthRules&) const = default;
};
inline constexpr int mostCandidates = 15;

/// @brief What it prefers among surfaces that all lead on, 0 to 1 each. Apart from GrowthRules: no kind of
/// growth has preferences of its own.
struct Preferences {
    double wallAffinity{}; ///< For what shows: rear walls, parapets, frames, ribs.
    double saturation{};   ///< For what is not grown over yet.
    bool any() const {
        return wallAffinity > 0 || saturation > 0;
    }
    Preferences clamped() const {
        return {std::clamp(wallAffinity, 0., 1.), std::clamp(saturation, 0., 1.)};
    }
    bool operator==(const Preferences&) const = default;
};
/// @brief What Preferences are judged by, for all tips of a plant.
struct Habitat {
    Appeal appeal;
    Occupancy cells;
    bool counting{}; ///< What grows is added to `cells`.
};

/// @brief A direction that was considered.
struct Candidate {
    double turnRad{};                        ///< From the way it was going, to the left seen from outside.
    std::array<float, factorCount> factor{}; ///< 0 to 1; what each pull says to it.
    double score{};  ///< Their mean by weight, after what the trial found out, less `again`.
    float again{};   ///< What it loses because it leads along where the tip, or its company, lately was.
    bool tried{};    ///< Moved along in full, as a trial. Otherwise only ranked.
    TraceEnd end{};  ///< With `tried`.
    Closed closed{}; ///< With `tried`: what it ran into.
    float lengthM{};
    Vec3 to{}; ///< Where the trial ended, in the frame of its instance.
    // With Preferences; both shares are part of `score`.
    float worth{}, full{};      ///< How well it shows where this leads, and how full it is there: 0 to 1.
    double byWorth{}, byRoom{}; ///< What that adds to the score, and what it takes off.
    double base() const {
        return score - byWorth - byRoom;
    }
};
/// @brief How a direction was chosen.
enum class Choice : std::uint8_t {
    Fan,   ///< Among the candidates.
    Tight, ///< None of them led on: a sharper turn than it usually makes.
    Slide, ///< Along the border it had run into.
    Home,  ///< Straight to the goal, which is one move away.
    None,  ///< Nothing led on.
};
std::string_view nameOf(Choice choice);
struct Decision {
    std::uint64_t number{}; ///< From 1; 0: none was made yet.
    double alongM{};        ///< Where on the line.
    SurfaceRef at{};
    Vec3 where{}, normal{}, tangent{}; ///< In the frame of its instance, before the turn.
    std::array<Candidate, mostCandidates> candidates{};
    int count{};
    int chosen = -1; ///< With Choice::Fan.
    Choice choice = Choice::None;
    double turnRad{};
    std::array<float, factorCount>
        weight{};              ///< What counted here: 0 where a pull has nothing to pull towards.
    double distanceM = -1;     ///< To the goal; negative: there is none.
    std::uint32_t gate = none; ///< Aimed at.
    // With Preferences.
    Appeal::Of appeal{};       ///< What it stood on, and how well that shows.
    float full{};              ///< How full it is right there.
    double affinity{}, room{}; ///< How much either counted here; less while it seeks its way (Recovery).
    std::uint32_t exit = none; ///< Growing freely: a gate near by to something that shows better.
};
/// @brief A border it went over.
struct Passage {
    double alongM{};
    Instance instance{};        ///< It arrived on.
    std::uint32_t from{}, to{}; ///< Patches; `from` is of the instance it left.
    int portal = -1;            ///< Of the instance it left; -1: a contact between two.
};
/// @brief What it cost so far.
struct GrowthCost {
    std::uint64_t ticks{}, moves{}, decisions{};
    std::uint64_t ranked{}, tried{}; ///< Candidates.
    std::uint64_t passages{}, searches{};
    std::uint64_t unpaid{}; ///< Ticks that ended with something still owed.
    std::uint64_t pieces{}; ///< That all moves were made of, trials included.
};

class Growth {
public:
    struct Workspace;
    /// Others that grow beside it. It keeps from them as far as GrowthRules::apart says.
    using Company = std::span<const Growth* const>;

    /// @param points The most points its line may have. All memory is taken now.
    /// @param workspace Room for the moves it tries, shared by tips that take turns; null: its own.
    explicit Growth(std::size_t points = 8192, std::shared_ptr<Workspace> workspace = {});
    static std::shared_ptr<Workspace> makeWorkspace();

    /// @brief Rules may change while it grows; what has grown stays.
    void setRules(const GrowthRules& rules);
    const GrowthRules& rules() const {
        return rules_;
    }

    /// @brief What it prefers, and what that is judged by; without a habitat it prefers nothing. Counts from
    /// its next choice on; with a goal it then looks for its way anew.
    void setPreferences(const Preferences& preferences, std::shared_ptr<Habitat> habitat);
    const Preferences& preferences() const {
        return taste_;
    }

    /// @brief Begin anew at a place. The old line is gone.
    /// @param tangent Which way, in the instance's frame; where it says nothing along the surface, the way
    /// the surface runs is taken.
    /// @param straightM So far it goes that way before it first chooses.
    /// @return Whether there is a surface.
    bool plant(const Surfaces& surfaces, const SurfaceRef& at, Vec3 tangent, double straightM = 0);
    void clear();
    void pause();
    void resume();
    /// @brief Send it another way, as far as the surface allows.
    void turn(const Surfaces& surfaces, Vec3 tangent);
    void setGoal(const Surfaces& surfaces, const SurfaceRef& goal);
    void clearGoal();
    bool hasGoal() const {
        return aimed_;
    }

    /// @brief One tick of its clock. Does nothing while paused.
    void tick(const Surfaces& surfaces);
    /// @brief Let time pass. @return How many ticks that made.
    int update(const Surfaces& surfaces, double seconds);
    /// @brief One tick, also while paused, and paused after it if it was.
    void step(const Surfaces& surfaces);
    /// @brief On to where it next chooses, at whatever rate, in at most GrowthRules::substeps moves.
    void stepToDecision(const Surfaces& surfaces);
    /// @brief Moves without new time, as long as something is owed. @return What still is, metres.
    double payOff(const Surfaces& surfaces);
    /// @brief A move it made: from where, which way, and which part of its line that is.
    struct Stride {
        SurfaceRef from{};
        Vec3 tangent{};
        double fromM{}, toM{};
        bool crosses{}; ///< It went over a border.
    };
    /// @brief One tick in parts, for whoever lets several tips take turns: begin(), move() until it says no
    /// or the moves are used up, end(). tick() is these three.
    /// @return Whether it grows; if so, the length of a tick is owed.
    bool begin(const Surfaces& surfaces);
    /// @return Whether it may make another. stride() is the one it made; empty if it made none.
    bool move(const Surfaces& surfaces, Company company = {});
    void end(const Surfaces& surfaces);
    /// @brief A tick passes without it: what is shown of it stands still.
    void rest() {
        lastM_ = lengthM_;
    }
    const Stride& stride() const {
        return stride_;
    }
    /// @brief How much a move leads along where one of the company lately was: 0 to 1.
    /// @param origin What lies around it does not count: where both came from.
    /// @param withinH Further away does not count, in heights.
    double crowding(Company company, Instance instance, Vec3 to, Vec3 direction, Vec3 normal, Vec3 origin,
                    double withinH) const;

    /// @brief What its preferences say to a move from one place to another, as part of a score. Of that place
    /// what lies a cell or two ahead of it counts: what is close by both came from is the same for either
    /// side.
    double liking(const Surfaces& surfaces, const SurfaceRef& from, const SurfaceRef& to, Vec3 tangent) const;

    /// @brief What it stood on was built anew, as another instance: go on there if it is the same where the
    /// line lies, else wait (Cause::Regenerated). @pre Both are in `surfaces`.
    /// @return Whether it went over.
    bool rehome(const Surfaces& surfaces, Instance from, Instance to);

    GrowthState state() const {
        return state_;
    }
    Cause cause() const {
        return cause_;
    }
    Closed closed() const { ///< What the last way on ran into.
        return closed_;
    }
    const SurfaceRef& tip() const {
        return tip_;
    }
    Vec3 tangent() const {
        return tangent_;
    }
    double lengthM() const {
        return lengthM_;
    }
    double owedM() const {
        return owedM_;
    }
    /// @return The length to draw up to between two ticks, `share` of the way from the last but one to the
    /// last: along the line, so that it never cuts a corner.
    double shownM(double share) const;
    double shareOfTick() const {
        return rules_.tickS > 0 ? waitingS_ / rules_.tickS : 1;
    }
    const Trail& trail() const {
        return trail_;
    }
    const Decision& decision() const {
        return decision_;
    }
    /// @return The last passages, the newest at the back.
    std::span<const Passage> passages() const {
        return passages_;
    }
    const GrowthCost& cost() const {
        return cost_;
    }
    const Route& route() const {
        return route_;
    }
    /// @return What it is trying to get nearer to its goal again; with Dormant, what it tried last.
    Recovery recovery() const {
        return recovery_;
    }
    int attempts() const { ///< 0 to mostAttempts.
        return int(recovery_);
    }
    /// @return The gate it did not get through; its `gate` is none while it had no such trouble.
    const Route::Stop& trouble() const {
        return trouble_;
    }
    /// @return How much it has grown since it was last nearer to its goal than ever before. 0 without a goal.
    double withoutHeadwayM() const {
        return aimed_ ? lengthM_ - headwayAtM_ : 0;
    }
    double patienceM() const { ///< When withoutHeadwayM() comes to this it tries something else.
        return patienceM_;
    }

private:
    struct Pull {
        double weight{}, angle{};
    };
    /// An exit near by to something that shows better.
    struct Exit {
        std::uint32_t gate = none;
        Vec3 way{};    ///< Towards it, along the surface, of length 1.
        double much{}; ///< How much better it shows there, less the further it is.
    };
    /// Where the tip was, in the frame of what it stood on.
    struct Footprint {
        Instance instance{};
        Point3 at{}, normal{}, tangent{};
        float alongM{};
    };
    /// A place where the line passes from one instance to another.
    struct Seam {
        Instance a, b;
        std::uint32_t borderA{}, borderB{};
    };
    bool watch(const Surfaces& surfaces);
    void search(const Surfaces& surfaces);
    void findRoute(const Surfaces& surfaces, std::span<const Route::Stop> without = {});
    Exit exitNear(const Surfaces& surfaces, const Evaluation& here, double worth) const;
    /// The nearest edge, one that leads on.
    struct Across {
        Vec3 toward{}; ///< Of length 1, along the surface.
        double awayM{};
        double worth{}; ///< How well it shows what lies over it.
    };
    /// What it is like ahead of a place, half way to `reachM` and there on the whole.
    struct Prospect {
        double worth{}, full{}; ///< 0 where that is not asked for by a preference.
    };
    /// @param edge Null: it looks no further than the same patch goes.
    Prospect prospect(const Surfaces& surfaces, const SurfaceRef& from, const Evaluation& here, Vec3 way,
                      double reachM, const Across* edge) const;
    void afresh(); ///< All chances to get nearer to the goal again, from here.
    void spend(const Surfaces& surfaces, int moves);
    bool decide(const Surfaces& surfaces, Company company);
    bool accept(const Surfaces& surfaces, const Trace& move);
    bool usable(const Trace& move, double askedM) const;
    void take(const Trace& trial, double turnRad, Choice choice);
    bool arrived(const Surfaces& surfaces) const;
    double wandering() const;
    double visits(const Trace& move) const;
    void remember(const Trace& move);
    /// How much a move from here leads along where the tip was not just now, but lately: 0 to 1.
    double again(Vec3 to, Vec3 direction, Vec3 normal, double withinM) const;
    /// How much a move leads along one of them: 0 to 1. To cross a line is no harm, to go along it is, either
    /// way.
    static double along(const Footprint& was, Vec3 to, Vec3 direction, Vec3 normal, double withinM);
    /// The footprints of the company near a place, into the workspace.
    void meet(Company company, Vec3 at, double withinM);
    /// Begin the next Recovery. @return Whether there was one left that can do anything.
    bool recover(const Surfaces& surfaces, std::uint32_t gate);
    /// Look for a way that does without a gate. @return Whether there is one.
    bool findOther(const Surfaces& surfaces, std::uint32_t gate);
    /// Every attempt was made.
    void giveUp(const Surfaces& surfaces, GrowthState state, Cause cause);
    void halt(GrowthState state, Cause cause);
    void go();

    GrowthRules rules_{};
    Preferences taste_{};
    std::shared_ptr<Habitat> habitat_; ///< Null: it prefers nothing.
    bool reroute_{};                   ///< Its way was found by other preferences.
    std::array<double, mostCandidates> fan_{};
    GrowthState state_ = GrowthState::Empty, before_ = GrowthState::Growing;
    Cause cause_ = Cause::None;
    Closed closed_ = Closed::Open;
    SurfaceRef tip_{};
    Vec3 tangent_{};
    double lengthM_{}, lastM_{}, owedM_{}, untilM_{}, waitingS_{};
    double bend_{}; ///< How far it has turned from the course it wanders about.
    bool aimed_{};
    SurfaceRef goal_{};
    std::uint32_t gate_ = none, gatePatch_ = none;
    Route::Stop trouble_{}; ///< With Elsewhere: the gate its way does without.
    double bestM_{}; ///< The nearest it came to its goal, by Route::Step::costM; with Elsewhere, since that
                     ///< began.
    double headwayAtM_{};          ///< Its length then.
    double patienceM_{}, awayM_{}; ///< `awayM_`: how far the goal was when it was last looked at.
    Recovery recovery_ = Recovery::None;
    static constexpr std::size_t footprintsKept = 64;
    std::array<Footprint, footprintsKept> footprints_{}; ///< A ring.
    std::size_t footprint_{};                            ///< How many were ever set.
    int stale_{}, idle_{};
    double troddenM_{}; ///< With GrowthRules::apart: how far it lately grew along its own line.
    Vec3 origin_{};     ///< Where it was planted.
    std::uint64_t seen_{}, seenTopology_{}; ///< Surfaces::revision() and topology() it knows.
    Route route_;
    Trail trail_;
    Decision decision_{};
    GrowthCost cost_{};
    Stride stride_{};
    std::shared_ptr<Workspace> work_; ///< Holds nothing from one call to the next.
    int winner_ = -1;                 ///< Which of its trials the next move is, if the world has not changed.
    double winnerM_{};
    std::uint64_t winnerSeen_{};
    std::vector<Passage> passages_;
    std::vector<Seam> seams_;
};

/// @brief What a tip needs while it chooses and moves, and not in between.
struct Growth::Workspace {
    std::array<Trace, 3> trial{}; ///< The two that are compared, and any other.
    std::vector<TrailPoint> buffer;
    std::array<Footprint, 96> near{}; ///< Of the company.
    std::size_t nears{};
};
} // namespace prkos::rhizome
