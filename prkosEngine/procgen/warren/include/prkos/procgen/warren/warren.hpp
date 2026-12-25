/// @file
/// @brief A warren: a chain of buildings over a canyon and a second one buried under it, their rooms grown
/// one from another instead of laid on a grid, with platforms placed by what a character can jump.
/// @details `generate` takes a measured movement profile (prkos/motion/profile) and a seed and returns what a
/// designer would have drawn: the ground line, rooms with their windows, openings, tunnels, platforms and
/// lamps. `prkos::warrenLevel` (prkos/level/warrenLevel.hpp) makes an ordinary level of it.
///
/// How it is made, in this order:
/// 1. **Growth.** A house starts with its entrance. Each further room is tried in several sizes and places
///    against a room already there and joined to it in one of four ways (`JointKind`): beside it through a
///    door, its floor rarely at the same height; over or under it through a hatch; across its corner, the two
///    sharing one L-shaped space; or apart from it, at the end of a slanting ramp. Sizes follow a rhythm,
///    small rooms before large ones. Of the places that fit, the one is taken that touches the most rooms and
///    lines up with the fewest. A side that ends just short of another room grows up to it, so the house
///    stays a mosaic of shared walls.
/// 2. **Routes.** The first and the last room of a house are at least `Options::routeRooms` rooms apart. The
///    houses above are joined by bridges and by tunnels through hills. Under them others are dug, each
///    reached by a tunnel from the house over it and joined to the next one under the canyon.
/// 3. **Platforms.** Whatever opens higher than a jump over a room's floor is reached by platforms laid from
///    it down to the floor, each step within a share of the measured reach; large rooms get more, for a
///    choice of ways.
/// 4. **Ground.** The rock's line follows from the houses: under their floors, over what is buried, down into
///    the canyon under a bridge and over a tunnel.
///
/// @code
///   const auto her = prkos::profile::load("batter.json");
///   const auto made = prkos::warren::generate(her, {.seed = 7});
///   made.houses.size();                      // both chains
///   for (const auto& hop : made.hops) { }    // every jump its platforms and openings ask for
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/motion/profile/movementProfile.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace prkos::warren {

struct Options {
    std::uint32_t seed = 1;
    int houses = 6;                       ///< In the chain above the ground, 1 to 8; one is dug under each.
    int fewestRooms = 22, mostRooms = 38; ///< Of a house; the buried ones keep to the lower half.
    int routeRooms = 12;                  ///< The fewest rooms between a house's two ends, both counted.
    WorldPoint start{24, 0};              ///< Where the middle house's hall has its floor: the level's start.
    bool operator==(const Options&) const = default;
};
/// @return Why these options give no warren, in a few words; empty when they do.
std::string problemOf(const Options& options);

/// @brief How a room is joined to the one it grew from.
enum class JointKind {
    Door,   ///< Side by side, a passage through the partition.
    Hatch,  ///< One over the other, a hatch through the deck.
    Corner, ///< Across a corner: the two overlap and share one space.
    Ramp,   ///< Apart, a slanting tunnel between them.
};
struct Joint {
    JointKind kind{};
    std::size_t a = 0, b = 0; ///< Into Warren::rooms: the one on the left or above first.
};
/// @brief One jump that a way through asks for.
struct Hop {
    WorldPoint from, to;   ///< Where she takes off and where she lands.
    bool hatch = false;    ///< Up through a hatch, from under it onto either lip.
    double halfWidthM = 0; ///< Of the hatch.
};
struct Lamp {
    WorldPoint at;
    double widthM = 1, strength = 1, reachM = 4;
};
struct House {
    std::string name;
    std::size_t first = 0, count = 0; ///< Its rooms in Warren::rooms.
    std::size_t entrance = 0, exit = 0;
    bool buried = false;
    Bounds bounds{};
};
/// @brief A warren as drawn parts, metres, y down.
struct Warren {
    Path ground{};
    double groundY = 0; ///< Below everything.
    std::vector<buildings::Room> rooms;
    std::vector<buildings::Tunnel> tunnels;
    std::vector<buildings::Platform> platforms;
    std::vector<buildings::Opening> openings;
    buildings::Style style{};
    std::vector<Lamp> lamps;
    // ---- for whoever tries or checks it; no level keeps them
    std::vector<House> houses;
    std::vector<Joint> joints; ///< Between rooms of one house.
    std::vector<Hop> hops;
    /// What was left out and why.
    std::vector<std::string> notes;
};

/// @brief Grow a warren. Pure: the same profile and options give the same one, bit for bit.
/// @throws std::invalid_argument for options with a problem (`problemOf`), an invalid profile or one whose
/// jump is no higher than the character needs to walk under a platform, and
/// std::runtime_error when no arrangement was found for a house (another seed gives one).
Warren generate(const profile::MovementProfile& her, const Options& options);

} // namespace prkos::warren
