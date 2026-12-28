/// @file
/// @brief The plan of a lamp in its own plane: where its glass balloons hang and how the branches that hold
/// them grow out of their mounts, round every balloon that is not theirs.
/// @details Pure mathematics in the lamp's own unit, with the origin at the upper left of its frame, x to the
/// right and y down; what a unit is in metres and what the frame is cut out of is the caller's
/// (prkos/procgen/lightFixtures/casting.hpp). Every balloon is made by the same steps, whatever holds it:
///
/// 1. The balloon hangs between the points its mounts aim at. Its outline is the support function of its
///    contacts, smoothed all round, plus a radius: two contacts far apart make it long, three or more wide.
/// 2. Balloons that come too near to each other move apart; if that is not enough, all shrink alike.
/// 3. From each mount a tree grows to all contacts it holds, forking in two again and again.
/// 4. A branch that would pass over glass takes the shortest way round it.
/// 5. Where branches of two mounts cross, both get the same point.
///
/// The numbers of the shape run from 0 to 100, as a designer's sliders do. The random numbers are drawn in a
/// fixed order: the same input gives the same lamp.
///
/// @code
///   using namespace prkos::lightFixtures;
///   PlanInput input{.seed = 8245,
///                   .mounts = {{{0, 150}, {1, 0}}, {{220, 0}, {0, 1}}},      // the left wall, the ceiling
///                   .balloons = {{{{0, {}}, {1, {}}}}}};                      // one balloon held by both
///   const LampPlan plan = planLamp(input);
///   for (const auto& branch : plan.branches) { /* branch.points, branch.radii */ }
///   if (!plan.problems.empty()) { /* there is no room for it */ }
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace prkos::lightFixtures {
/// Points of a balloon's outline.
inline constexpr std::size_t rimPoints = 144;
/// The most mounts, balloons and contacts of one balloon a lamp has.
inline constexpr std::size_t mostMounts = 4, mostBalloons = 10, mostContacts = 6;

/// The middle line of a branch keeps this far from glass it does not hold and from what is blocked, units.
inline constexpr double clearWay = 7.6;

/// @brief How a lamp is shaped, each from 0 to 100.
struct Shape {
    double size = 80; ///< The radius of the glass round its contacts.
    double shape =
        76; ///< How far the contacts reach towards the mounts, and so how long or wide the glass is.
    double variation = 64; ///< How unlike one another balloons and contacts are.
    double length = 20;    ///< How far from the mounts the lamp hangs.
    double spread = 62;    ///< How far apart the contacts of one mount lie on a balloon.
    double bend = 55;      ///< How far the branches swing out.
    double forkAt = 43;    ///< How far along to the nearest contact a branch forks.
    double thick = 10;     ///< How thick the branches are.
    double wrap = 49;      ///< How far the end of a branch spreads along the glass.
    double gravity = 31;   ///< How much lower than its mounts aim the lamp hangs.
    /// @return Whether every number lies from 0 to 100.
    bool valid() const;
    bool operator==(const Shape&) const = default;
};
/// @brief Where a tree of branches starts.
struct PlanMount {
    WorldPoint foot;   ///< On the edge of the frame or inside it.
    WorldPoint inward; ///< The way it grows out: into the free space, unit.
    double hidden{};   ///< How much of that way nobody sees: the lamp hangs so much further from it.
};
/// @brief Where a balloon is held.
struct PlanContact {
    std::size_t mount{}; ///< Which mount holds it.
    WorldPoint move{};   ///< Moved by the designer from where it would lie.
};
struct PlanBalloon {
    std::vector<PlanContact> contacts; ///< 1 to mostContacts.
};
/// @brief Everything a plan is made of.
struct PlanInput {
    double width = 360, height = 260; ///< The frame no glass leaves.
    std::uint32_t seed{};
    Shape shape{};
    std::vector<PlanMount> mounts{};     ///< 1 to mostMounts.
    std::vector<PlanBalloon> balloons{}; ///< 1 to mostBalloons.
    /// The longest a balloon may be; a longer one is made smaller as a whole.
    double longestGlass = std::numeric_limits<double>::infinity();
    /// A balloon that has to be made smaller than this to find room cannot be used.
    double leastGlass = 0;
    /// How much wider than itself a branch starts at its mount; 0: as it goes on.
    double flare = 10;
    /// Convex pieces of what neither glass nor branches may touch: platforms, the corners of a round room.
    std::vector<Ring> blocked{};
};

/// @brief A contact on the glass.
struct GlassContact {
    std::size_t mount{};
    std::size_t index{}; ///< Which point of the rim it is.
    WorldPoint point, normal;
};
/// @brief A balloon in the plane: a convex outline.
struct Glass {
    WorldPoint center;
    double radius{}; ///< What its outline was drawn round its contacts with.
    std::array<WorldPoint, rimPoints> rim{};
    std::vector<GlassContact> contacts;
};
/// @brief A piece of a tree between a mount or a fork and a fork or a contact.
struct Branch {
    std::size_t mount{};
    std::optional<std::size_t> tip; ///< The contact it ends at, counted through all balloons; none: a fork.
    bool rerouted{};                ///< It goes round glass that lay in its way.
    bool root{};                    ///< It starts at the mount.
    std::vector<WorldPoint> points; ///< At least two.
    std::vector<double> radii;      ///< Half its width at each point.
    /// The way it would have gone, of a rerouted one: for diagnosis only.
    std::vector<WorldPoint> straight{};
};
/// @brief The end of a branch spread along the rim of the glass it holds.
struct Seat {
    std::size_t tip{};
    std::vector<WorldPoint> points;
    std::vector<double> radii;
};
/// @brief Why a plan cannot be used.
struct PlanProblem {
    enum class Kind : std::uint8_t {
        GlassOverlaps, ///< Balloons are nearer to each other or to what is blocked than they may be.
        GlassTooSmall, ///< To find room for all balloons this one became smaller than it may be.
        NoWay,         ///< A branch finds no way to its contact that keeps clear of the glass.
        TouchesGlass,  ///< A branch as thick as it is touches glass it does not hold.
    };
    Kind kind{};
    std::size_t mount{};                ///< Of the branch.
    std::optional<std::size_t> tip{};   ///< Of the branch, if it has one.
    std::optional<std::size_t> glass{}; ///< Which balloon it is about.
    bool operator==(const PlanProblem&) const = default;
};
/// @brief Where branches of two mounts meet; they have a point there in common.
struct Crossing {
    WorldPoint at;
    std::size_t a{}, b{}; ///< The branches.
    WorldPoint across;    ///< Unit, across `a`.
};
struct LampPlan {
    std::vector<Glass> glass;
    std::vector<Branch> branches;      ///< Tree by tree, each from its mount outwards.
    std::vector<Seat> seats;           ///< Two for every contact, one along either way of the rim.
    std::vector<Crossing> crossings;   ///< Where branches of different mounts meet, from left to right.
    std::vector<PlanProblem> problems; ///< Empty: it can be built.
};
/// @return The plan of a lamp. Pure; takes a few milliseconds, some tens for ten balloons in a tight place.
/// @pre One to mostMounts mounts, one to mostBalloons balloons, each with one to mostContacts contacts whose
/// mount exists; the shape is valid.
LampPlan planLamp(const PlanInput& input);
} // namespace prkos::lightFixtures
