/// @file
/// @brief The buildings of a level as a scene to grow over.
/// @code
///   const auto scene = atlas::rhizome::levelScene(document, terrain);  // some tenths of a second: on a
///   worker
/// @endcode
#pragma once
#include "atlas/rhizome/scene.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"

namespace atlas::rhizome {
/// @brief One building of a level with its platforms, its rooms and its tunnels, called after its first room.
/// @param name What to call it when it has none.
NamedShape described(const prkos::buildings::Building& building, const prkos::LevelDocument& document,
                     std::string name = "building");
/// @param level What to call it. @return A thing for every building, called after its first room.
std::shared_ptr<Scene> levelScene(const prkos::LevelDocument& document,
                                  const std::shared_ptr<const prkos::LevelTerrain>& terrain,
                                  std::string level);
} // namespace atlas::rhizome
