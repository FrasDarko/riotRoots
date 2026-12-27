/// @file
/// @brief A level's rooms as the enemies know them: the spaces they live in and do not leave.
/// @details A room is what lies between its walls, its floor and the deck above it. A tunnel is one too when
/// the level says how many live in it (`prkos::buildings::Tunnel::inhabitants`); it reaches to the rooms it
/// joins. Any other tunnel is outside.
///
/// @code
///   enemies::Enemies foes(arena.arena(), enemies::levelRooms(document.buildingRooms,
///   document.buildingTunnels,
///                                                            document.buildingStyle, arena.originM()));
/// @endcode
#pragma once
#include "enemies/enemies.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <span>
#include <vector>

namespace seedAndSprocket::enemies {
/// @param originM Where the arena's unit (0, 0) lies in the level.
/// @return The rooms in their order, then the tunnels that have a number.
std::vector<Room> levelRooms(std::span<const prkos::buildings::Room> rooms,
                             std::span<const prkos::buildings::Tunnel> tunnels,
                             const prkos::buildings::Style& style, prkos::WorldPoint originM);
} // namespace seedAndSprocket::enemies
