/// @file
/// @brief A level's buildings cast in its rock, the same in every program that loads the level.
/// @details The level keeps only the buildings' authored parts (LevelDocument::buildingRooms, tunnels,
/// platforms, openings and style). Casting them needs what they meet outside: the ground lines (the terrain's
/// curves, then the lines the designer drew) where entrances are proposed and tunnels open, and the rock
/// (LevelTerrain::solid) that supports anchor in and that the buildings are set into. Foundry and the game
/// both cast through here, so a level plays as it was edited.
///
/// @code
///   const auto terrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
///                                               document.perspective, document.contentBounds());
///   const auto built = prkos::castBuildings(document, terrain);   // prkos::buildings::generate(...)
///   const prkos::BuiltGround ground(terrain->ground, built, document.authored.paths);
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <memory>
#include <vector>

namespace prkos {
/// @return The lines a level's buildings meet outside: the terrain's curves, then the drawn paths.
std::vector<Path> buildingGround(const LevelDocument& document);

/// @brief Cast a level's buildings in its rock (prkos::buildings::generate).
/// @param terrain The level's generated terrain, or null: no rock. Kept alive by the cast's rock test.
/// @param around What an editor keeps between casts (previous buildings, draft, rock revision); its `rock`
/// is set from `terrain`.
std::vector<buildings::Building> castBuildings(const LevelDocument& document,
                                               std::shared_ptr<const LevelTerrain> terrain,
                                               buildings::Surroundings around = {});
} // namespace prkos
