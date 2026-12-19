/// @file
/// @brief Rock and rubble laid over the rooms where they meet the rock, so that a room looks set into
/// the ground instead of pasted over it.
/// @details The terrain is drawn first and the rooms over it. Where the outer face of a room, of its
/// floor slab or of one of its props lies against drawn rock, the earthworks add what makes the two
/// read as one piece of ground:
///
/// - **lips**: flakes of rock that overlap the outer part of the shell along that face, with a broken
///   inner edge. They never reach a room's inner face, a doorway or a window, and they lie over rock
///   on their outer side only;
/// - **heaps**: earth that rises against a wall or a prop trunk where it comes out of the rock's
///   surface, with a stone or two on it.
///
/// Both are terrain plates (lips like the rock around them, heaps as talus) in the terrain's world
/// units, painted by the terrain painter in the level's light and the look of the rock (TerrainLook).
/// Draw them after the rooms and before the characters. They are decoration: collision is not changed.
/// Rooms are drawn walkFrontM lower than their gameplay outline (prkos/geometry/perspective.hpp), and so
/// are the earthworks that belong to them. They stand a little in front of the rooms
/// (LevelTerrain::frontZ), so that they cast their shadows on them.
///
/// @code
///   auto rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
///                                     document.perspective);
///   islands.update(document, rock->ground);
///   std::shared_ptr<const prkos::Earthworks> works = prkos::buildEarthworks(*rock, islands);
///   earthLayer.show({works, &works->scene}, placement);   // the terrain's placement
///   // every frame: the rock, the rooms, and the rock in front of them
///   terrainLayer.prepare(camera, viewport);
///   earthLayer.prepare(camera, viewport);
///   painter.draw(scene, camera, viewport, look, false, {terrainLayer.quads(), earthLayer.quads()});
/// @endcode
///
/// buildEarthworks is pure and deterministic. It takes a few milliseconds for a level with a dozen
/// rooms; call it after an edit, never per frame.
#pragma once
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/levelTerrain.hpp"

#include <memory>

namespace prkos {
/// @brief The rock in front of the rooms of a level. Immutable.
struct Earthworks {
    /// Plates only (no body, collision or walk lines), in the terrain's world and projection.
    terrain::Description description;
    terrain::scene::Scene scene; ///< Lit like the terrain; what a prkos::paint::TerrainLayer paints.
    size_t lips{};               ///< Flakes laid over the edges of rooms.
    size_t boulders{};           ///< Heaps of earth and their stones, at the feet of walls and props.
};

/// @brief Lay rock over the rooms of a level where they meet its terrain.
/// @param rock The level's terrain as generated: its rock is where the earthworks may lie.
/// @param islands The level's generated rooms, published for that terrain.
/// @return Never null; without rooms in rock the description has no plates.
std::shared_ptr<const Earthworks> buildEarthworks(const LevelTerrain& rock,
                                                  const ConstructionIslands& islands);
} // namespace prkos
