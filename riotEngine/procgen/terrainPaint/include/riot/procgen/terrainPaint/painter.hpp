/// @file
/// @brief The terrain PAINTER: turns a terrain scene and a material into pictures on the CPU.
/// @details The C++ counterpart of `src/render/gbuffer.js` of the terrainGen reference (a Canvas2D deferred
/// renderer), re-implemented with a software rasteriser. The engine never renders terrain per frame: it
/// paints tiles on worker threads once per edit or level load and then draws textured quads.
///
/// A tile is painted in the steps of the reference (ARCHITECTURE.md of terrainGen, section 6):
/// G-buffer (owner face, depth, wall normals) from the prisms of the scene drawn far -> near; relief (edge
/// distance of every front face); volume of the rounded masses; shingles; hole depth; low-resolution depth;
/// shadows (ray march with a min-depth pyramid); ambient occlusion; shading (toon, sky, bounce, rim, contact
/// lines); then the colour rule of the material. README.md of this module lists every deliberate deviation.
///
/// A tile does not depend on how the world is cut into tiles: every low-resolution field lies on a lattice
/// fixed in the world and has the margins its filters need. Painting is deterministic.
///
/// Thread safety: a PreparedScene is immutable; any number of threads may paint tiles of it at once, each
/// with its own PaintContext (scratch memory, reused between tiles). There is no global state.
///
/// @code
///   using namespace riot::terrain;
///   const Description terrain = fromJson(text);
///   const scene::Scene sceneData = scene::build(terrain);
///   const paint::Material material = paint::compile(descriptor, &detail, &facets);
///   const paint::PreparedScene prepared = paint::prepare(sceneData, &material);   // once per terrain
///
///   // on any worker thread:
///   paint::PaintContext context;                          // one per thread, reused for every tile
///   paint::Image tile;
///   paint::paintTile(prepared, {.worldX = 512, .worldY = 0, .worldWidth = 512, .worldHeight = 512,
///                               .pixelsPerUnit = 1}, context, tile);
///   // tile.rgba: 512 x 512 RGBA8, straight alpha, transparent where there is no rock
/// @endcode
#pragma once
#include "riot/procgen/terrain/scene.hpp"
#include "riot/procgen/terrainPaint/material.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace riot::terrain::paint {
/// @brief What a tile shows.
enum class Mode {
    Material, ///< The colour rule of the material (needs a material; without one: Clay).
    Clay,     ///< Neutral material: the structure and the light, no texture.
    Parts     ///< Colour by part kind (KIND_COLOURS), shaded.
};

/// @brief One tile: a rectangle of the world and its resolution.
/// @details The picture has `round(worldWidth * pixelsPerUnit)` x `round(worldHeight * pixelsPerUnit)`
/// pixels (at least 1 x 1). For tiles that fit together seamlessly put their origins on the pixel lattice:
/// `worldX * pixelsPerUnit` and `worldY * pixelsPerUnit` whole numbers.
struct TileRequest {
    double worldX{}, worldY{};          ///< World point at the top-left corner of the picture (y downwards).
    double worldWidth{}, worldHeight{}; ///< Size of the rectangle in world units.
    double pixelsPerUnit{1};            ///< Scale: pixels per world unit, > 0.
    Mode mode{Mode::Material};
    /// The haze of the tunnels (scene::HoleDepth::haze, off by default) blends into this colour (0..255)
    /// instead of going transparent: the picture as composited over a background of that colour.
    std::optional<Colour> hazeOver{};
    /// Calibration: grey = the modulated value v' of the material instead of its colour.
    bool materialValue{};
};

/// @brief An RGBA8 picture with STRAIGHT (not premultiplied) alpha, rows top to bottom.
struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> rgba;
};

/// @brief The light-independent part of a tile, for a renderer that lights it again (the lamp of
/// riot/render/painterlyRenderer.hpp). Same size as the picture; RGBA8, rows top to bottom.
struct Surface {
    int width{}, height{};
    /// The colour the material has at shading value 1 (0..255, as the picture), and the ambient occlusion
    /// (0 = closed .. 255 = open) in alpha.
    std::vector<std::uint8_t> albedo;
    /// The normal's x and y (0..255 for -1..1; z is towards the viewer), and the depth `z - zMin` of the
    /// scene in sixteenths of a unit: high byte in blue, low byte in alpha.
    std::vector<std::uint8_t> normal;
};

/// @brief Time spent in the steps of the last tile, in milliseconds.
struct PaintStats {
    double raster{}, relief{}, fields{}, shadow{}, ao{}, shade{}, total{};
};

/// @brief Everything about one scene (and one material) that does not depend on the view: the faces of the
/// prisms in drawing order, the visible wall quads with their gradients, the edges for the relief, the
/// outlines of the volumes and the holes, the light colours turned to the material's stone.
/// @details Immutable; cheap to move. Build it once per terrain (or per edit) with prepare().
class PreparedScene {
public:
    struct Data;
    PreparedScene();
    explicit PreparedScene(std::shared_ptr<const Data> data);
    ~PreparedScene();
    PreparedScene(const PreparedScene&);
    PreparedScene(PreparedScene&&) noexcept;
    PreparedScene& operator=(const PreparedScene&);
    PreparedScene& operator=(PreparedScene&&) noexcept;
    /// @return The prepared data (internal layout, see src/painterScene.hpp); null before prepare().
    const Data* data() const {
        return shared.get();
    }

private:
    std::shared_ptr<const Data> shared;
};

/// @brief Prepare a scene for painting.
/// @param scene The scene; everything needed is copied, it may be destroyed afterwards.
/// @param material The compiled material or null (Clay and Parts only). NOT copied: it must outlive the
/// prepared scene and every paintTile() call. Its stone turns the light colours of the scene (harmonize).
PreparedScene prepare(const scene::Scene& scene, const Material* material);

/// @brief Scratch memory of the painter: one per thread, reused from tile to tile (no allocation per tile
/// once the buffers have grown to the tile size).
class PaintContext {
public:
    struct Buffers;
    PaintContext();
    ~PaintContext();
    PaintContext(const PaintContext&) = delete;
    PaintContext& operator=(const PaintContext&) = delete;
    PaintStats stats; ///< Timings of the last paintTile() call with this context.
    Buffers& buffers() {
        return *owned;
    }

private:
    std::unique_ptr<Buffers> owned;
};

/// @brief Paint one tile.
/// @param out Receives the picture; its pixel buffer is reused when it is large enough.
/// @param surface Receives the tile's surface as well, when not null. The picture is the same either way.
/// @throws std::invalid_argument for a scale or size that is not positive and finite.
void paintTile(const PreparedScene& scene, const TileRequest& request, PaintContext& context, Image& out,
               Surface* surface = nullptr);
/// @brief Paint one tile with a context of its own (convenient; a reused PaintContext is faster).
Image paintTile(const PreparedScene& scene, const TileRequest& request);
/// @brief Prepare and paint in one call. For many tiles of one scene call prepare() once instead.
Image paintTile(const scene::Scene& scene, const Material& material, const TileRequest& request);

/// @brief Colours of the part kinds in Mode::Parts, by scene KIND (index 0 unused), 0..255.
inline constexpr std::array<std::array<int, 3>, 6> KIND_COLOURS{
    {{200, 200, 200}, {92, 112, 158}, {170, 134, 104}, {238, 188, 92}, {206, 126, 64}, {128, 170, 104}}};
} // namespace riot::terrain::paint
