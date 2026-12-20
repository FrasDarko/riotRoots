/// @file
/// @brief Test levels made to what a character can do: gaps, slopes, shafts and tunnels in shares of its own
/// measures, laid out zone after zone.
/// @details `generate` takes a measured movement profile (prkos/motion/profile) and the zones wanted and
/// returns what a designer would have drawn: a ground line for the rock, rooms, tunnels, platforms and
/// openings. `prkos::playgroundLevel` (prkos/level/playgroundLevel.hpp) makes a level of it, an ordinary one
/// that needs no profile afterwards.
///
/// Every edge a test is measured from is the end of a slab, the face of a room or the floor of a tunnel,
/// which are cast where they are drawn: the faces do not swell, and a roof that is jumped from or to has a
/// slab from face to face, where the corners of a roof are otherwise rounded away. The rock's surface strays
/// from the drawn line by up to 0.7 m. So the rock lies under the slabs and behind them, and is walked on
/// itself only where a test is about rock (a stretch of the Terrain zone, the floor of a cave).
///
/// How a zone is laid out. The walkway runs from left to right; each zone starts and ends on it at height 0.
/// First come the places of taking off and landing, then what carries them:
/// - a gap is `ratio * JD` between two edges at one height, `ratio * reach(dy)` where they differ, measured
///   along from edge to edge; `reach` is read between measured heights and never beyond them;
/// - before a gap there is room to run up, `max(2 H, 1.5 AD + W)`, after it room to land,
///   `max(3 W, BD + W)`, both where the next gap follows;
/// - under a gap lies a pit no deeper than she gets out of by three quarters of her best jump, at most 2 H:
///   a missed jump costs a climb, on either side, and no test is cut off by it.
/// What the profile cannot give is left out and said in `Playground::notes`; nothing is made up for it.
///
/// @code
///   const auto her = prkos::profile::load("batter.json");
///   prkos::playground::Options options;
///   options.zones = {prkos::playground::Zone::TwoBuildings};
///   const auto made = prkos::playground::generate(her, options);
///   for (const auto& test : made.tests) { /* from its edge to the other: test.gapM, test.riseM */ }
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/motion/profile/movementProfile.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::playground {

/// @brief A part of a playground, made on its own or with others, in this order.
enum class Zone { Terrain, Canyons, Caves, Tunnels, SingleBuilding, TwoBuildings, Bridges, Platforms };
struct ZoneInfo {
    Zone zone;
    std::string_view name; ///< "Two Buildings"
    std::string_view hint; ///< What it tries, in one sentence.
};
std::span<const ZoneInfo> zones();
std::string_view nameOf(Zone zone);

/// @brief The shares of a measure that a growing series of tests goes through: not the odds of success.
struct Ratios {
    double from = .3, to = 1.1, step = .1;
    /// @return The shares, from the first to the last; empty for a range that is not valid.
    std::vector<double> samples() const;
    /// @return At most `most` of them, the first and the last among them.
    std::vector<double> few(std::size_t most) const;
    bool operator==(const Ratios&) const = default;
};
/// A range with more samples than this is refused.
inline constexpr std::size_t mostSamples = 16;
/// The share used where a test is about something else than how far: well within reach.
inline constexpr double usualRatio = .65;

struct Options {
    std::set<Zone> zones{}; ///< At least one.
    Ratios ratios{};        ///< For the growing gaps of Platforms, and a few of them for Bridges.
    std::uint32_t seed = 12345;
    /// Supports, windows and a palette by seed. Changes nothing that is walked on or run into.
    bool visuals = true;
    bool operator==(const Options&) const = default;
};
/// @return Why these options give no playground, in a few words; empty when they do.
std::string problemOf(const Options& options);

/// @brief One thing to try: from an edge to another one.
struct Test {
    Zone zone{};
    std::string name;           ///< "65 % of JD"
    profile::Measure measure{}; ///< What the gap is a share of.
    double ratio = 0;           ///< The share.
    WorldPoint from{}, to{};    ///< Where she takes off and where she lands, metres, y down.
    double gapM = 0;            ///< Along, between the two.
    double riseM = 0;           ///< How much higher the landing is.
    double landingM = 0;        ///< How long the landing is.
};
/// @brief Where a zone lies, what it holds included.
struct Area {
    Zone zone{};
    Bounds bounds{};
};
/// @brief A playground as drawn parts, metres, y down, with the walkway from (0, 0) to the right.
struct Playground {
    /// The ground lines of the rock: the one under everything first, then the tops of caves.
    std::vector<Path> ground;
    double groundY = 0;  ///< Below every pit.
    double passageM = 0; ///< How high the passages of caves are; 0 without one.
    std::vector<buildings::Room> rooms;
    std::vector<buildings::Tunnel> tunnels;
    std::vector<buildings::Platform> platforms;
    std::vector<buildings::Opening> openings;
    buildings::Style style{};
    // ---- for whoever tries or checks it; no level keeps them
    std::vector<Test> tests;
    std::vector<Area> areas; ///< From left to right, not overlapping.
    /// What was left out and why: "Two Buildings: no wall jump, the profile has no WJD".
    std::vector<std::string> notes;
};

/// @brief Lay out a playground. Pure: the same profile and options give the same one, bit for bit; a zone has
/// the same measures whichever zones come before it.
/// @throws std::invalid_argument for options with a problem (`problemOf`) or an invalid profile.
Playground generate(const profile::MovementProfile& her, const Options& options);

/// @brief How many platforms fit into a length, with a gap between each two.
struct Fit {
    int platforms = 0;
    double restM = 0; ///< What is left, for the ends.
};
/// @return `floor((length + gap) / (platform + gap))` platforms; none for lengths that are not positive.
Fit fit(double lengthM, double platformM, double gapM);

} // namespace prkos::playground
