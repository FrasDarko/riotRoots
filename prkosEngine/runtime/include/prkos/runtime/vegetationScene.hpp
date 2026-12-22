/// @file
/// @brief Join a level's surviving rock walks to a Nursery library, shared by authoring and play.
/// @code
///   auto plants = prkos::paint::prepareVegetation(doc.vegetation, seed, ground, assets, levelPath);
///   renderer.upload(plants.library, plants.field);
///   plants.place(camera, viewport, seconds);
///   renderer.draw(plants.field, plants.view);
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/render/field.hpp"

namespace prkos::paint {
/// @brief Resident scene. Geometry and instances stay unchanged as the camera moves.
struct VegetationScene {
    vegetation::Library library;
    vegetation::Field field;
    vegetation::View view;
    /// @brief Align the ground plane with the rock in physical pixels.
    void place(const Camera& camera, const Viewport& viewport, double seconds);
};
/// @brief Prepare a scene on a worker using the effective rock walks after building cuts.
/// @throws std::runtime_error if a selected Nursery library is missing or incompatible.
VegetationScene prepareVegetation(const LevelVegetation& settings, std::uint32_t terrainSeed,
                                  const BuiltGround& ground, const std::filesystem::path& assets,
                                  const std::filesystem::path& levelFile);
} // namespace prkos::paint
