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
/// lines); then the colour rule of the material, or for a scene of the OchreV1 look its pigment (ochre.hpp),
/// lit once in linear light. README.md of this module lists every deliberate deviation.
///
/// A tile does not depend on how the world is cut into tiles: every low-resolution field lies on a lattice
/// fixed in the world and has the margins its filters need. Painting is deterministic.
///
/// Thread safety: a PreparedScene is immutable; any number of threads may paint tiles of it at once, each
/// with its own PaintContext (scratch memory, reused between tiles). There is no global state.
///
/// @code
///   using namespace prkos::terrain;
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
///
///   // or, for a renderer that lights the rock on the GPU:
///   paint::Surface surface;
///   paint::paintSurface(prepared, request, context, surface);
///   const paint::Shading constants = paint::shading(prepared);
/// @endcode
#pragma once
#include "prkos/procgen/terrain/contactLayer.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/material.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace prkos::terrain::paint {
/// @brief What a tile shows.
enum class Mode {
    /// The colour rule of the material (needs a material; without one: Clay). A scene of the OchreV1 look
    /// is painted with its pigment instead (ochre.hpp), with or without a material.
    Material,
    Clay, ///< Neutral material: the structure and the light, no texture (OchreV1: the relief of peeled rock).
    Parts, ///< Colour by part kind (KIND_COLOURS), shaded.
    Mask   ///< OchreV1: one of its masks (TileRequest::mask), unlit; Clay for a scene of the Legacy look.
};

/// @brief Which mask Mode::Mask shows, as numbers 0..255 per channel and the rock's coverage as alpha.
enum class MaskView : std::uint8_t {
    Compactness, ///< Grey: the compactness C of the rock (visualField.hpp).
    Zones,       ///< The zone of the compactness: almost whole, weak, medium, eroded (MASK_COLOURS 0..3).
    Openings,    ///< The class of the openings: see-through, recess, shallow, deep (MASK_COLOURS 4..7).
    Depth,       ///< Grey: the depth of a blind cavity, 48 units white; see-through openings MASK_COLOURS 4.
    Pigment,     ///< Red: old paint, green: oxidation, blue: where the outer layer is gone (peel.hpp, cut).
    Exposure,    ///< Red: the exposure E, green: wet, blue: the grooves of the layers.
    /// Red: the strength of the visual erosion of the body's front face (ochre::erosionAt), green: the move
    /// of its surface, 0.5 + worn / 2 (into the rock brighter).
    Erosion,
    Contact, ///< TileRequest::contact: red: excavation or erosion, green: sediment, blue: minerals.
    /// The class of the peeled rock: crumbling, local, delamination (MASK_COLOURS 1..3); MASK_ROCK on rock
    /// that could peel, black elsewhere.
    PeelKind,
    PeelDistance, ///< Grey: the signed distance to the outline of peeled rock, 0.1 m to either side.
    PeelHeight,   ///< Grey: its height, 0.5 + height / 0.08 m (darker: deeper).
    Normal,       ///< The normal the light falls on: 0.5 + n / 2, y down, z towards the viewer.
    Albedo,       ///< The albedo in sRGB, without light.
    Moisture      ///< Red: lasting dampness. Green: running water. Blue: old runoff marks.
};
/// @brief The fixed colours of the mask views (0..255): the four zones, then the four classes of opening.
/// Rock outside any opening is MASK_ROCK in the views of the openings.
inline constexpr std::array<std::array<std::uint8_t, 3>, 8> MASK_COLOURS{{{58, 92, 168},
                                                                          {96, 164, 96},
                                                                          {226, 184, 72},
                                                                          {206, 72, 52},
                                                                          {84, 206, 255},
                                                                          {255, 222, 128},
                                                                          {236, 148, 60},
                                                                          {160, 64, 28}}};
inline constexpr std::array<std::uint8_t, 3> MASK_ROCK{40, 40, 40};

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
    /// Cast the scene's shadows (step 4). Off: the picture as if nothing cast a shadow, faster. A Surface
    /// never has them: the renderer that lights it casts them itself (Shading::shadows).
    bool shadows{true};
    MaskView mask{MaskView::Pigment}; ///< What Mode::Mask shows.
    /// What the buildings set into the rock left on it (prkos/procgen/terrainContact), for a scene of the
    /// OchreV1 look: its traces are mixed into the pigment, and where a face is gone the pieces and the rock
    /// behind it are painted in its place, the heaps and stones in front of it, each with its own depth and
    /// normal. Null: the scene alone, to the
    /// byte. Borrowed for the call; its frame must be the scene's.
    const contact::Layer* contact{};
    double wallMicrocracks = 1; ///< Fine fractures on upright rock (0..1).
};

/// @brief An RGBA8 picture with STRAIGHT (not premultiplied) alpha, rows top to bottom.
struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> rgba;
};

/// @brief What the shading of a tile takes from its pixels, for a renderer that lights the tile itself
/// (prkos/render: TerrainLayer::prepare and terrain.frag) with Shading. Same size as the picture, rows top to
/// bottom. The terms reach one pixel past the rock (with coverage 0), so a filtered sample at its edge does
/// not mix in empty pixels. The haze of the tunnels goes transparent (TileRequest::hazeOver is ignored).
/// @details With the constants of shading(), the picture is, per pixel (Clay: v * (238, 230, 218)):
/// @verbatim
///   s      = max(the surface's own shadow, the shadow the scene casts: a ray towards the light, as step 4)
///   v0     = ambient * ao + diffuse * toon(max(0, n.l)) * (1 - shadow * s) * (0.6 + 0.4 * ao)
///            + bounce + rim + hole sky                  (as paintTile(); the light's colour by their shares)
///   colour = finishColour(terms, v0 * factor, light colour, holeGrey * hole), then + luma * tone
///   OchreV1: the rim times material.a / 255, colour = sRGB(linear(material.rgb) * v0 * factor * light
///   colour)
/// @endverbatim
struct Surface {
    int width{}, height{};
    /// 4 x 16 bits per pixel: the normal (z towards the viewer) in octahedral coordinates u and v (0..65535
    /// for -1..1: p = n.xy / (|x| + |y| + |z|), folded p = (1 - |p.yx|) * sign(p) where z < 0), the depth
    /// `z - zMin` of the scene in sixteenths of a unit, and the value factor (16384 = 1, up to 4): shingles,
    /// contact line and the material's value and detail (ColourTerms::value * detail; Clay: 1 + tone).
    std::vector<std::uint16_t> geometry;
    /// RGBA8: the ambient occlusion (0 = closed .. 255 = open), the shadow the surface's own detail makes
    /// (shingles, the walls of a tunnel; 255 = full; not the shadows the scene casts), the sky seen through a
    /// hole (255 = all of it) and the coverage (the picture's alpha).
    std::vector<std::uint8_t> light;
    /// RGBA8, the colour rule's terms (ColourTerms; zero for Clay): warmth (255 = 1), stain (255 = 1),
    /// saturation (128 = 1) and the plate's tone (128 + 254 * tone). OchreV1 (Shading::ochre): the albedo
    /// in sRGB, the plate's tone in it, and the share of the rim light the face keeps (255 = all of it;
    /// VisualParamsV2::highlights on the rock, all of it on the walk plates). Mode::Mask of such a scene: the
    /// colour of the mask, to be shown as it is, and 255.
    std::vector<std::uint8_t> material;
};

/// @brief How the shadows of a light are cast (step 4), for a renderer that casts them itself: a ray towards
/// the light moves on the screen along x, y of `step` (unit length, world units) and comes z nearer per unit.
/// A point is in shadow where something lies more than `bias` nearer than the ray; a ray ends after `reach`
/// units, or when it is nearer than anything there is.
struct ShadowRay {
    std::array<double, 3> step{};
    double bias{}, reach{};
    bool operator==(const ShadowRay&) const = default;
};
/// @return The shadow rays of a light (towards it, +z towards the viewer) in a projection: those of a scene
/// lit by it, without the scene (Shading::shadows has those of a prepared one).
ShadowRay shadowRay(const std::array<double, 3>& light, const Projection& projection);

/// @brief The constants of a prepared scene's shading: what lights a Surface as paintTile() lights its
/// picture.
struct Shading {
    std::array<double, 3> light{}; ///< Towards the light (unit length; +z towards the viewer).
    double ambient{}, diffuse{}, shadow{};
    double bounce{};                ///< Warm light from below (faces with n.y > 0), times ao.
    Colour bounceColour{1, 1, 1};   ///< Luma 1.
    double sky{};                   ///< Share of the ambient light that has the sky's colour.
    double skyRim{}, skyRimPower{}; ///< The rim of sky light on faces turned away from the light.
    Colour skyColour{1, 1, 1};
    /// The inner walls of the holes (scene::HoleDepth; all zero without holes): sky light, its upward bias,
    /// the ambient it takes away, the turn of the light to the hole's colour, the grey of the stone.
    double holeSky{}, holeUp{}, holeAmbient{}, holeCool{}, holeGrey{};
    Colour holeColour{1, 1, 1};
    double toonSteps{}, toonSoft{1}; ///< Levels of the direct light (0 = smooth) and their soft share.
    const Material* material{};      ///< The colour rule; null = Clay or OchreV1. Lives as long as the scene.
    bool ochre{}; ///< The OchreV1 look: the surface holds an albedo (see Surface::material).
    /// The shadows the scene casts (step 4), for a renderer that casts them itself; its rays end when they
    /// are nearer than `nearest` (the scene's nearest depth, less the relief).
    ShadowRay shadows{};
    double nearest{};
    double zMin{}; ///< The depth of a Surface's zero.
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

/// @brief Sediment and fractures of OchreV1 walk plates. Only the painted surface changes.
struct PlateDetail {
    int layers = 4;               ///< Beds in a full cap (1..5). Thinner ledges carry fewer.
    double spacing = 35;          ///< Mean distance between top fractures in world units (12..160).
    double breakthrough = 0.30;   ///< Chance to continue through each bedding plane (0..1).
    double strength = 1;          ///< Relief and pigment together (0..1). Zero skips the pass.
    std::uint32_t seed = 18;      ///< Vary just the plate details, keeping the terrain fixed.
    double microcracks = 1;       ///< Fine fractures on walk plates, excluding the ground strip (0..1).
    double groundMicrocracks = 0; ///< Independent strength for the ground strip (0..1).
};

/// @brief Prepare a scene for painting.
/// @param scene The scene; everything needed is copied, it may be destroyed afterwards.
/// @param material The compiled material or null (Clay and Parts only). NOT copied: it must outlive the
/// prepared scene and every paintTile() call. Its stone turns the light colours of the scene (harmonize).
/// A scene of the OchreV1 look (scene::Scene::visual version 2) is painted with its own pigment and palette
/// (ochre.hpp) and keeps the light colours of the scene: the material is not used.
/// @param previous The scene this one replaces, or null. When only colours or the light have changed, the
/// peeled rock of the OchreV1 look is taken over from it instead of being traced again.
/// @param plates Settings for the walk plates, shared by every tile.
/// @param moistureStrength Seepage on OchreV1 rock (0..1). Zero skips tracing and painting the runs.
PreparedScene prepare(const scene::Scene& scene, const Material* material,
                      const PreparedScene* previous = nullptr, PlateDetail plates = {},
                      double moistureStrength = 0);

/// @brief What the peeled rock of a prepared scene (OchreV1, peel.hpp) took.
struct PeelStats {
    std::array<int, 3> candidates{}; ///< Kept candidates by class, before overlapping ones became one patch.
    int patches{};
    std::size_t bytes{};   ///< Memory of the outlines.
    double milliseconds{}; ///< To grow them; 0 when they were taken over.
    bool reused{};         ///< Taken over from the previous scene.
};
PeelStats peelStats(const PreparedScene& scene);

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
/// @throws std::invalid_argument for a scale or size that is not positive and finite.
void paintTile(const PreparedScene& scene, const TileRequest& request, PaintContext& context, Image& out);
/// @brief Paint one tile's Surface instead of its picture (Mode::Parts paints that of Clay).
/// @throws std::invalid_argument for a scale or size that is not positive and finite.
void paintSurface(const PreparedScene& scene, const TileRequest& request, PaintContext& context,
                  Surface& out);
/// @return The shading constants of a prepared scene (empty before prepare()).
Shading shading(const PreparedScene& scene);
/// @brief Paint one tile with a context of its own (convenient; a reused PaintContext is faster).
Image paintTile(const PreparedScene& scene, const TileRequest& request);
/// @brief Prepare and paint in one call. For many tiles of one scene call prepare() once instead.
Image paintTile(const scene::Scene& scene, const Material& material, const TileRequest& request);

/// @brief Colours of the part kinds in Mode::Parts, by scene KIND (index 0 unused), 0..255.
inline constexpr std::array<std::array<int, 3>, 7> KIND_COLOURS{{{200, 200, 200},
                                                                 {92, 112, 158},
                                                                 {170, 134, 104},
                                                                 {238, 188, 92},
                                                                 {206, 126, 64},
                                                                 {128, 170, 104},
                                                                 {58, 70, 104}}};
} // namespace prkos::terrain::paint
