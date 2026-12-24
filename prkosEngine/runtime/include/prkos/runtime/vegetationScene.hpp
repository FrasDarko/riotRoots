/// @file
/// @brief Join a level's surviving rock walks to a Nursery library, shared by authoring and play.
/// @code
///   auto plants = prkos::paint::prepareVegetation(doc.vegetation, seed, ground, assets, levelPath);
///   renderer.upload(plants);
///   plants.place(camera, viewport, seconds);
///   renderer.draw(plants, camera, viewport);
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/render/field.hpp"
#include "prkos/render/grass.hpp"

namespace prkos::paint {
/// @brief Resident scene. Geometry and instances stay unchanged as the camera moves.
struct VegetationScene {
    std::vector<vegetation::Garden::Flower>
        assemblies; ///< Empty for legacy fields, otherwise indexed like library.flowers.
    vegetation::Library library;
    vegetation::Field field;
    vegetation::View view;
    std::vector<GrassObject> patches;
    GrassView grass;
    bool patchesOnly = false;
    /// @brief Align the ground plane with the rock in physical pixels.
    void place(const Camera& camera, const Viewport& viewport, double seconds);
};
/// Shared level compositor. Call upload once after replacing a scene, then draw after place.
class VegetationRenderer {
public:
    VegetationRenderer(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets);
    ~VegetationRenderer();
    void upload(const VegetationScene& scene, bool stream = false);
    /// Each row owns a separate borrowed target. Split walks draw Back then Ground.
    SDL_Texture* draw(VegetationScene& scene, const Camera& camera, const Viewport& viewport,
                      vegetation::Plane plane = vegetation::Plane::Ground);
    /// The game can record both sides directly into its own canvas.
    GrassPass grassPass(VegetationScene& scene);
    SDL_Texture* drawField(VegetationScene& scene, const Camera& camera, const Viewport& viewport,
                           vegetation::Plane plane = vegetation::Plane::Ground);
    const GrassStats& grassStats() const;
    void cancelGrassUpdate();
    bool updateGrass(size_t index, const GrassObject& patch);
    /// Restore geometry on existing beds without uploading their immutable atlas again.
    void restoreGrass(const VegetationScene& scene);
    bool pending() const;
    size_t closeCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
/// @brief Prepare a scene on a worker using the effective rock walks after building cuts.
/// @throws std::runtime_error if a selected Nursery library is missing or incompatible.
VegetationScene prepareVegetation(LevelVegetation settings, std::uint32_t terrainSeed,
                                  const BuiltGround& ground, const std::filesystem::path& assets,
                                  const std::filesystem::path& levelFile);
} // namespace prkos::paint
