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
/// rock and buildings cast.
///
/// Where a tile in view is not ready something else stands in, cut to the tile's place so that no place is
/// painted twice (prkos::sokrat::coverFrom): the finest of the last complete picture's tiles, of coarser
/// tiles held from before, and of the resident tiles (TerrainPolicy::resident), the whole terrain kept
/// painted at about 6 pixels per metre. With those, once covered() says they are ready, no view of the
/// terrain has a hole, however fast it moves; TerrainLayerStats::coverage says what every frame was made of.
/// What stands in casts no shadow.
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
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/render/detail.hpp"
#include "prkos/sokrat/samples.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>

struct SDL_GPUDevice;
struct SDL_GPUTexture;
namespace prkos::terrain::paint {
class PreparedScene;
struct TileRequest;
class PaintContext;
struct Surface;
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

/// @brief What a layer keeps and shows besides the tiles a view asks for. The default is an editor's; a game
/// sets its own once.
struct TerrainPolicy {
    /// Keep the whole terrain painted at one coarse level (residentTileLevel()), to stand in for any tile
    /// that is late. Its tiles are painted before any other and never released while the terrain is shown.
    bool resident = false;
    size_t residentBytes = size_t{32} << 20; ///< The most textures they may take, besides the other tiles'.
    /// The most textures of all other tiles. Above it the longest unseen are released, never one that is
    /// listed or asked for, so that a view which needs more takes more.
    size_t textureBytes = size_t{96} << 20;
    /// Textures made while the terrain loads, if more than textureBytes, and kept for good, whether tiles
    /// fill them or not: a busy GPU takes 1 to 4 ms to make one, and a view that zooms out needs dozens at
    /// once. As much as mostBytes: none is ever made in play, and the memory stays what it is.
    size_t keptBytes = 0;
    /// The most textures of all other tiles, whatever a view needs. Nothing is painted that would not fit:
    /// what is only foreseen goes first, then what an earlier view left behind, and where the view's own
    /// tiles do not fit it takes coarser ones. A GPU that has no room for as much sets a lower limit itself,
    /// until the next show() or setPolicy(). The default is none, an editor's.
    size_t mostBytes = SIZE_MAX;
    /// Of that, the most for what only views elsewhere need (TerrainInterest): they get what the view shown
    /// leaves, and give it back when that one needs it.
    size_t elsewhereBytes = size_t{64} << 20;
    /// Tiles painted before the terrain was changed stand in until the new ones are ready: an edit does not
    /// blank the picture. Off: what stands in is always this terrain as it is now.
    bool showEarlier = true;
    /// Foresee where a moving view will be: paint what it comes to before it is there, and leave out what it
    /// would have left before the painting ends. Off: only what the view needs now, and a tile's width round
    /// it.
    bool foresee = true;
    /// Paint a tile two levels coarser first where the view's own will be late for long: one holds the places
    /// of sixteen. For views that move faster than the rock can be painted.
    bool interim = false;
    /// Record the life of every tile (TerrainLayer::pace).
    bool trace = false;
    bool operator==(const TerrainPolicy&) const = default;
};

/// @brief What the rock's part of the last view was made of, in square pixels of the screen. The parts do not
/// overlap and add up to `wanted`.
struct TerrainCoverage {
    double wanted{};    ///< The view within the terrain's world: where there may be rock.
    double detail{};    ///< Tiles of the view's own resolution, ready.
    double empty{};     ///< Such tiles known to hold no rock: painted at that resolution and found empty.
    double earlier{};   ///< Tiles of another resolution held from before stand in.
    double outdated{};  ///< Tiles of the terrain before its last change stand in (showEarlier).
    double resident{};  ///< Resident tiles stand in.
    double uncovered{}; ///< Nothing is there: a hole, as far as anyone knows.
    size_t late{};      ///< Tiles in view that are not ready.
};

/// @brief The terrain kept painted as a whole (TerrainPolicy::resident).
struct TerrainResident {
    int level{};       ///< Their level (tilePixelsPerUnit).
    size_t tiles{};    ///< How many there are; 0: none are kept.
    size_t ready{};    ///< Of those, usable.
    size_t failed{};   ///< Could not be painted or uploaded, and are not tried again.
    bool doesNotFit{}; ///< They were asked for, but no level fits into residentBytes.
};

/// @brief The life of the tiles since the policy's trace was switched on: when they were asked for, painted
/// and usable, in milliseconds. The GPU's end of an upload is not observed: usable means handed to the GPU
/// before the commands that read it.
struct TilePace {
    sokrat::Samples queue;  ///< From the first request to the start of the painting.
    sokrat::Samples paint;  ///< The painting.
    sokrat::Samples upload; ///< From painted to handed to the GPU.
    sokrat::Samples ready;  ///< From the first request to usable.
    sokrat::Samples spare;  ///< From usable to first seen: negative where a tile was late.
    size_t finished{};      ///< Attempts that became usable.
    size_t cancelled{};     ///< Requests dropped before their painting began: the view no longer needed them.
    size_t outdated{};      ///< Painted, but of a terrain changed meanwhile: not used.
    size_t failed{};        ///< Could not be painted or uploaded.
    size_t seenAgain{};     ///< Tiles that came back into view and were still held.
    size_t neverSeen{};     ///< Released without ever having been in view.
    size_t open{};          ///< Not finished yet: asked for or being painted.
};

/// @brief What the rock takes, in bytes by the formats of its textures, without what a driver adds. On a GPU
/// that shares the computer's memory all of it lies there; nothing is counted twice.
struct TerrainMemory {
    size_t needed{};    ///< Textures the view takes: in it, or casting shadows into it.
    size_t ahead{};     ///< Those it is foreseen to take, and those round it.
    size_t elsewhere{}; ///< Those only a view needs that may be shown next (TerrainInterest).
    size_t standing{};  ///< Those that stand in for late ones, or may: coarser ones, an earlier view's.
    size_t resident{};  ///< The whole terrain, kept coarsely, with the textures reserved for it.
    size_t unused{};    ///< Held with no use at present: the first to go.
    size_t free{};      ///< Released, kept to be filled again.
    size_t staging{};   ///< The transfer buffer of the uploads.
    size_t surfaces{};  ///< Painted tiles in the computer's memory: being painted, waiting, and to be reused.
    /// @return All of it on the GPU but for the transfer buffer.
    size_t textures() const {
        return needed + ahead + elsewhere + standing + resident + unused + free;
    }
};

/// @brief A place the view may go to next, by a cut or on a way of its own: another character's, say. Its
/// tiles are painted by workers the view that is shown has nothing to do for, at most half of them, as far as
/// it leaves room. Where the two overlap nothing is painted twice, and what one no longer needs the other
/// keeps.
struct TerrainInterest {
    Camera camera; ///< As it would be shown there now. How it moves from one prepare() to the next foretells
                   ///< where it will be.
    /// Seconds from now before which it is not shown. The view shown is foreseen 0.6 s: beyond that this is
    /// only a place it may go to, and the view's own tiles always come first. Nearer, it is on its way there,
    /// and the tiles count as its own.
    double soonest = 1;
    /// Which place it is, the same from one prepare() to the next: how fast it moves is told by this one.
    int id = 0;
};

/// @brief Where the view shown is known to be later: on a way somebody leads it, which says more than the
/// speed it has now.
struct TerrainWaypoint {
    Camera camera;
    double seconds{}; ///< From now.
};

/// @brief What the last prepare() did.
struct TerrainLayerStats {
    terrain::paint::FinishStats finish{}; ///< Optional surface preparation for the displayed generation.
    size_t visible{};           ///< Tiles that cover the view at the chosen resolution, with those that cast
                                ///< shadows into it.
    size_t missing{};           ///< Of those, still being painted (others stand in for those in view).
    TerrainCoverage coverage{}; ///< What the view was made of.
    size_t uploaded{};          ///< Tiles that became textures in this frame.
    size_t textures{};          ///< Tiles held as textures.
    size_t textureBytes{};      ///< Their memory, with the released textures kept to be filled again.
    size_t texturesMade{};      ///< Textures made since the layer exists, three for a tile (keptBytes).
    size_t elsewhere{};         ///< Tiles only the views elsewhere need (TerrainInterest).
    size_t elsewhereReady{};    ///< Of those, usable.
    size_t coarser{};       ///< By how many levels it is coarser than the view would take, for want of room.
    TerrainMemory memory{}; ///< The same by what it is kept for; only with TerrainPolicy::trace.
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
    /// The part of its textures that lies there: from u, v to u, v. A tile that stands in for another is cut
    /// to that one's place.
    std::array<float, 4> part{0, 0, 1, 1};
    /// Which upload filled the textures: they are used again for other tiles, so their addresses do not tell
    /// one tile from another.
    std::uint64_t upload{};
    bool drawn = true; ///< Part of the picture. False: only its shadow is wanted.
    bool casts = true; ///< Casts shadows. False: it only stands in for a tile that will.
};
/// Paints one tile's surface (prkos::terrain::paint::paintSurface); called on the layer's worker threads.
using TilePainter =
    std::function<void(const terrain::paint::PreparedScene&, const terrain::paint::TileRequest&,
                       terrain::paint::PaintContext&, terrain::paint::Surface&)>;
/// @brief Paints a terrain scene in tiles on worker threads, as its surface on a GPU device.
class TerrainLayer {
public:
    /// @param device Borrowed SDL GPU device; it must outlive the layer.
    /// @param assets The asset root; the material is read from
    /// `materials/terrain/gen`.
    /// @param workers Painting threads; 0 = one less than the hardware threads
    /// (at least one).
    /// @param painter Paints the tiles; empty: the terrain painter. A tile whose painter throws is tried a
    /// few times and then given up: it counts as not ready, never as empty.
    /// @throws std::runtime_error when the device is null or the material cannot be read.
    TerrainLayer(SDL_GPUDevice* device, const std::filesystem::path& assets, unsigned workers = 0,
                 TilePainter painter = {});
    ~TerrainLayer();
    TerrainLayer(const TerrainLayer&) = delete;
    TerrainLayer& operator=(const TerrainLayer&) = delete;

    /// @brief Show another terrain (or the same one placed elsewhere). The scene
    /// is prepared in the background; the current tiles stay until the new ones
    /// are painted.
    /// @param scene The scene to paint; null shows nothing.
    /// @param contact What buildings leave on this scene, or null: nothing.
    /// @param preview Optional unsaved material override for the editor.
    void show(std::shared_ptr<const terrain::scene::Scene> scene, TerrainPlacement placement,
              std::shared_ptr<const terrain::contact::Layer> contact = nullptr,
              std::optional<terrain::Finish> preview = std::nullopt);
    /// @brief Keep and show tiles by this policy from the next prepare() on. Switching its trace on starts a
    /// new one.
    void setPolicy(const TerrainPolicy& policy);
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
    /// @param sun How the frame's shadows are cast, when not in the terrain's own light
    /// (Appearance::shadowRay): the side of the light is where this ray goes.
    /// @param elsewhere Where the view may go next, each with an id of its own.
    /// @param way Where it is known to be from now on, in order, beginning now and ending where it will rest;
    /// what is painted ahead follows it. Empty: the view is foreseen by its speed.
    TerrainLayerStats prepare(const Camera& camera, const Viewport& viewport,
                              const std::optional<terrain::paint::ShadowRay>& sun = {},
                              std::span<const TerrainInterest> elsewhere = {},
                              std::span<const TerrainWaypoint> way = {});
    /// @return The tiles the last prepare() chose: those that cover the view, what stands in
    /// for those that are late (TerrainQuad::part), each place once, and those painted ahead
    /// of the view, so that the shadows the renderer keeps have their depth before
    /// they come into view. While tiles are late the last complete picture's tiles are listed
    /// for their shadows too (TerrainQuad::drawn).
    std::span<const TerrainQuad> quads() const;
    /// @return Whether the last prepare() listed what the last show() asked for: every tile of that
    /// terrain at full resolution, or nothing after show(nullptr) (also before the first show).
    /// For screenshots and editors that must keep drawing until the picture is finished.
    bool complete() const;
    /// @return Whether from now on something stands in for every tile of the terrain shown last that is late:
    /// its resident tiles are ready. False for good where they do not fit, were not asked for or failed
    /// (resident() says which).
    bool covered() const;
    /// @return The terrain kept painted as a whole, as of the last prepare().
    TerrainResident resident() const;
    /// @return The life of the tiles so far (TerrainPolicy::trace).
    const TilePace& pace() const;
    /// @brief From now on fail to make textures beyond so many bytes, as a GPU without room for more: for
    /// tests of what happens then.
    void refuseTexturesAbove(size_t bytes);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
