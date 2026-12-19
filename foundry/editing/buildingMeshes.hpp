/// @file
/// @brief The buildings of a level in depth, in the two groups the editor draws: in front of the rock, and
/// behind it.
/// @code
///   const auto meshes = foundry::buildingMeshes(session.buildings(), document.buildingStyle, view);
///   // draw meshes.hidden, the rock, meshes.front
/// @endcode
#pragma once
#include "prkos/procgen/buildings/extrusion.hpp"

#include <span>

namespace foundry {
struct BuildingMeshes {
    /// Those that cut the terrain or stand on one that does (prkos::buildings::drawnInFront).
    prkos::buildings::Mesh front;
    /// Tunnels that leave the terrain whole and platforms on their own.
    prkos::buildings::Mesh hidden;
};
/// @return The meshes. Pure.
BuildingMeshes buildingMeshes(std::span<const prkos::buildings::Building> buildings,
                              const prkos::buildings::Style& style, const prkos::Perspective& view);
} // namespace foundry
