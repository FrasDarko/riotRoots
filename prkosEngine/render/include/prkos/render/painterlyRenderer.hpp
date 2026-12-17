/// @file
/// @brief Window-thread SDL GPU renderer for immutable metric castings and building envelopes.
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/daylight.hpp"
#include "prkos/render/detail.hpp"
#include "prkos/render/skinLibrary.hpp"
#include "prkos/render/terrainLayer.hpp"
#include <memory>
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
    bool operator==(const Lamp&) const = default;
};
/// The most lamps that light a frame: the first of Appearance::lamps that are on and reach the view.
inline constexpr size_t maxLamps = 4;
/// @brief How a view is drawn. Rooms, castings and rock are lit by one light, the level's: its sun
/// (Perspective::sunDeg, as the terrain painter lights the rock: sunlight()) and its ambient light (the
/// rock's, TerrainShading::light), and by the lamps, and shadow each other in it.
struct Appearance {
    View view = View::Lit;
    float relief = 1;
    /// The level's view: how far the faces running back from rooms rise, and where its sun stands.
    Perspective perspective{};
    Detail detail = Detail::Full; ///< Repeating surfaces load at up to 256 texels per metre at Full.
    std::vector<Lamp> lamps{};    ///< At most maxLamps of them light a frame.
    /// How weathered layered bases look: stains, damage, corrosion and peel (old coats showing through the
    /// paint). One half shows each skin's own amount, zero none and one the most (weathered()).
    std::array<float, 4> weathering{.5f, .5f, .5f, .5f};
    /// The shadows that rock, rooms and castings cast on each other in the sun's and the lamps' light, cast
    /// on the GPU every frame (Backdrop); off: none.
    bool shadows = true;
    bool operator==(const Appearance&) const = default;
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
};
/// @brief The level around the rooms and castings: the rock drawn with them, lit as they are and shadowing
/// them as they shadow it (the tiles of TerrainLayer::prepare, TerrainLayer::quads, in order), and the
/// daylight inside the rooms and caves.
struct Backdrop {
    std::span<const TerrainQuad> behind; ///< Drawn before the rooms: the terrain.
    std::span<const TerrainQuad> front;  ///< Drawn after them: rock the rooms are dug into.
    /// How much of the sky and the sun reaches each point (prkos/geometry/daylight.hpp, for a level
    /// prkos::LevelDaylight): rooms and castings take the level's ambient light times its sky and the sun
    /// times its sun, looked up where they lie in the plane of the level. Null: all of it everywhere.
    /// Uploaded when it is another object than the last frame's.
    std::shared_ptr<const geometry::Daylight> daylight{};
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
    /// @param appearance Inspection mode, the level's view and sun, relief strength in [0,1], the lamp.
    /// @param synchronize Wait for the GPU pass only during explicit profiling or verification.
    /// @param rock Terrain tiles to draw behind and in front of the structures, lit as they are.
    /// @return Stage timings and resource counts. Normal drawing performs no readback or fence wait.
    RenderStats draw(std::span<const Instance> scene, const Camera& camera, const Viewport& viewport,
                     const Appearance& appearance, bool synchronize = false, const Backdrop& rock = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
