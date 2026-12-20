/// @file
/// @brief Prepares generated rock terrain for the material renderer: painted in
/// tiles on worker threads as its surface, lit on the GPU with the buildings.
/// @details Terrain is far too expensive to paint per frame (prkos::terrainPaint
/// takes tens of milliseconds per tile), so this layer paints each tile once,
/// on background threads, as its surface (prkos::terrain::paint::Surface: what
/// does not depend on the light) and keeps it on the GPU device. Every frame it
/// lists the finished tiles that cover the view in quads(), with the constants
/// that light them, and asks the workers for the missing ones, nearest to the
/// centre of the view first, then for those around the view, more of them on the
/// side it moves to, so that they are ready when they come into it. They paint at
/// low priority, so that they never hold up the frames. PainterlyRenderer::draw
/// lights the tiles (terrain.frag) with the level's sun and lamps, in the shadows
/// rock and buildings cast. Until a tile is ready the previous tiles stay listed:
/// zooming, panning and replacing the terrain never show a hole.
///
/// What buildings set into the rock leave on it (prkos::terrain::contact::Layer) is painted with it. Showing
/// the same scene with another contact layer paints only the tiles again in which a block of it changed.
///
/// Tiles are 256 pixels square at one of seven resolutions (1/8 .. 8 pixels per
/// generator unit), chosen from the camera zoom and the detail (terrainTileLevel() in
/// prkos/render/detail.hpp: Full by default, tiles at about the screen's resolution), so a
/// zoomed-out view paints few large tiles. Textures that have not been listed for a while are released
/// when the layer holds more than its memory budget.
///
/// @code
///   prkos::paint::TerrainLayer terrain(graphics.gpu(), prkos::platform::assetRoot());
///   terrain.show(levelTerrain->scene,                                   // after generation
///                {.origin = {0, 0}, .unitsPerMetre = 24, .frontZ = levelTerrain->frontZ});
///
///   // every frame:
///   terrain.prepare(camera, viewport);
///   painter.draw(camera, viewport, appearance, false, {.rock = terrain.quads()});
/// @endcode
///
/// All member functions belong to the thread that owns the GPU device. The
/// painting threads are owned by the layer and joined by its destructor.
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/render/detail.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>

struct SDL_GPUDevice;
struct SDL_GPUTexture;
namespace prkos::terrain::paint {
class PreparedScene;
enum class MaskView : std::uint8_t;
} // namespace prkos::terrain::paint
namespace prkos::terrain::contact {
struct Layer;
}

namespace prkos::paint {
/// @brief Where a terrain lies in the level: its generator world (units, origin
/// top-left) in metres.
struct TerrainPlacement {
    WorldPoint origin{};       ///< Level position of the generator's point (0, 0), metres.
    double unitsPerMetre = 24; ///< Generator units per metre.
    /// The depth, in generator units, at which the fronts of the buildings stand
    /// (prkos::LevelTerrain::frontZ), so that the renderer casts the shadows of buildings and rock on each
    /// other where they lie.
    double frontZ = 0;
    bool operator==(const TerrainPlacement&) const = default;
};

/// @brief What the last prepare() did.
struct TerrainLayerStats {
    size_t visible{};       ///< Tiles that cover the view at the chosen resolution.
    size_t missing{};       ///< Of those, still being painted (the previous tiles are
                            ///< listed instead).
    size_t uploaded{};      ///< Tiles that became textures in this frame.
    size_t textures{};      ///< Tiles held as textures.
    size_t textureBytes{};  ///< Their memory.
    double pixelsPerUnit{}; ///< The chosen tile resolution.
    double prepareMs{};     ///< Time spent in prepare(), including the uploads.
};

/// @brief The constants that light a terrain's tiles (prkos::terrain::paint::Shading), laid out as the
/// Shading uniform block of terrain.frag: 16 vec4 of constants, then the material's ramp, 256 rgb colours
/// one after another (under the 4 KiB a uniform block of SDL GPU may have).
struct TerrainShading {
    static constexpr size_t rows = 16;
    std::array<float, 4 * rows + 256 * 3> block{};
    /// The shadows the terrain casts (Shading::shadows): the ray's screen direction and how much nearer
    /// it comes per unit, the bias; then the nearest depth, the depth of a Surface's zero and the reach.
    std::array<float, 4> shadowRay() const {
        return {block[56], block[57], block[58], block[59]};
    }
    std::array<float, 4> shadowLimits() const {
        return {block[60], block[61], block[62], block[63]};
    }
    /// The level's light as the rock takes it (Shading::ambient, diffuse and shadow): the ambient light, the
    /// sun's, how much of the sun's a shadow takes, and how much the material's ramp lifts a shadow
    /// (rampLift). Buildings and models are lit by it as well.
    std::array<float, 4> light() const;
};
/// @return How much a ramp lifts a shadow: the shading value to add to that of a face turned to the viewer,
/// lit by `light` (ambient, diffuse, shadow) from a sun `lightZ` towards the viewer, so that in proportion it
/// is as bright in the sun and in a shadow as the ramp paints the rock there. `ramp` is a material's gradient
/// map as TerrainShading holds it (256 rgb colours over [0, VMAX], 0..255; all zero for Clay); 0 for a ramp
/// as bright as the value.
float rampLift(std::span<const float> ramp, const std::array<float, 3>& light, double lightZ);
/// @return The level's light of a level without rock (TerrainShading::light): the terrain's defaults, with
/// the ramp of the default material.
std::array<float, 4> defaultLevelLight();
/// @return The shading constants of a prepared terrain (prkos::terrain::paint::shading), as terrain.frag
/// reads them; with `mask` those of its tiles painted as a mask (Mode::Mask), which terrain.frag shows
/// unlit (a terrain of the Legacy look has no masks and stays Clay).
TerrainShading terrainShading(const terrain::paint::PreparedScene& prepared, bool mask = false);
/// @brief A tile painted as its surface (TerrainLayer::prepare), for the renderer that lights it.
struct TerrainQuad {
    /// Surface::geometry (RGBA16), light and material (RGBA8), and the constants that light them.
    SDL_GPUTexture *geometry{}, *light{}, *material{};
    const TerrainShading* shading{};
    WorldPoint topLeft{}, bottomRight{}; ///< Where it lies in the level, metres.
    double unitsPerMetre{24};            ///< The terrain's generator units per metre (TerrainPlacement).
    double frontZ{};                     ///< The depth of the buildings' fronts (TerrainPlacement).
};
/// @brief Paints a terrain scene in tiles on worker threads, as its surface on a GPU device.
class TerrainLayer {
public:
    /// @param device Borrowed SDL GPU device; it must outlive the layer.
    /// @param assets The asset root; the material is read from
    /// `materials/terrain/gen`.
    /// @param workers Painting threads; 0 = one less than the hardware threads
    /// (at least one).
    /// @throws std::runtime_error when the device is null or the material cannot be read.
    TerrainLayer(SDL_GPUDevice* device, const std::filesystem::path& assets, unsigned workers = 0);
    ~TerrainLayer();
    TerrainLayer(const TerrainLayer&) = delete;
    TerrainLayer& operator=(const TerrainLayer&) = delete;

    /// @brief Show another terrain (or the same one placed elsewhere). The scene
    /// is prepared in the background; the current tiles stay until the new ones
    /// are painted.
    /// @param scene The scene to paint; null shows nothing.
    /// @param contact What buildings leave on this scene, or null: nothing.
    void show(std::shared_ptr<const terrain::scene::Scene> scene, TerrainPlacement placement,
              std::shared_ptr<const terrain::contact::Layer> contact = nullptr);
    /// @brief Paint tiles at this detail from the next prepare() on. Tiles already
    /// painted at another resolution stay listed until their replacements are.
    void setDetail(Detail detail);
    /// @brief Paint the terrain as one of the masks of its OchreV1 look from the next prepare() on, for
    /// inspection; std::nullopt paints it as it looks again. The picture so far stays listed until the new
    /// one is complete, and the tiles of both are kept within the memory budget.
    void setMask(std::optional<terrain::paint::MaskView> mask);
    /// @brief List the painted tiles covering the view in quads() and request the
    /// missing ones, then those ahead of the view. They reach as far beyond the view
    /// as the longest shadow on the side of the light, so that the rock there casts
    /// its shadows into the view; the uploads of finished tiles are submitted together.
    TerrainLayerStats prepare(const Camera& camera, const Viewport& viewport);
    /// @return The tiles the last prepare() chose, to be drawn in this order (the
    /// last complete set underneath while tiles are missing), and those painted ahead
    /// of the view, so that the shadows the renderer keeps have their depth before
    /// they come into view.
    std::span<const TerrainQuad> quads() const;
    /// @return Whether the last prepare() listed what the last show() asked for: every tile of that
    /// terrain at full resolution, or nothing after show(nullptr) (also before the first show).
    /// For screenshots and editors that must keep drawing until the picture is finished.
    bool complete() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
