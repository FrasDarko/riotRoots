/// @file
/// @brief Window-thread SDL GPU renderer for immutable metric castings and building envelopes, the rock
/// around them and the models standing among them (prkos/render/models.hpp).
/// @details See the module's README.md for a frame of a game.
///
/// @code
///   prkos::paint::PainterlyRenderer painter(device, renderer, prkos::platform::assetRoot(), true);
///   prkos::paint::ModelHandle batter = painter.uploadModel(model);   // once
///   // every frame: the level, and the models in it
///   painter.draw(scene, camera, viewport, look, false, {terrain.quads()}, models);
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/daylight.hpp"
#include "prkos/procgen/buildings/material.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/render/detail.hpp"
#include "prkos/render/models.hpp"
#include "prkos/render/skinLibrary.hpp"
#include "prkos/render/terrainLayer.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
struct SDL_GPUDevice;
struct SDL_Renderer;
namespace prkos::paint {
/// @brief One immutable casting or building envelope in world metres.
/// @details Populate one of world or facade. Shared ownership permits device-side cache reuse.
struct Instance {
    std::shared_ptr<const organic::Structure> world;
    bool rear{};
    WorldPoint offset{}; ///< Render-only translation in metres, applied after local mesh preparation.
    double scale = 1;    ///< Uniform render-only projection about the world origin before applying offset.
    std::shared_ptr<const architecture::Building> facade{}; ///< Aliases an immutable plan for envelope paint.
    /// Optional verified landing fittings. The assembly owns a unique identity per casting and overlap set.
    std::shared_ptr<const std::vector<architecture::Entrance>> landingFinishes{};
    std::vector<std::string> skinNames{}; ///< Resolved room and per-piece names, indexed by Batch::element.
    /// The room's key: it picks one of each skin's schemes and where its patterns start (see
    /// SkinLibrary::finish and patternShift). Every instance of one room carries the same key.
    std::uint32_t variation{};
    bool rearEnvelope{}; ///< Emit only the nonphysical rear plane of a space-first building.
};
/// @brief Append supported envelopes and their independently cached roof frames in back-to-front order.
/// @details A building follows the rooms it stands on, so that it covers the faces running back from
/// their roofs.
/// @param scene Owned destination. Append architecture before the primary castings.
/// @param plan Immutable site result. Aliasing ownership keeps each building alive through GPU preparation.
void appendArchitecture(std::vector<Instance>& scene, const std::shared_ptr<const architecture::Plan>& plan);
/// @brief A point light: a lamp, a torch, something glowing. It lights the rock, the rooms and the castings
/// as the sun does, by the inverse square of its distance, and they cast its shadows on each other.
/// @details It hangs where it is drawn in the plane characters move in (Perspective::gameplayDepthM), as
/// they carry it: a surface further behind or in front of that plane is further away. The shadows are cast
/// with the sun's (Appearance::shadows).
struct Lamp {
    WorldPoint position{}; ///< Where it is drawn, level metres.
    float reachM = 4;      ///< It lights nothing further away; its light fades out towards here.
    float strength = 0;    ///< 0 switches it off; 1 lights a surface facing it from 1 m like the sun.
    std::array<float, 3> colour{1, .78f, .52f}; ///< Linear, warm by default.
    /// The model that carries it (an index into PainterlyRenderer::draw's models), or -1: its light passes
    /// the hand that holds it, so that model casts no shadow of it.
    int carrier = -1;
    bool operator==(const Lamp&) const = default;
};
/// The most lamps that light a frame: the first of Appearance::lamps that are on and reach the view.
inline constexpr size_t maxLamps = 4;
/// @brief The light of the sky when it is not the level's own: a sun or a moon that moves and changes as a
/// day passes. It lights the rock, the rooms, the castings, the buildings and the models alike and casts
/// their shadows.
/// @details The rock keeps the small shadows of its own detail (shingles, the walls of a tunnel) as it was
/// painted in the level's sun, and the daylight inside rooms and caves (Backdrop::daylight) lets the sun in
/// where it let the level's in.
struct SkyLight {
    /// Towards the light: x right, y down, z towards the viewer (any length), as sunlight() gives the
    /// level's.
    std::array<float, 3> towards{-.39262f, -.84197f, .37f};
    float direct = 1;  ///< How strong its light is, as a share of the level's sun (TerrainShading::light).
    float ambient = 1; ///< How strong the ambient light is, as a share of the level's.
    /// The colours of the two, linear; only their hue counts (each is taken at a luma of one).
    std::array<float, 3> directColour{1, 1, 1}, ambientColour{1, 1, 1};
    bool operator==(const SkyLight&) const = default;
};
/// @brief How a view is drawn. Rooms, castings and rock are lit by one light, the level's: its sun
/// (Perspective::sunDeg, as the terrain painter lights the rock: sunlight()) and its ambient light (the
/// rock's, TerrainShading::light), or the sky's (SkyLight), and by the lamps, and shadow each other in it.
struct Appearance {
    View view = View::Lit;
    float relief = 1; ///< How strong the relief of rooms, castings and buildings is: 0 lights them as smooth.
    /// The level's view: how far the faces running back from rooms rise, and where its sun stands.
    Perspective perspective{};
    /// The light of the sky instead of the level's sun and ambient light; empty: the level's, as they are.
    std::optional<SkyLight> sky{};
    Detail detail = Detail::Full; ///< Repeating surfaces load at up to 256 texels per metre at Full.
    std::vector<Lamp> lamps{};    ///< At most maxLamps of them light a frame.
    /// How weathered layered bases look: stains, damage, corrosion and peel (old coats showing through the
    /// paint). One half shows each skin's own amount, zero none and one the most (weathered()).
    std::array<float, 4> weathering{.5f, .5f, .5f, .5f};
    /// The shadows that rock, rooms, castings, buildings and models cast on each other in the sun's and the
    /// lamps' light, cast on the GPU (Backdrop): those of the rock, the rooms and the buildings once and kept
    /// while they stay as they are, those of the models every frame from a few capsules each; off: none.
    bool shadows = true;
    /// The resolution of the shadows: Full at about the screen's, Half at half that in each direction (a
    /// quarter of the texels to cast, softer edges), Quarter at a quarter.
    Detail shadowDetail = Detail::Full;
    bool operator==(const Appearance&) const = default;
};
/// @brief The light of PainterlyRenderer::drawModels, for models drawn without a level (a tool's test
/// course, an inventory): a sun, an ambient light and lamps, no shadows and no daylight.
struct PlainLight {
    /// Towards the sun: x right, y down, z towards the viewer (any length). The default is the level's
    /// default sun (sunlight() of a default Perspective).
    std::array<float, 3> towardsSun{-.39262f, -.84197f, .37f};
    /// The ambient light and the sun's, as TerrainShading::light (by default a level's without rock): a face
    /// turned to the viewer in full sun shows its colour as modelled whatever they are; their ratio sets how
    /// dark a face turned away is.
    float ambient = .3f;
    float sun = .8f;
    std::span<const Lamp> lamps{};    ///< At most maxLamps of them light; borrowed for the call.
    double rise = Perspective{}.rise; ///< The view's oblique rise (Perspective::rise).
};
/// @return A skin's weathering amount as a view setting adjusts it: none at zero, the skin's own amount at
/// one half and everything at one, in straight lines between.
float weathered(float skin, float setting);
/// @return The direction towards a level's sun as the terrain painter lights the rock with it.
std::array<float, 3> sunlight(const Perspective& view);
/// @brief Last-frame CPU elapsed milliseconds. Byte counts are live allocation estimates without driver
/// padding. Decode/upload costs from an asynchronous batch appear on its publication frame.
struct RenderStats {
    double maskMs{}, uvMs{};       ///< Exact parity preparation and metric surface/fixture preparation.
    double decodeMs{}, uploadMs{}; ///< PNG decode plus channel packing, and CPU upload submission.
    double frameMs{}, fenceMs{};   ///< Pass setup/submission plus compositor enqueue, and optional GPU wait.
    double encodeMs{}, submitMs{}; ///< Profiled acquisition/encoding and CPU fence-submission call.
    size_t chunkTests{}, indexBytes{}; ///< Tested bounds this frame and live spatial-index bytes.
    double layoutMs{};                 ///< Cold paint scheduling and partition construction.
    bool pending{};                 ///< Visible geometry is temporarily silhouetted while required maps load.
    size_t visible{}, mapUploads{}; ///< Visible assemblies and newly published sampled textures.
    size_t builds{}, reused{}, textureBytes{}, meshBytes{}, targetBytes{}, draws{};
    size_t vertices{}; ///< Submitted triangle-list vertices, including the parity mask.
    size_t models{};   ///< Model instances drawn in the view.
};
/// @brief A vertex of the buildings set into the rock (Backdrop::buildings), three to a triangle.
struct BuildingVertex {
    float x{}, y{}; ///< Where it is drawn, level metres (prkos::buildings::MeshVertex).
    float depthM{}; ///< How far behind the buildings' front it lies, metres.
    /// The surface's normal (x right, y down, z towards the viewer) times 127, and how much of the level's
    /// light gets there (prkos::buildings::openness), 0..127.
    std::array<std::int8_t, 4> normal{};
    /// The minerals and the sediment on it where it meets the rock (prkos/procgen/terrainContact/shell.hpp),
    /// then the clean ceramic of a window and how far across the groove round it the place lies
    /// (prkos::buildings::MeshVertex::clean, groove), 0..255 each.
    std::array<std::uint8_t, 4> settled{};
    bool operator==(const BuildingVertex&) const = default;
};
/// @brief The level around the rooms and castings: the rock drawn with them, lit as they are and shadowing
/// them as they shadow it (the tiles of TerrainLayer::prepare, TerrainLayer::quads, in order), the
/// daylight inside the rooms and caves, and the buildings set into the rock.
struct Backdrop {
    std::span<const TerrainQuad> behind; ///< Drawn before the rooms: the terrain.
    std::span<const TerrainQuad> front;  ///< Drawn after them: rock the rooms are dug into.
    /// How much of the sky and the sun reaches each point (prkos/geometry/daylight.hpp, for a level
    /// prkos::LevelDaylight): rooms and castings take the level's ambient light times its sky and the sun
    /// times its sun, looked up where they lie in the plane of the level. Null: all of it everywhere.
    /// Uploaded when it is another object than the last frame's.
    std::shared_ptr<const geometry::Daylight> daylight{};
    /// What the buildings set into the terrain take of the rock (prkos::buildings::cutField()): no tile draws
    /// it, nor casts shadows with it. The terrain the tiles were painted from is not changed. Null: none.
    /// Uploaded when it is another object than the last frame's.
    std::shared_ptr<const buildings::CutField> cut{};
    /// The triangles of those buildings in the order they are drawn (prkos::buildings::extrude()), drawn
    /// after the rooms and castings and before the rock laid over them (`front`), each pixel only where it
    /// lies in front of the rock that is left: the rock covers what of them lies in it, and the outer edge of
    /// their shells where they meet it (the contact the cut leaves). They cast shadows with the rock and the
    /// rooms, lie in the sun's shadows as these do, and the lamps light them. Null: none. Uploaded when it
    /// is another object than the last frame's.
    std::shared_ptr<const std::vector<BuildingVertex>> buildings{};
    /// Triangles of buildings drawn before the rock, which covers them (prkos::buildings::drawnInFront says
    /// which those are): in the same material and light, without shadows. Null: none.
    std::shared_ptr<const std::vector<BuildingVertex>> buildingsBehind{};
    /// What the buildings are cast from, and the colours of what has settled on them
    /// (terrain::paint::ochre::settling()). Read every frame: a change uploads nothing.
    prkos::buildings::Material buildingMaterial{};
    terrain::paint::ochre::Settling settling{};
};
/// @brief Source preserves unoptimized draw ranges for regression comparisons on the same device.
enum class DrawLayout { Optimized, Source };
/// @brief Owns disposable GPU objects on one borrowed SDL GPU device and renderer.
/// @details Both SDL handles must outlive this object and refer to the same device. A live immutable world
/// retains its visible vertex buffer. Cold offscreen geometry is evicted above the 64 MiB mesh budget.
/// Replacing a world retires only that buffer. Material maps load once per
/// catalog, and resizing replaces only viewport targets. All calls belong to the graphics thread.
class PainterlyRenderer {
public:
    /// @brief Compile pipelines for a borrowed device and read the staged material registration.
    /// @details Background loading uses one device-scoped worker for cold visible materials. Call draw
    /// again while RenderStats::pending is set. Destruction joins outstanding work.
    /// @pre The renderer is backed by this SDL GPU device and supports RGBA8 plus stencil targets.
    /// @throws std::runtime_error if shaders, registered assets or device capabilities are unavailable.
    PainterlyRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets,
                      bool backgroundLoading = false, DrawLayout layout = DrawLayout::Optimized);
    ~PainterlyRenderer();
    PainterlyRenderer(const PainterlyRenderer&) = delete;
    PainterlyRenderer& operator=(const PainterlyRenderer&) = delete;
    /// @return Whether the next draw can publish a completed background material batch.
    /// @note Nonblocking, graphics thread only. A cached silhouette can stay on screen while this is false.
    bool hasReadyMaps() const;
    /// @return Current editable skin names, role definitions and asset diagnostics, borrowed until reload.
    const SkinLibrary& skins() const;
    /// @brief Reload JSON and modified registered industrial PNGs on the graphics thread.
    /// @details Geometry buffers survive. An unreadable replacement keeps the previous usable texture.
    void reloadSkins();
    /// @brief Composite the previous transparent material target into the current SDL render target.
    /// @pre The last draw was visible. Scene, camera, extent, appearance and published maps still match.
    void compositeCached();
    /// @brief Queue a transparent rear-to-front color pass followed by composition on the SDL renderer.
    /// @param scene Immutable structures in stable order within each plane. Omitted structures retire.
    /// @param camera Metric centre and positive zoom of the preview.
    /// @param viewport Positive drawable pixel extent, independent of logical window coordinates.
    /// @param appearance Inspection mode, the level's view and sun or the sky's light, relief strength in
    /// [0,1], the lamps.
    /// @param synchronize Wait for the GPU pass only during explicit profiling or verification.
    /// @param rock Terrain tiles to draw behind and in front of the structures, lit as they are.
    /// @param models Models standing in the level (prkos/render/models.hpp), drawn after everything else
    /// (the rock in front of the rooms included, as the earthworks ask), in front of all of it and depth
    /// tested among themselves, lit by the same light. They cast their shadows on the rock, the rooms and
    /// each other, from a few capsules that follow their joints.
    /// Instances whose handle is not live or whose palette does not have a matrix for every joint are not
    /// drawn. Borrowed for the call.
    /// @return Stage timings and resource counts. Normal drawing performs no readback or fence wait.
    RenderStats draw(std::span<const Instance> scene, const Camera& camera, const Viewport& viewport,
                     const Appearance& appearance, bool synchronize = false, const Backdrop& rock = {},
                     std::span<const ModelInstance> models = {});
    /// @brief Draw models alone, lit by a plain light, without a level: no rock, rooms, shadows or daylight.
    /// The same pipelines and shaders as draw(); the picture replaces the previous one (compositeCached())
    /// and is composited into the current SDL render target over what is there.
    /// @param synchronize Wait for the GPU, as draw() does.
    RenderStats drawModels(std::span<const ModelInstance> models, const Camera& camera,
                           const Viewport& viewport, const PlainLight& light, bool synchronize = false);
    /// @brief Upload a model once: its vertices and triangles, and its images decoded (PNG) with mipmaps.
    /// @details Takes about as long as decoding its images (tens of milliseconds for a character with six
    /// 1024 x 1024 maps); call it when a level or a character loads, never in the frame loop. The model is
    /// not retained: the renderer keeps only what is on the GPU.
    /// @throws std::runtime_error naming the model when it has more than maxModelJoints joints, an index or
    /// a joint out of range, or an image that cannot be decoded.
    ModelHandle uploadModel(const model::Model& model);
    /// @brief Free a model's GPU resources (once the GPU no longer uses them). Its handle is not used again;
    /// releasing a handle that is not live does nothing.
    void releaseModel(ModelHandle model);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
