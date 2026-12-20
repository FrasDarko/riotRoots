/// @file
/// @brief A level's buildings cast in its rock, the same in every program that loads the level.
/// @details The level keeps only the buildings' authored parts (LevelDocument::buildingRooms, tunnels,
/// platforms, openings and style). Casting them needs what they meet outside: the ground characters walk on
/// (every walking line the terrain was generated with, then the lines the designer drew) where entrances are
/// proposed and tunnels open, and the rock (LevelTerrain::solid) that supports anchor in and that the
/// buildings are set into. The terrain's curves are not that ground: the rock's top strays from a curve, and
/// the flat ground, the benches and the steps of a cliff have none. Foundry and the game both cast through
/// here, so a level plays as it was edited.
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
/// @return The lines a level's buildings meet outside: the terrain's walking lines (LevelTerrain::ground),
/// then the drawn paths.
/// @param terrain The level's terrain in full detail (a preview has no walking lines), or null: none.
std::vector<Path> buildingGround(const LevelDocument& document, const LevelTerrain* terrain);

/// @return The rock a level's buildings stand in, as they ask for it: what is solid in the gameplay plane
/// (LevelTerrain::solid), and the rock behind it at a depth, such as the back of a cave.
/// @param terrain Kept alive by the functions returned; null: no rock.
buildings::Surroundings rockAround(std::shared_ptr<const LevelTerrain> terrain);

/// @brief Cast a level's buildings in its rock (prkos::buildings::generate).
/// @param terrain The level's terrain in full detail, or null: neither its ground nor its rock. Kept alive by
/// the cast's rock test.
/// @param around What an editor keeps between casts (previous buildings, draft, rock revision); its rock
/// is set from `terrain` (rockAround()).
std::vector<buildings::Building> castBuildings(const LevelDocument& document,
                                               std::shared_ptr<const LevelTerrain> terrain,
                                               buildings::Surroundings around = {});
} // namespace prkos
