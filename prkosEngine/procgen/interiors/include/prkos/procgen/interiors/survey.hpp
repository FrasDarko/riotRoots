/// @file
/// @brief The inside of finished buildings, measured: what each room and tunnel is, and where something can
/// hang, stand or shine in it.
/// @details Everything that furnishes a building works on what was cast (prkos::buildings::generate), not on
/// what was drawn: ceilings are round, platforms cross rooms, floors have hatches. survey() measures it once
/// for all of them, as plain lists of places. A run of places goes along one thing (`Along`): the ceiling of
/// a room, the underside of one platform, a floor, a shaft's axis, the roof over one roof window.
///
/// @code
///   const auto built = prkos::castBuildings(document, terrain);
///   const auto spaces = prkos::interiors::survey({.rooms = document.buildingRooms,
///                                                 .tunnels = document.buildingTunnels,
///                                                 .style = document.buildingStyle,
///                                                 .built = built,
///                                                 .rock = rock});
///   for (const auto& spot : spaces.front().runs.front().spots) { /* spot.at, spot.clearM */ }
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace prkos::interiors {
/// @brief What a room is for. A tunnel is a passage.
enum class Use : std::uint8_t {
    Room,       ///< Nothing in particular.
    Passage,    ///< One goes through it: low and long. Told from its shape.
    Greenhouse, ///< Plants stand under its roof windows. Told from a roof window that is open to the sky.
    PowerPlant, ///< Machines stand in it. Only the designer can say so (RoomUse).
};
/// @brief The use a designer gave a room, instead of the one its shape tells.
struct RoomUse {
    Id room;
    Use use{};
    bool operator==(const RoomUse&) const = default;
};

/// @brief What a run of places goes along.
enum class Along : std::uint8_t {
    Ceiling,  ///< A room's ceiling or a tunnel's: places on its underside, the free space below them.
    Platform, ///< One platform in a room: places on its underside.
    Floor,    ///< The floor: places on it, the free space above them. Not on platforms.
    Shaft,    ///< The axis of a tunnel's steep part.
    Roof,     ///< The outside of a roof over one roof window, the free space above it.
};
/// @brief One place of a run.
struct Spot {
    WorldPoint at{};
    double alongM{}; ///< How far along the run it lies; two neighbours lie stepM apart or, over a
                     ///< hatch or a wall, further.
    double clearM{}; ///< How much is free from here into the space (up from a floor or a roof, else down).
    bool operator==(const Spot&) const = default;
};
struct Run {
    Along along{};
    std::vector<Spot> spots; ///< In order; never empty.
    bool operator==(const Run&) const = default;
};
/// @brief An open way out of a space: a doorway or a hatch.
struct Way {
    std::size_t number{}; ///< The same in both spaces it joins, and no other's.
    Bounds box{};         ///< The opening in the structure.
    bool upright{};       ///< One walks through it; otherwise one climbs or falls through.
    bool operator==(const Way&) const = default;
};
/// @brief One room or one tunnel.
struct Space {
    Id id;
    Use use{};
    bool tunnel{};
    bool buried{};                ///< Most of it lies under the ground (underGround()).
    bool windowed{};              ///< It has an open window, in its rear wall or in its roof.
    Bounds bounds{};              ///< As drawn; a tunnel's, round its line.
    double backM{};               ///< How far behind the plane characters move in its rear wall stands.
    std::vector<Bounds> panels{}; ///< What takes up the rear wall: its windows and vents.
    std::vector<Run> runs{};
    std::vector<Way> ways{};
    bool operator==(const Space&) const = default;
};

/// @brief What survey() measures: a level's buildings, as drawn and as cast.
struct Site {
    std::span<const buildings::Room> rooms{};
    std::span<const buildings::Tunnel> tunnels{};
    const buildings::Style& style;
    std::span<const buildings::Building> built{};
    std::function<bool(WorldPoint)> rock{}; ///< As Surroundings::rock; none: no rock.
    Perspective view{};
    std::span<const RoomUse> uses{}; ///< A room that is not there is passed over.
};
/// Two neighbouring places of a run lie this far apart, metres.
inline constexpr double stepM = .25;

/// @return Whether a room lies under the ground: most of it is where there is rock.
bool underGround(const std::function<bool(WorldPoint)>& rock, const Bounds& room);
/// @return Every room, then every tunnel, in document order. Pure: the same buildings, the same places.
std::vector<Space> survey(const Site& site);
} // namespace prkos::interiors
