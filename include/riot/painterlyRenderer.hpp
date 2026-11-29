/// @file
/// @brief Window-thread SDL GPU renderer for immutable metric castings, building envelopes and geology.
#pragma once
#include "riot/camera.hpp"
#include "riot/skinLibrary.hpp"
#include <memory>
struct SDL_GPUDevice;
struct SDL_Renderer;
namespace riot {
struct LevelDocument;
class ConstructionIslands;
} // namespace riot
namespace riot::terrain {
struct Mesh;
class Land;
} // namespace riot::terrain
namespace riot::paint {
/// @brief Select the registered pigment pair and soil weights for an existing geological mesh.
enum class RockTreatment { Golden, Weathered, Mineral, Stratified };
/// @brief One immutable casting, building envelope or geological section in world metres.
/// @details Populate one of world, facade or geology. Shared ownership permits device-side cache reuse.
struct Instance {
    std::shared_ptr<const organic::Structure> world;
    bool rear{};
    WorldPoint offset{}; ///< Render-only translation in metres, applied after local mesh preparation.
    double scale = 1;    ///< Uniform render-only projection about the world origin before applying offset.
    std::shared_ptr<const architecture::Building> facade{}; ///< Aliases an immutable plan for envelope paint.
    /// Optional verified landing fittings. The assembly owns a unique identity per casting and overlap set.
    std::shared_ptr<const std::vector<architecture::Entrance>> landingFinishes{};
    /// Published section or support. Its bounds include rear and front surface-depth envelopes.
    std::shared_ptr<const terrain::Mesh> geology{};
    std::optional<RockTreatment> localRock{}; ///< Overrides the scene palette for this section.
    std::vector<std::string> skinNames{}; ///< Resolved room and per-piece names, indexed by Batch::element.
    bool rearEnvelope{};                  ///< Emit only the nonphysical rear plane of a space-first building.
};
/// @brief Replace the scene with cached architecture, painted rock and industrial castings in painter order.
/// @pre The published islands correspond to the supplied document revision.
/// @details Instances retain shared immutable mesh ownership. Call on committed edits, independently of
/// camera movement.
void prepareLevelScene(std::vector<Instance>& scene, const LevelDocument& doc,
                       const ConstructionIslands& islands);
/// @brief Append supported envelopes and their independently cached roof frames in back-to-front order.
/// @param scene Owned destination. Append architecture before the primary castings.
/// @param plan Immutable site result. Aliasing ownership keeps each building alive through GPU preparation.
void appendArchitecture(std::vector<Instance>& scene, const std::shared_ptr<const architecture::Plan>& plan);
/// @brief Append immutable supports, branches and body sections in geological painter order.
/// @param scene Destination retaining shared ownership of each appended mesh.
/// @param land Published grounded result. Later local replacements leave existing instances valid.
void appendGeology(std::vector<Instance>& scene, const terrain::Land& land);
/// @brief Cumulative geological paint stages used by the native comparison inspector.
/// @details On segmented rock, Recess uses continuous lighting and full fracture relief.
/// Contours adds plate-linked chips. Complete adds capstones, cavity walls and bedrock variation.
enum class GeologyStage { Base, Beds, Faces, Edges, Soil, Recess, Contours, Complete };
/// @brief Explicit preview controls. Direction points from the surface to the light, with +Y down and +Z out.
struct Appearance {
    View view = View::Lit;
    std::array<float, 3> light{-.65f, -.61f, .55f};
    float relief = 1;
    GeologyStage composition = GeologyStage::Complete; ///< Highest enabled geological paint stage.
    RockTreatment rock = RockTreatment::Golden;
    float depthScale = 1; ///< Fraction of the cached visual envelope, between zero and one.
    bool operator==(const Appearance&) const = default;
};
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
    size_t visible{}, mapUploads{}; ///< Visible assemblies or sections and newly published sampled textures.
    size_t builds{}, reused{}, textureBytes{}, meshBytes{}, targetBytes{}, draws{};
    size_t vertices{}; ///< Submitted triangle-list vertices, including the parity mask.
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
    /// @param appearance Inspection mode, nonzero world light direction and relief strength in [0,1].
    /// @param synchronize Wait for the GPU pass only during explicit profiling or verification.
    /// @return Stage timings and resource counts. Normal drawing performs no readback or fence wait.
    RenderStats draw(std::span<const Instance> scene, const Camera& camera, const Viewport& viewport,
                     const Appearance& appearance, bool synchronize = false);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace riot::paint
