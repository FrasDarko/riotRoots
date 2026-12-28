/// @file
/// @brief Turn a level's buildings into what the renderer draws of them: their triangles in front of the
/// rock and behind it, what they take of the rock, and what they leave on it where they meet.
/// @details Everything is made once, when the level loads, from the buildings as they were cast
/// (prkos::castBuildings); a frame only hands it on (BuildingScene::show). A game uses it as it is. An
/// editor, which makes the parts again one by one while the designer drags, uses the same functions below it
/// (prkos::buildings::extrudeLayers, prkos::buildings::cutField, prkos::terrainContact::build) and
/// settlingOn().
///
/// @code
///   const auto built = prkos::castBuildings(document, terrain);
///   const prkos::BuiltGround ground(terrain->ground, built);
///   const auto buildings = prkos::paint::prepareBuildingScene(document, built, terrain.get(), ground.walks);
///   terrainLayer.show({terrain, &terrain->scene}, placement, buildings.contact);   // traces on the rock
///
///   // every frame:
///   prkos::paint::Backdrop level{.rock = terrainLayer.quads()};
///   buildings.show(level);
///   painter.draw(camera, viewport, look, false, level);
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/terrain/contactLayer.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace prkos::paint {
/// @brief The buildings of a level, ready to draw. Immutable parts, cheap to copy.
struct BuildingScene {
    /// Their triangles: those set into the rock (Backdrop::buildings) and those the rock covers
    /// (Backdrop::buildingsBehind), as prkos::buildings::drawnInFront divides them. Null: none.
    std::shared_ptr<const std::vector<BuildingVertex>> front, behind;
    /// The glass of their roof windows (Backdrop::glass, Backdrop::glassBehind). Null: none.
    std::shared_ptr<const std::vector<BuildingVertex>> glass, glassBehind;
    std::shared_ptr<const buildings::CutField> cut; ///< What they take of the rock; null: nothing.
    /// The looks of the lamps cast into them (Backdrop::fixtures); null: none.
    std::shared_ptr<const std::vector<FixtureLook>> fixtures;
    buildings::Material material;             ///< What they are cast from.
    terrain::paint::ochre::Settling settling; ///< The colours of what has settled on them.
    /// What they leave on the rock, for TerrainLayer::show with the terrain they were prepared for. Null:
    /// nothing.
    std::shared_ptr<const terrain::contact::Layer> contact;
    /// Why some or all of what they leave on the rock and on themselves is missing, for the log. The
    /// buildings are complete without it.
    std::vector<std::string> skipped;
    double milliseconds{}; ///< How long it took to prepare.

    /// @brief Put the buildings into a frame's backdrop.
    void show(Backdrop& backdrop) const;
};
/// @brief Prepare a level's buildings for drawing. Takes some tenths of a second for a level with a terrain,
/// most of it for what they leave on the rock, on several threads.
/// @param document Their style, their material and the level's view.
/// @param built The buildings as cast for this level (prkos::castBuildings), with its lamps hung in them
/// (prkos::hangFixtures) if they are to be drawn.
/// @param terrain The level's generated terrain they were cast in, or null.
/// @param walks Every line characters walk on (BuiltGround::walks): nothing is left standing on one.
BuildingScene prepareBuildingScene(const LevelDocument& document, std::span<const buildings::Building> built,
                                   const LevelTerrain* terrain, std::span<const Path> walks);
/// @return The colours in which dust and minerals settle on the buildings in this terrain: its rock's.
terrain::paint::ochre::Settling settlingOn(const LevelTerrain& terrain);
} // namespace prkos::paint
