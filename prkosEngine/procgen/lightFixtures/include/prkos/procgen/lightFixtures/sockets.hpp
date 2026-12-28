/// @file
/// @brief Places of a cast lamp that other systems can hold on to: where an effect would sit, where a cable
/// would come in (PowerPort). Data only, worked out when asked for: no lamp keeps them, nothing is drawn or
/// updated for them, and a lamp burns without them.
/// @details A place is named by the identifiers of what it lies on, never by an index, so that a name means
/// the same place after mounts changed their order or a balloon was added. A name that is not there any more
/// is gone: who held on to it has to be told or to choose again.
///
/// | Socket | Its key |
/// | --- | --- |
/// | where a mount's branches leave the wall | `mount/m1` |
/// | where a branch forks | `junction/m1>c1+c2`: the mount and the contacts beyond the fork |
/// | where branches of two mounts meet | `junction/m1>c1&m2>c3`: both branches, `#2` for their second meeting
/// | | where a branch holds glass | `contact/c1` |
///
/// @code
///   using namespace prkos::lightFixtures;
///   for (const auto& socket : socketsOf(lamp, cast)) { /* socket.key, socket.at, socket.depthM */ }
///   if (const auto port = powerPortOf(lamp, cast, built, room); port && port->resolved) {
///       // port->hostLocalM: in the wall of `port->host`, behind the mount `port->mount`
///   }
/// @endcode
#pragma once
#include "prkos/procgen/lightFixtures/casting.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace prkos::lightFixtures {
struct Socket {
    enum class Kind : std::uint8_t { Mount, Junction, Contact };
    Kind kind{};
    std::string key;    ///< Unique in its lamp.
    WorldPoint at;      ///< In the level's plane.
    double depthM{};    ///< Behind the building's front, and so behind the characters.
    WorldPoint normal;  ///< Unit: out of the wall, out of the glass, or across the branch.
    WorldPoint tangent; ///< Unit: along the wall, along the glass, or the way the branch grows.
};
/// @return The sockets of a lamp but its supply, tree by tree; none of one that is not cast.
/// @pre `cast` was derived from `lamp`.
std::vector<Socket> socketsOf(const Lamp& lamp, const CastLamp& cast);

/// @brief Where a lamp takes its power in: always an input, and none is connected yet, so that every lamp
/// burns by itself (LampLight::burning()). It belongs to one mount, the lamp's `supply`, whatever holds the
/// lamp besides.
struct PowerPort {
    std::string id; ///< The lamp's identifier and `/power_input`.
    Id lamp, mount;
    Id host;        ///< The room whose side it lies behind.
    Side surface{}; ///< That side.
    /// In the solid of the wall, from the upper left corner of the room's rectangle: it stays when the room
    /// moves.
    WorldPoint hostLocalM;
    WorldPoint intoSolid; ///< Unit, away from the room.
    WorldPoint tangent;   ///< Unit, along the wall.
    double depthM{};      ///< Behind the building's front.
    double wallM{};       ///< How thick the wall is there, as far as it was looked for.
    /// The wall is thick enough to hide it and no opening is there. If not, a cable has no place yet.
    bool resolved{};
};
/// @return The input of a lamp behind its supply mount; none when that mount does not stand on a wall.
/// @param room The lamp's room.
std::optional<PowerPort> powerPortOf(const Lamp& lamp, const CastLamp& cast,
                                     std::span<const buildings::Building> built, const buildings::Room& room);
} // namespace prkos::lightFixtures
