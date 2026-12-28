/// @file
/// @brief Window-thread SDL GPU renderer of a level: the rock, the buildings set into it and the models
/// standing among them (prkos/render/models.hpp).
/// @details See the module's README.md for a frame of a game.
///
/// @code
///   prkos::paint::PainterlyRenderer painter(device, renderer, prkos::platform::assetRoot());
///   prkos::paint::ModelHandle batter = painter.uploadModel(model);   // once
///   // every frame: the level, and the models in it
///   prkos::paint::Backdrop level{.rock = terrain.quads()};
///   buildings.show(level);                                           // prkos/runtime/buildingScene.hpp
///   painter.draw(camera, viewport, look, false, level, models);
/// @endcode
#pragma once
#include "prkos/aether/frame.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/daylight.hpp"
#include "prkos/geometry/perspective.hpp"
#include "prkos/procgen/buildings/material.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/render/detail.hpp"
#include "prkos/render/models.hpp"
#include "prkos/render/surfaceLines.hpp"
#include "prkos/render/terrainLayer.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>
struct SDL_GPUDevice;
struct SDL_GPUTexture;
struct SDL_Renderer;
struct SDL_Texture;
namespace prkos::paint {
struct GrassPass;
/// @brief What a view shows: the level as it is lit, or one part of how it is made, for inspection.
enum class View {
    Lit,
    Silhouette, ///< Buildings in one flat grey.
    Albedo,     ///< Their material without light.
    MetricUv,   ///< Bands half a metre wide: where the material lies in space.
    Normal,     ///< Their normals, the material's relief included.
    Grayscale,  ///< Lit, without colour.
    Count
};
/// @return English inspection label suitable for an editor or a capture caption.
const char* viewName(View view);
/// @brief A light in the level: a lamp, a light strip, a torch, something glowing. It lights the rock, the
/// buildings and the models as the sun does, by the inverse square of its distance, and they cast its shadows
/// on each other.
/// @details It hangs `depthM` behind the plane characters move in (Perspective::gameplayDepthM), or in it, as
/// they carry it: a surface nearer or further back is that much further away. `position` is where it is
/// drawn, which is Perspective::rise x `depthM` above where it hangs. The shadows are cast with the sun's
/// (Appearance::shadows). They take what stands in front of a lamp for solid as far back as it: a lamp the
/// viewer cannot see, because a floor or the edge of a ceiling covers it, lies in its shadow.
struct Lamp {
    WorldPoint position{}; ///< Where it is drawn, level metres.
    /// How far behind the plane characters move in it hangs, metres; negative: nearer to the viewer.
    double depthM = 0;
    float reachM = 4;   ///< Surface light fades out at this distance. Fog has its own attenuation.
    float strength = 0; ///< 0 switches it off; 1 lights a surface facing it from 1 m like the sun.
    std::array<float, 3> colour{1, .78f, .52f}; ///< Linear, warm by default.
    /// The model that carries it (an index into PainterlyRenderer::draw's models), or -1: its light passes
    /// the hand that holds it, so that model casts no shadow of it.
    int carrier = -1;
    std::uint64_t id{};   ///< Stable across camera sorting, below the effect source range.
    double radiusM = .05; ///< Radius in the optical plane.
    /// A strip along x, this long, with `position` at its middle; 0: a point. All of it shines: `strength` is
    /// that of the whole, so a longer strip is less bright close by and lights more evenly, and `reachM`
    /// counts from its nearest point. What it shines on is lit from all along it, and its shadows are softer
    /// across the strip than along it.
    double stripLengthM{};
    /// A large round body, such as a glass: its light grows no more nearer than about this. 0: a point. Not
    /// for a strip.
    double bodyM{};
    /// A lamp that shines one way: full opening angle, radians, with a soft edge; 0: it shines all round.
    float apertureRad = 0;
    std::array<float, 3> direction{1, 0,
                                   0}; ///< Where it shines: x right, y down, z towards the viewer; unit.
    float fogShare = 1;                ///< Of its strength, what lights the fog; 0: the fog does not see it.
    /// Of a lamp that shines one way: it stands so deep in a hood that nothing nearer than this casts a
    /// shadow in the fog, and the edge of its beam is the sharper for it. 0: only as deep as its light needs.
    float hoodM = 0;
    /// The light itself is seen: a strip's diffuser in its rail, a point's lens. Behind the plane characters
    /// move in it is covered by what stands nearer; in it or in front of it, or carried, by nothing.
    bool seen = false;
    bool operator==(const Lamp&) const = default;
};
/// Number of detailed surface shadow channels. Additional lamps use tiled lighting.
inline constexpr size_t maxLamps = 4;
/// @brief The light of the sky when it is not the level's own: a sun or a moon that moves and changes as a
/// day passes. It lights the rock, the buildings and the models alike and casts their shadows.
/// @details The rock keeps the small shadows of its own detail (shingles, the walls of a tunnel) as it was
/// painted in the level's sun, and the daylight inside caves (Backdrop::daylight) lets the sun in where it
/// let the level's in.
struct SkyLight {
    /// Towards the light: x right, y down, z towards the viewer (any length), as sunlight() gives the
    /// level's.
    std::array<float, 3> towards{-.39262f, -.84197f, .37f};
    float direct = 1;  ///< How strong its light is, as a share of the level's sun (TerrainShading::light).
    float ambient = 1; ///< How strong the ambient light is, as a share of the level's.
    /// The colours of the two, linear; only their hue counts (each is taken at a luma of one).
    std::array<float, 3> directColour{1, 1, 1}, ambientColour{1, 1, 1};
    /// For a light that stands behind the level (towards[2] < 0): the share of its direct light that comes
    /// round to the front, from the same side and height, soft and without cast shadows. It keeps faces
    /// turned to the viewer readable: rock, buildings and models take it alike.
    float front = 0;
    /// The ambient light where it is always night (geometry::DaylightSample::day): how strong, as a share of
    /// the level's, and its colour. Under the level's own light too.
    float night = .35f;
    std::array<float, 3> nightColour{.5f, .64f, 1};
    bool operator==(const SkyLight&) const = default;
};
/// Off allocates nothing. Observe reports the same decisions as On without changing the submission.
enum class Occlusion { Off, Observe, On, Adaptive };
/// Per-frame counters for the optional camera pass. Bytes include the entire reserved capacity.
struct OcclusionWork {
    double cpuMs{};
    size_t candidates{}, hidden{}, cellTests{}, peakBytes{}, overflow{}, hits{}, allocations{};
};

#ifdef PRKOS_INSPECT_VIEW
/// Filled only when requested. All model bounds already include the depth-dependent rise.
struct ViewInspection {
    struct Model {
        std::size_t index;
        std::uint32_t asset;
        std::array<double, 4> box;
        double depth;
        bool shown, shadow;
    };
    std::array<Model, 64> models{};
    std::size_t count{}, omitted{};
    bool requestMask{};
    std::array<std::uint8_t, 160 * 96> coverage{};
    int columns{}, rows{};
};
#endif
/// @brief How a view is drawn. Buildings, models and rock are lit by one light, the level's: its sun
/// (Perspective::sunDeg, as the terrain painter lights the rock: sunlight()) and its ambient light (the
/// rock's, TerrainShading::light), or the sky's (SkyLight), and by the lamps, and shadow each other in it.
struct Appearance {
    View view = View::Lit;
    float relief = 1; ///< How strong the relief of the buildings' material is: 0 lights them as smooth.
    /// The level's view: how far what lies further back is drawn higher, and where its sun stands.
    Perspective perspective{};
    /// The light of the sky instead of the level's sun and ambient light; empty: the level's, as they are.
    std::optional<SkyLight> sky{};
    /// For light from behind, project visible openings onto interiors at this rear wall depth (metres).
    /// Zero disables the projection. Fog density controls scattering between the wall and the front.
    float rearWallM = 0, rearFog = 0;
    /// How the sun's shadows are cast instead of the way its light comes (shadowRay() of an earlier frame's
    /// sky, so that they move in steps while the light goes on evenly); empty: the way it comes. Give the
    /// same to TerrainLayer::prepare(), which paints the rock that casts them.
    std::optional<terrain::paint::ShadowRay> shadowRay{};
    std::vector<Lamp> lamps{}; ///< Every lamp reaching the view adds light.
    /// A soft halo round each point lamp that is seen: for air without fog, which shows none.
    bool lampHalos = true;
    /// The shadows that rock, buildings and models cast on each other in the sun's and the lamps' light, cast
    /// on the GPU (Backdrop): those of the rock and the buildings once and kept while they stay as they are,
    /// those of the models every frame from a few capsules each; off: none.
    bool shadows = true;
    /// The resolution of the shadows: Full at about the screen's, Half at half that in each direction (a
    /// quarter of the texels to cast, softer edges), Quarter at a quarter.
    Detail shadowDetail = Detail::Full;
    /// Keep lamp rays at the selected resolution around this gameplay point, half rate per axis
    /// farther away. Cached sunlight, depth edges and model silhouettes retain their resolution.
    std::optional<WorldPoint> shadowFocus{};
    /// Keep the depth the shadows are cast from while only the light turns. The picture is the same without;
    /// off, everything is cast anew whenever the light turns: to compare with.
    bool keepShadowDepth = true;
    /// While the view zooms, cast the shadows at a resolution that changes in steps and is at most 1.6 times
    /// coarser than the screen's, so that most of them are kept from frame to frame. Once it rests they are
    /// cast at the screen's own. Off: in every frame at the screen's own, all anew.
    bool stepShadowScale = false;
    /// Hand the GPU only those triangles of the buildings that lie near what is drawn. The picture is the
    /// same without; off, all of them are drawn in every pass: to compare with.
    bool nearBuildings = true;
    Occlusion occlusion = Occlusion::Off;
    int gridColumns = 160;
    int segmentMetres = 2;

#ifdef PRKOS_INSPECT_VIEW
    ViewInspection* inspect{}; ///< Borrowed until draw returns.
#endif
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
    std::span<const Lamp> lamps{};    ///< All lamps, borrowed for the call.
    double rise = Perspective{}.rise; ///< The view's oblique rise (Perspective::rise).
};
/// @return The direction towards a level's sun as the terrain painter lights the rock with it.
std::array<float, 3> sunlight(const Perspective& view);
/// @return How the light of a sky casts its shadows in a level's view: what the renderer casts them with
/// unless Appearance::shadowRay says otherwise.
terrain::paint::ShadowRay shadowRay(const SkyLight& sky, const Perspective& view);
/// @brief What the sun's shadows of a frame took (Appearance::shadows), in texels of their lattice. Counts of
/// work, not of time: how long the GPU takes for a texel of either kind depends on the scene.
struct ShadowWork {
    /// Why the most of it was done, the farthest-reaching reason there was.
    enum class Cause {
        Nothing, ///< All was kept.
        Casters, ///< Rock or buildings came, went or changed.
        Moved,   ///< The view moved on to where nothing was cast yet.
        Light,   ///< The light turned.
        Scale,   ///< The resolution, or the depths the lattice tells apart, changed.
        First    ///< There was nothing to keep: the first frame, or the textures were made anew.
    } cause = Cause::Nothing;
    size_t depth{};   ///< Cast anew: the depth of rock and buildings.
    size_t rays{};    ///< Cast anew: rays towards the light.
    size_t moved{};   ///< Copied, as the lattice came to lie elsewhere.
    size_t lattice{}; ///< All there are.
};
/// @return "nothing", "casters", ...
const char* causeName(ShadowWork::Cause cause);
/// @brief The triangles of the buildings that were handed to the GPU for a frame, by what for.
struct BuildingWork {
    size_t all{};     ///< Those there are.
    size_t picture{}; ///< For the picture itself.
    size_t depth{};   ///< For the depth shadows are cast from, where it is cast anew.
    size_t skin{};    ///< For the relief of their material, where it comes into view.
};
/// @brief Last-frame CPU elapsed milliseconds. Byte counts are live allocation estimates without driver
/// padding.
struct RenderStats {
    double frameMs{}, fenceMs{};   ///< Pass setup/submission plus compositor enqueue, and optional GPU wait.
    double encodeMs{}, submitMs{}; ///< Profiled acquisition/encoding and CPU fence-submission call.
    size_t textureBytes{}, meshBytes{}, targetBytes{}, draws{};
    size_t shadowBytes{}; ///< Of the targets, the shadow lattice's.
    size_t vertices{};    ///< Submitted triangle-list vertices.
    size_t models{};      ///< Model instances drawn in the view.
    double grassMs{};     ///< CPU time recording both grass layers.
    size_t shadowDraws{}; ///< Draw submissions during castShadows.
    ShadowWork shadows{};
    BuildingWork buildings{};
    OcclusionWork occlusion{};
    LineWork lines{};
};
/// @brief A vertex of the buildings set into the rock (Backdrop::buildings), three to a triangle.
struct BuildingVertex {
    float x{}, y{}; ///< Where it is drawn, level metres (prkos::buildings::MeshVertex).
    float depthM{}; ///< How far behind the buildings' front it lies, metres.
    /// The surface's normal (x right, y down, z towards the viewer) times 127, and how much of the level's
    /// light gets there (prkos::buildings::openness), 1..127, below zero on what is `thin`; zero on a
    /// fitting.
    std::array<std::int8_t, 4> normal{};
    /// The minerals and the sediment on it where it meets the rock (prkos/procgen/terrainContact/shell.hpp),
    /// then the clean ceramic of a window and how far across the groove round it the place lies
    /// (prkos::buildings::MeshVertex::clean, groove), 0..255 each. On a fitting, which is a lamp's metal or
    /// glass: how much of the light gets there, twice the high byte of its number and one more for glass,
    /// 255, the low byte.
    std::array<std::uint8_t, 4> settled{};
    bool operator==(const BuildingVertex&) const = default;
};
/// @brief What a lamp cast into the buildings is made of and how it burns, by its number
/// (prkos::buildings::Fitting::number). Colours are linear.
struct FixtureLook {
    std::array<float, 3> metal{};
    float metalRoughness = 1;
    std::array<float, 3> glass{};
    float glassRoughness = 1;
    std::array<float, 3> light{}; ///< The colour of the light it gives.
    float fresnel{};              ///< How bright the edge of its glass is, 0 to 1.
    float metallic{};
    float burning{}; ///< 0, off, to 1.
    std::array<float, 2> unused{};
    bool operator==(const FixtureLook&) const = default;
};
/// Borrowed premultiplied images. The optional cover is sampled in the final viewport pass,
/// before adding the foreground. An adaptive cover has a page table, a dense one has none.
struct AtmosphereLayer {
    SDL_GPUTexture* image{};
    SDL_GPUTexture* foreground{};
    SDL_GPUTexture* cover{};
    SDL_GPUTexture* pages{};
    std::array<float, 4> mapping{}; ///< Pixel centre to logical mask cell, scale then offset.
    std::array<float, 4> wall{};    ///< Optional preview box in viewport pixels.
    float opacity{};
    bool sdf{};
    explicit operator bool() const {
        return image != nullptr;
    }
};
/// @brief The level a view shows: the rock (the tiles of TerrainLayer::prepare, TerrainLayer::quads, in
/// order), the daylight inside its caves, and the buildings set into the rock.
struct Backdrop {
    std::span<const TerrainQuad> rock; ///< The terrain.
    /// How much of the sky and the sun reaches each point (prkos/geometry/daylight.hpp, for a level
    /// prkos::LevelDaylight): the models take the level's ambient light times its sky and the sun times its
    /// sun, looked up where they lie in the plane of the level; the rock was painted with it. Null: all of it
    /// everywhere. Uploaded when it is another object than the last frame's.
    std::shared_ptr<const geometry::Daylight> daylight{};
    /// What the buildings set into the terrain take of the rock (prkos::buildings::cutField()): no tile draws
    /// it, nor casts shadows with it. The terrain the tiles were painted from is not changed. Null: none.
    /// Uploaded when it is another object than the last frame's.
    std::shared_ptr<const buildings::CutField> cut{};
    /// The triangles of those buildings in the order they are drawn (prkos::buildings::extrude()), drawn
    /// after the rock, each pixel only where it lies in front of the rock that is left: the rock covers what
    /// of them lies in it, and the outer edge of their shells where they meet it (the contact the cut
    /// leaves). They cast shadows with the rock, lie in the sun's shadows as it does, and the lamps light
    /// them. Null: none. Uploaded when it is another object than the last frame's.
    std::shared_ptr<const std::vector<BuildingVertex>> buildings{};
    /// Triangles of buildings drawn before the rock, which covers them (prkos::buildings::drawnInFront says
    /// which those are): in the same material and light, without shadows. Null: none.
    std::shared_ptr<const std::vector<BuildingVertex>> buildingsBehind{};
    /// The glass of the two (prkos::buildings::Mesh::glass), each blended over its buildings once they are
    /// drawn; it casts no shadow. Null: none.
    std::shared_ptr<const std::vector<BuildingVertex>> glass{}, glassBehind{};
    /// The looks of the lamps cast into the buildings, by their numbers: at least as many as the triangles
    /// name. Null: none. Uploaded, without the triangles, when it is another object than the last frame's.
    std::shared_ptr<const std::vector<FixtureLook>> fixtures{};
    /// What the buildings are cast from, and the colours of what has settled on them
    /// (terrain::paint::ochre::settling()). Read every frame: a change uploads nothing.
    prkos::buildings::Material buildingMaterial{};
    terrain::paint::ochre::Settling settling{};
    /// Optional viewport-sized, premultiplied GPU image composited between scenery and actors.
    SDL_Texture* behindModels = nullptr;
    /// Low blooms sit in front of actors, with their roots covered by the nearest grass.
    SDL_Texture* beforeFrontGrass = nullptr;
    /// Premultiplied Aether image at its own resolution, in front of actors and behind near plants.
    AtmosphereLayer atmosphere{};
    float layerLight = 1;
    const GrassPass* grass = nullptr;  ///< Optional direct draws on both sides of the characters.
    std::span<const LineSpan> lines{}; ///< On the surfaces of `buildings` (prkos/render/surfaceLines.hpp).
};
/// @brief Owns disposable GPU objects on one borrowed SDL GPU device and renderer.
/// @details Both SDL handles must outlive this object and refer to the same device. What a Backdrop shows is
/// uploaded when it is another object than before; resizing replaces only viewport targets. All calls belong
/// to the graphics thread.
class PainterlyRenderer {
public:
    /// @brief Compile pipelines for a borrowed device.
    /// @param assets The staged assets: their shaders, and the buildings' material (materials/ceramic), read
    /// with the first building drawn; a faulty one is logged and drawn plain.
    /// @pre The renderer is backed by this SDL GPU device and supports RGBA8 plus depth targets.
    /// @throws std::runtime_error if shaders or device capabilities are unavailable.
    PainterlyRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets);
    ~PainterlyRenderer();
    PainterlyRenderer(const PainterlyRenderer&) = delete;
    PainterlyRenderer& operator=(const PainterlyRenderer&) = delete;
    /// @brief Composite the previous picture into the current SDL render target.
    /// @pre The last draw had something to draw, and its level, camera, extent and appearance still match.
    void compositeCached();
    /// Append the posed model capsules intersecting the medium, independently of surface shadow limits.
    void opticalCasters(std::span<const ModelInstance> models, const Bounds& area, double rise,
                        std::vector<aether::ObstacleShape>& out);
    /// @brief Queue a transparent rear-to-front colour pass followed by composition on the SDL renderer.
    /// @param camera Metric centre and positive zoom of the preview.
    /// @param viewport Positive drawable pixel extent, independent of logical window coordinates.
    /// @param appearance Inspection mode, the level's view and sun or the sky's light, relief strength in
    /// [0,1], the lamps.
    /// @param synchronize Wait for the GPU pass only during explicit profiling or verification.
    /// @param level The rock, the buildings set into it and the daylight in its caves.
    /// @param models Models standing in the level (prkos/render/models.hpp), drawn after everything else, in
    /// front of all of it and depth tested among themselves, lit by the same light. They cast their shadows
    /// on the rock, the buildings and each other, from a few capsules that follow their joints.
    /// Instances whose handle is not live or whose palette does not have a matrix for every joint are not
    /// drawn. Borrowed for the call.
    /// @return Stage timings and resource counts. Normal drawing performs no readback or fence wait.
    RenderStats draw(const Camera& camera, const Viewport& viewport, const Appearance& appearance,
                     bool synchronize = false, const Backdrop& level = {},
                     std::span<const ModelInstance> models = {});
    /// @brief Draw models alone, lit by a plain light, without a level: no rock, buildings, shadows or
    /// daylight. The same pipelines and shaders as draw(); the picture replaces the previous one
    /// (compositeCached()) and is composited into the current SDL render target over what is there.
    /// @param synchronize Wait for the GPU, as draw() does.
    /// @param destination If set, draw directly over this viewport-sized RGBA32 GPU target.
    /// This bypasses SDL composition and leaves the cached picture alone.
    RenderStats drawModels(std::span<const ModelInstance> models, const Camera& camera,
                           const Viewport& viewport, const PlainLight& light, bool synchronize = false,
                           SDL_Texture* destination = nullptr);
    /// @brief Upload a model once: its vertices and triangles, and its images decoded (PNG) with mipmaps.
    /// @details Takes about as long as decoding its images (tens of milliseconds for a character with six
    /// 1024 x 1024 maps). Call it when a level or a character loads, never in the frame loop. The renderer
    /// retains the GPU resources, bounds and fitted capsules. Both inputs are borrowed for this call.
    /// @throws std::runtime_error naming the model when it has more than maxModelJoints joints, an index or
    /// a joint out of range, an invalid shadow mapping, or an image that cannot be decoded.
    /// @param shadowJoints Optional shadow capsule owner for each joint. A joint index groups its
    /// vertices under that owner's transform, -1 omits them. Empty fits automatically per joint.
    ModelHandle uploadModel(const model::Model& model, std::span<const int> shadowJoints = {});
    /// Upload the images of one shared material for ModelInstance::maps. Release with releaseModel.
    ModelHandle uploadMaps(const model::Model& material);
    /// @brief Free a model's GPU resources (once the GPU no longer uses them). Its handle is not used again;
    /// releasing a handle that is not live does nothing.
    void releaseModel(ModelHandle model);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
