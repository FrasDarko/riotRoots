#include "gpuResources.hpp"
#include "modelPass.hpp"
#include "paintLayout.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <cstdlib>
#include <future>
#include <optional>
#include <set>
namespace prkos::paint {
namespace {
using Canvas = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
double since(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
struct Geometry {
    std::shared_ptr<const void> identity;
    bool facade{};
    Mesh mesh;
    PaintPartition partition;
    Buffer buffer;
    std::uint32_t count{}; ///< Its vertices, the parity mask's first.
    size_t bytes{};
    organic::Bounds bounds{};
    std::uint64_t present{}, lastVisible{};
    std::bitset<size_t(Material::Count)> needed;
};
// Terrain tiles: no vertex buffer (terrain.vert makes the quad) and no stencil.
Pipeline rockPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                      SDL_GPUTextureFormat stencil) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(false);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = stencil;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create terrain pipeline");
    return result;
}
// The depth of the rock left where buildings are set into it (rockCut.frag), of the screen: no colour.
Pipeline rockCutPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                         SDL_GPUTextureFormat stencil) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(true);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = stencil;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create rock depth pipeline");
    return result;
}
// The vertex attributes of BuildingVertex (building.vert).
const std::array<SDL_GPUVertexAttribute, 3> buildingAttributes{{
    {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(BuildingVertex, x)},
    {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(BuildingVertex, colour)},
    {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(BuildingVertex, normal)},
}};
const SDL_GPUVertexBufferDescription buildingBuffer{0, sizeof(BuildingVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX,
                                                    0};
static_assert(sizeof(BuildingVertex) == 20 && offsetof(BuildingVertex, depthM) == 8);
// The buildings set into the rock (building.vert): in their own order, each pixel where it lies in front of
// the rock's depth, which they leave as it is.
Pipeline buildingPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                          SDL_GPUTextureFormat stencil) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_input_state = {&buildingBuffer, 1, buildingAttributes.data(),
                               Uint32(buildingAttributes.size())};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(false);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = stencil;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS; // the rock wins a tie
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create building pipeline");
    return result;
}
// The vertex attributes of prkos::paint::Vertex (casting.vert).
const std::array<SDL_GPUVertexAttribute, 4> vertexAttributes{{
    {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, x)},
    {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, tx)},
    {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, capShift)},
    {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(Vertex, depth)},
}};
const SDL_GPUVertexBufferDescription vertexBuffer{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
// How a pass of the shadow lattice uses its depth and stencil: not at all (a value per texel), the
// depth test of rock tiles or of the buildings set into the rock, the parity mask of a casting or room and
// its depth clipped to it, or that mask cleared of all depth (a room dug into the rock: Cut).
enum class LatticeUse { Texels, Rock, Building, Mask, Clip, Cut };
// The passes of the shadow lattice: one value per texel into a target of `format`, no blending.
Pipeline latticePipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                         SDL_GPUTextureFormat format, LatticeUse use = LatticeUse::Texels,
                         SDL_GPUTextureFormat depthStencil = SDL_GPU_TEXTUREFORMAT_INVALID) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    SDL_GPUColorTargetDescription target{};
    target.format = format;
    // The parity pass has no colour writes.
    target.blend_state.enable_color_write_mask = use == LatticeUse::Mask;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    const bool mesh = use == LatticeUse::Mask || use == LatticeUse::Clip || use == LatticeUse::Cut;
    if (mesh) {
        info.vertex_input_state = {&vertexBuffer, 1, vertexAttributes.data(),
                                   Uint32(vertexAttributes.size())};
    } else if (use == LatticeUse::Building) {
        info.vertex_input_state = {&buildingBuffer, 1, buildingAttributes.data(),
                                   Uint32(buildingAttributes.size())};
    }
    if (use != LatticeUse::Texels) {
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = depthStencil;
    }
    auto& ds = info.depth_stencil_state;
    if (use != LatticeUse::Texels && use != LatticeUse::Mask) {
        // the nearest depth stays; a cut leaves none
        ds.enable_depth_test = true;
        ds.enable_depth_write = true;
        ds.compare_op = use == LatticeUse::Cut ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_LESS;
    }
    if (mesh) {
        const bool mask = use == LatticeUse::Mask;
        ds.enable_stencil_test = true;
        ds.compare_mask = 1;
        ds.write_mask = mask ? 1 : 0;
        ds.front_stencil_state = {
            SDL_GPU_STENCILOP_KEEP, mask ? SDL_GPU_STENCILOP_INVERT : SDL_GPU_STENCILOP_KEEP,
            SDL_GPU_STENCILOP_KEEP, mask ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_EQUAL};
        ds.back_stencil_state = ds.front_stencil_state;
    }
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create shadow pipeline");
    return result;
}
/// A render pass into the part of `texture` in use, cleared to `clear`, with `depthStencil` cleared to far
/// and zero if given (and kept for a later pass if `keep`).
SDL_GPURenderPass* latticePass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* texture, int w, int h, float clear,
                               SDL_GPUTexture* depthStencil = nullptr, bool keep = false) {
    SDL_GPUColorTargetInfo target{};
    target.texture = texture;
    target.clear_color = {clear, 0, 0, 0};
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = depthStencil;
    depth.clear_depth = 1;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = keep ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
    depth.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    depth.stencil_store_op = depth.store_op;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, depthStencil ? &depth : nullptr);
    const SDL_GPUViewport viewport{0, 0, float(w), float(h), 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    return pass;
}
Pipeline pipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                  SDL_GPUTextureFormat stencil, bool mask) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_input_state = {&vertexBuffer, 1, vertexAttributes.data(), Uint32(vertexAttributes.size())};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(mask);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = stencil;
    auto& ds = info.depth_stencil_state;
    ds.enable_stencil_test = true;
    ds.compare_mask = 1;
    ds.write_mask = mask ? 1 : 0;
    ds.front_stencil_state = {
        SDL_GPU_STENCILOP_KEEP, mask ? SDL_GPU_STENCILOP_INVERT : SDL_GPU_STENCILOP_KEEP,
        SDL_GPU_STENCILOP_KEEP, mask ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_EQUAL};
    ds.back_stencil_state = ds.front_stencil_state;
    ds.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create casting pipeline");
    return result;
}
} // namespace
struct PainterlyRenderer::Impl {
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path assets;
    std::filesystem::path materialFolder;
    Catalog catalog;
    SkinLibrary skins;
    /// An image set a skin brings, on the GPU. It is decoded when a visible room first uses it.
    struct Replacement {
        SurfaceMaps maps;
        Registration registration;
        std::uint64_t used{};    ///< The last frame a visible batch was drawn with it.
        double texelsPerMetre{}; ///< The detail it was loaded at (texelsPerMetre below).
    };
    std::map<std::string, Replacement> replacements; ///< By SkinTexture::key.
    std::vector<Replacement*> resident;              ///< By index into skins.textures; null until loaded.
    std::vector<std::uint64_t> wanted;               ///< By index: the last frame a visible batch used it.
    std::set<std::string> failed;                    ///< Keys that could not be loaded, until a reload.
    /// Repeating surfaces load at no more than this many texels per metre: 256 at Detail::Full, which the
    /// view never needs more than. Maps loaded at another detail stay on screen until reloaded.
    double texelsPerMetre = 256 * detailScale(Appearance{}.detail);
    /// Resident image sets beyond this are released, the least recently used first.
    static constexpr size_t replacementBudget = 256 * 1024 * 1024;
    std::array<std::string, size_t(Material::Count)> revisions{};
    /// Collect source timestamps only on startup and explicit reload.
    std::string revision(const Registration& d) const {
        std::string stamp;
        for (const auto& [channel, file] : d.maps) {
            std::error_code error;
            const auto time = std::filesystem::last_write_time(materialFolder / file, error);
            stamp += file + std::to_string(time.time_since_epoch().count());
        }
        return stamp;
    }
    SDL_GPUTextureFormat stencilFormat;
    Pipeline mask, paint, solid, roomPaint, rock;
    Sampler rockSampler, nearestSampler;
    Texture noTexture; ///< Bound in the place of the textures a rock tile does not have.
    /// The daylight of the level (Backdrop::daylight) as an RG texture, and the field it was uploaded from.
    Texture daylight;
    std::shared_ptr<const geometry::Daylight> daylightShown;
    Pipeline rockDepth, castingMask, castingDepth, castingCut, shadowMin, shadowMarch, shadowSoften,
        lampMarch, lampSoften;
    /// The buildings set into the rock (Backdrop::cut, Backdrop::buildings): the rock's depth they are drawn
    /// against, their triangles, and the depth of these in the shadow lattice; the field of what they take
    /// (four floats a texel: the distance to the cut, the depth, the distance to the envelope), their
    /// vertices, and the objects these were uploaded from.
    Pipeline rockCut, buildingPaint, buildingDepth;
    Texture cut;
    std::shared_ptr<const buildings::CutField> cutShown;
    Buffer buildingVertices;
    Uint32 buildingCount{};
    std::shared_ptr<const std::vector<BuildingVertex>> buildingsShown;
    /// The shadow lattice, cast every frame (castShadows) from the depth of the rock, the rooms and castings
    /// and the buildings: that depth, the nearest depth of its 4 x 4 and 16 x 16 blocks, the texels in the
    /// sun's shadow and in each lamp's (a channel each), each softened, and the depth and stencil its depth
    /// pass tests. The textures have room to spare, so that panning and zooming seldom replace them; w x h
    /// texels are in use. Models cast into it too; they are thin where all else is solid behind its nearest
    /// depth, so where one is nearest `back` holds the depth of its back faces (made with the first model
    /// that casts a shadow).
    struct Lattice {
        Texture depth, min4, min16, hits, soft, lampHits, lampSoft, depthStencil, back;
        int capacityW{}, capacityH{}, w{}, h{};
        double x0{}, y0{}, perMetre{}; ///< Its corner in level metres; texels per metre.
        /// How the sun casts the shadows (TerrainShading::shadowRay): the ray, its bias; the nearest depth
        /// there is and the longest shadow, in the terrain's units.
        std::array<float, 4> ray{};
        double nearest{}, reach{};
        double unitsPerMetre{24}, frontZ{}; ///< The terrain's units, and the depth of the rooms' fronts.
        bool planned{};                     ///< planShadows() chose to cast them in this frame.
        bool cast{};                        ///< Cast in this frame.
        bool lampsCast{};                   ///< The lamps' shadows too.
        /// The depths the depth pass tells apart: from somewhat nearer than the nearest, so many units.
        static constexpr double span = 8192;
        /// At most so many texels per unit of the terrain: one per pixel up to 192 pixels per metre, past the
        /// game's closest view of a 1920 pixel window.
        static constexpr double finest = 8;
        /// The softening (shadowSoften.frag) reaches so many texels on every side: an edge about as soft on
        /// the screen as the painter's at half the screen's resolution.
        static constexpr int soften = 3;
        double zLo() const {
            return nearest - 64;
        }
        size_t bytes(size_t depthStencilTexel) const {
            const auto area = [](int a, int b) { return size_t(a) * size_t(b); };
            return area(capacityW, capacityH) * (14 + depthStencilTexel + (back ? 2 : 0)) +
                   area(capacityW / 4 + 1, capacityH / 4 + 1) * 4 +
                   area(capacityW / 16 + 1, capacityH / 16 + 1) * 4;
        }
    } lattice;
    std::vector<Lamp> lamps;         ///< Those lighting this frame (chooseLamps).
    double rise{}, gameplayDepthM{}; ///< The frame's perspective.
    /// The uploaded models and their pipelines, made with the first model (uploadModel).
    std::unique_ptr<ModelPass> modelPass;
    /// This frame's model instances (placeModels): those in the view, and those that cast shadows into it.
    /// Borrowed from draw()'s argument for the call.
    std::vector<const ModelInstance*> modelsShown, modelsCasting;
    bool background;
    DrawLayout layout;
    std::vector<Batch> cropped;
    std::uint64_t frameNumber{};
    using Slots = std::bitset<size_t(Material::Count)>;
    Slots available;
    std::array<double, size_t(Material::Count)> loadedAt{}; ///< The detail each catalog map was loaded at.
    std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> materials;
    std::optional<LayerMaps> layerMaps; ///< The layered pack's shared layers, loaded with the room pipeline.
    std::map<const void*, Geometry> cache;
    Perspective perspective; ///< The view the cached room meshes were prepared for.
    struct Placement {
        const Geometry* geometry;
        WorldPoint offset;
        bool rear;
        double scale;
        const Instance* source;
        bool shown; ///< In the view; otherwise only beyond it, casting shadows into it.
    };
    std::vector<Placement> placements;
    Canvas canvas{nullptr, SDL_DestroyTexture};
    Texture stencil;
    SDL_GPUTexture* colorTarget{}; // Borrowed from canvas, for offscreen native GPU passes only.
    int width{}, height{};
    struct Loaded {
        std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> maps;
        std::vector<std::pair<std::string, Replacement>> sets{};
        std::vector<std::string> failures{}; ///< Keys of image sets that could not be loaded.
        RenderStats timing;
        std::vector<std::string> diagnostics{};
        double density{}; ///< The texels per metre repeating surfaces were loaded at.
    };
    // Declared last so a worker finishes before catalog data, textures or device can be released.
    std::future<Loaded> loading;
    Impl(SDL_GPUDevice* dev, SDL_Renderer* ren, const std::filesystem::path& folder, bool async,
         DrawLayout order)
        : device(dev), renderer(ren), assets(folder),
          materialFolder(std::getenv("PRKOS_MATERIALS_DIR")
                             ? std::filesystem::path(std::getenv("PRKOS_MATERIALS_DIR"))
                             : folder / "materials"),
          catalog(loadCatalog(materialFolder / "catalog.json")), background(async), layout(order) {
        reloadSkins();

        stencilFormat =
            SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, SDL_GPU_TEXTURETYPE_2D,
                                         SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                ? SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT
                : SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
        const auto vert =
            loadShader(dev, folder / "shaders" / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto parity =
            loadShader(dev, folder / "shaders" / "parity.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
        const auto frag =
            loadShader(dev, folder / "shaders" / "casting.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 2);
        mask = pipeline(dev, vert.get(), parity.get(), stencilFormat, true);
        solid = pipeline(dev, vert.get(), parity.get(), stencilFormat, false);
        paint = pipeline(dev, vert.get(), frag.get(), stencilFormat, false);
        const auto shaders = folder / "shaders";
        const auto tileVertex =
            loadShader(dev, shaders / "terrain.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        rock = rockPipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "terrain.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 3).get(),
            stencilFormat);
        rockCut = rockCutPipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "rockCut.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 2).get(),
            stencilFormat);
        const auto buildingVertex =
            loadShader(dev, shaders / "building.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        buildingPaint = buildingPipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "building.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1).get(),
            stencilFormat);
        buildingDepth = latticePipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "modelDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Building, stencilFormat);
        const auto texelVertex =
            loadShader(dev, shaders / "fullscreen.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
        const auto fragment = [&](const char* name, unsigned samplers) {
            return loadShader(dev, shaders / name, SDL_GPU_SHADERSTAGE_FRAGMENT, samplers, 1);
        };
        rockDepth = latticePipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "rockDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 2).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Rock, stencilFormat);
        castingMask = latticePipeline(dev, vert.get(), parity.get(), SDL_GPU_TEXTUREFORMAT_R32_FLOAT,
                                      LatticeUse::Mask, stencilFormat);
        castingDepth = latticePipeline(
            dev, vert.get(),
            loadShader(dev, shaders / "castingDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Clip, stencilFormat);
        castingCut = latticePipeline(
            dev, vert.get(),
            loadShader(dev, shaders / "castingCut.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Cut, stencilFormat);
        shadowMin = latticePipeline(dev, texelVertex.get(), fragment("shadowMin.frag.spv", 1).get(),
                                    SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        shadowMarch = latticePipeline(dev, texelVertex.get(), fragment("shadowMarch.frag.spv", 4).get(),
                                      SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        const auto soften = fragment("shadowSoften.frag.spv", 1);
        shadowSoften = latticePipeline(dev, texelVertex.get(), soften.get(), SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        lampMarch = latticePipeline(dev, texelVertex.get(), fragment("lampMarch.frag.spv", 4).get(),
                                    SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        lampSoften =
            latticePipeline(dev, texelVertex.get(), soften.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        rockSampler = {SDL_CreateGPUSampler(dev, &sampler), {dev}};
        requireGpu(bool(rockSampler), "Create terrain sampler");
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
        nearestSampler = {SDL_CreateGPUSampler(dev, &sampler), {dev}};
        requireGpu(bool(nearestSampler), "Create nearest sampler");
        size_t bytes = 0;
        noTexture = uploadTexture(dev, {0, 0, 0, 0}, 1, 1, false, bytes, 0, false);
    }
    /// The level's light (TerrainShading::light): the rock's, or without rock the terrain's own default.
    static std::array<float, 4> levelLight(const Backdrop& rock) {
        for (const auto tiles : {rock.behind, rock.front}) {
            for (const auto& tile : tiles) {
                return tile.shading->light();
            }
        }
        return defaultLevelLight();
    }
    /// Choose the lamps that light this frame: the first maxLamps of `candidates` that are on and reach
    /// `view` (a surface a lamp lights is drawn at most its reach x (1 + rise) from it), in the level's view
    /// `seen`.
    void chooseLamps(std::span<const Lamp> candidates, const Perspective& seen, const organic::Bounds& view) {
        lamps.clear();
        rise = seen.rise;
        gameplayDepthM = seen.gameplayDepthM();
        for (const Lamp& lamp : candidates) {
            const double r = lamp.reachM * (1 + rise);
            if (lamp.strength > 0 && lamp.reachM > 0 && lamps.size() < maxLamps &&
                lamp.position.x > view.left - r && lamp.position.x < view.right + r &&
                lamp.position.y > view.top - r && lamp.position.y < view.bottom + r) {
                lamps.push_back(lamp);
            }
        }
    }
    /// The depth the lamps hang at, the plane characters move in, in the terrain's units.
    double lampDepth() const {
        return lattice.frontZ + gameplayDepthM * lattice.unitsPerMetre;
    }
    /// The lattice as the lighting shaders take it (shadow.glsl), in a frame whose metres are level metres
    /// less `offset`, over `scale`: its corner, its texels per metre, 1 when cast; its texels in use, 1 when
    /// the lamps' shadows are cast.
    std::array<float, 8> latticeBlock(WorldPoint offset, double scale) const {
        const auto& l = lattice;
        return {float((l.x0 - offset.x) / scale),
                float((l.y0 - offset.y) / scale),
                float(l.perMetre * scale),
                l.cast ? 1.f : 0.f,
                float(l.w),
                float(l.h),
                l.lampsCast ? 1.f : 0.f,
                0};
    }
    /// The lamps lighting this frame as lamp.glsl takes them, in the frame latticeBlock() describes: the
    /// view's rise, one over the terrain's units per metre there, their number; then for each where it is
    /// drawn, its depth, its reach, and its colour times its strength.
    std::array<float, 36> lampBlock(WorldPoint offset, double scale) const {
        std::array<float, 36> block{float(rise), float(1 / (lattice.unitsPerMetre * scale)),
                                    float(lamps.size())};
        for (size_t i = 0; i < lamps.size(); ++i) {
            const Lamp& lamp = lamps[i];
            float* at = &block[4 + 8 * i];
            at[0] = float((lamp.position.x - offset.x) / scale);
            at[1] = float((lamp.position.y - offset.y) / scale);
            at[2] = float(lampDepth());
            at[3] = float(lamp.reachM / scale);
            for (size_t c = 0; c < 3; ++c) {
                at[4 + c] = lamp.colour[c] * lamp.strength;
            }
        }
        return block;
    }
    /// The daylight as casting.frag takes it, in the frame latticeBlock() describes: its first node, its
    /// nodes per metre, 1 when there is one; its nodes across and down, how much lower than where it lies a
    /// room is drawn (walkFrontM), and how far above itself a face running back from an upper edge looks
    /// up its light.
    std::array<float, 8> daylightBlock(WorldPoint offset, double scale) const {
        const auto* d = daylightShown.get();
        if (!d || !daylight) {
            return {};
        }
        return {float((d->corner.x - offset.x) / scale),
                float((d->corner.y - offset.y) / scale),
                float(scale / d->cell),
                1.f,
                float(d->width),
                float(d->height),
                float(walkFrontM / scale),
                float(.3 / scale)};
    }
    /// Upload the daylight when it is another field than the one shown.
    void showDaylight(const std::shared_ptr<const geometry::Daylight>& field, RenderStats& stats) {
        if (field == daylightShown) {
            return;
        }
        daylight = {};
        daylightShown = field;
        if (field && field->width > 0 && field->height > 0) {
            daylight = uploadPixels(device, field->light.data(), Uint32(field->width), Uint32(field->height),
                                    SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, 2, stats.textureBytes);
        }
    }
    /// Upload what the buildings take of the rock, and their triangles, when they are other objects than
    /// those shown.
    void showBuildings(const Backdrop& backdrop, RenderStats& stats) {
        if (backdrop.cut != cutShown) {
            cut = {};
            cutShown = backdrop.cut;
            if (cutShown && !cutShown->empty()) {
                const auto& f = *cutShown;
                std::vector<float> texels(f.distance.size() * 4);
                for (size_t i = 0; i < f.distance.size(); ++i) {
                    texels[4 * i] = f.distance[i];
                    texels[4 * i + 1] = f.depth[i];
                    texels[4 * i + 2] = f.envelope[i];
                }
                cut = uploadPixels(device, texels.data(), Uint32(f.width), Uint32(f.height),
                                   SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, 16, stats.textureBytes);
            }
        }
        if (cut) {
            stats.textureBytes += size_t(cutShown->width) * size_t(cutShown->height) * 16;
        }
        if (backdrop.buildings != buildingsShown) {
            buildingVertices = {};
            buildingCount = 0;
            buildingsShown = backdrop.buildings;
            if (buildingsShown && !buildingsShown->empty()) {
                buildingVertices = uploadBuffer(device, std::as_bytes(std::span{*buildingsShown}),
                                                SDL_GPU_BUFFERUSAGE_VERTEX);
                buildingCount = Uint32(buildingsShown->size());
            }
        }
        stats.meshBytes += size_t(buildingCount) * sizeof(BuildingVertex);
    }
    /// How far behind the buildings' front the rock's face may lie and still cover some of the contact,
    /// metres: rock at the front covers the whole band, rock this far back none of it.
    static constexpr double contactReachM = .75;
    /// The cut as terrainCut.glsl takes it: the field's first texel, its texels per metre, 1 when there is
    /// one; its texels across and down, the depth of the buildings' front and the terrain's units per metre;
    /// the view's rise, how much lower than where they lie buildings are drawn, contactReachM.
    std::array<float, 12> cutBlock() const {
        if (!cut) {
            return {};
        }
        const auto& f = *cutShown;
        return {float(f.origin.x), float(f.origin.y), float(f.perMetre),     1,
                float(f.width),    float(f.height),   float(lattice.frontZ), float(lattice.unitsPerMetre),
                float(rise),       float(walkFrontM), float(contactReachM),  0};
    }
    SDL_GPUTextureSamplerBinding cutBinding() const {
        return {cut ? cut.get() : noTexture.get(), nearestSampler.get()};
    }
    /// Draw the triangles of the buildings with the bound pipeline (building.vert), in a target whose centre
    /// and scale `frame` holds, its depths from `zLo` on.
    void drawBuildingTriangles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                               const std::array<float, 4>& frame, double zLo, RenderStats& stats) {
        const std::array<float, 8> place{frame[0],
                                         frame[1],
                                         frame[2],
                                         frame[3],
                                         float(lattice.frontZ),
                                         float(lattice.unitsPerMetre),
                                         float(zLo),
                                         float(1 / Lattice::span)};
        SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
        const SDL_GPUBufferBinding vertices{buildingVertices.get(), 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
        SDL_DrawGPUPrimitives(pass, buildingCount, 1, 0, 0);
        ++stats.draws;
    }
    /// Draw the buildings set into the rock into the active pass (its depth cleared): the depth of the rock
    /// left in front of them first (rockCut.frag, the contact in front of their fronts), then their
    /// triangles in their own order where they lie in front of it, lit by the lamps too, in the shadows
    /// castShadows cast. Depths as the models' (paintModels).
    /// @param light The level's light (levelLight()).
    /// @param sun Towards the level's sun (sunlight()).
    void drawBuildings(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<const TerrainQuad> tiles,
                       const Camera& camera, const Viewport& viewport, const std::array<float, 4>& light,
                       const std::array<float, 3>& sun, RenderStats& stats) {
        const double ppm = camera.pixelsPerMeter(viewport);
        const double zLo = lampDepth() - Lattice::span / 2;
        const std::array<float, 4> frame{float(camera.center.x), float(camera.center.y),
                                         float(2 * ppm / width), float(-2 * ppm / height)};
        SDL_BindGPUGraphicsPipeline(pass, rockCut.get());
        const auto cuts = cutBlock();
        SDL_PushGPUFragmentUniformData(cmd, 1, cuts.data(), sizeof(cuts));
        for (const auto& tile : tiles) {
            const std::array<float, 8> place{frame[0],
                                             frame[1],
                                             frame[2],
                                             frame[3],
                                             float(tile.topLeft.x),
                                             float(tile.topLeft.y),
                                             float(tile.bottomRight.x),
                                             float(tile.bottomRight.y)};
            SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
            const std::array<float, 4> zero{tile.shading->shadowLimits()[1], float(zLo),
                                            float(1 / Lattice::span), 0};
            SDL_PushGPUFragmentUniformData(cmd, 0, zero.data(), sizeof(zero));
            const SDL_GPUTextureSamplerBinding maps[] = {
                {tile.geometry, nearestSampler.get()}, {tile.light, nearestSampler.get()}, cutBinding()};
            SDL_BindGPUFragmentSamplers(pass, 0, maps, 3);
            SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
            ++stats.draws;
        }
        SDL_BindGPUGraphicsPipeline(pass, buildingPaint.get());
        std::array<float, 48> lit{}; // the lattice, the light of the neutral material and the lamps
        std::ranges::copy(latticeBlock({}, 1), lit.begin());
        // What a lamp as strong as the sun adds to a surface facing it: against a face turned to the viewer
        // in full sun as much as on the rock and the rooms (levelLight in surfaceLight.glsl).
        const buildings::MeshVertex front{.normal = {0, 0, 1}, .face = buildings::Face::Front};
        lit[9] = light[1] / std::max(light[0] + light[1] * std::max(sun[2], 0.f), 1e-4f) *
                 buildings::lightness(front, sun);
        lit[10] = light[2];
        std::ranges::copy(lampBlock({}, 1), lit.begin() + 12);
        SDL_PushGPUFragmentUniformData(cmd, 0, lit.data(), sizeof(lit));
        const SDL_GPUTextureSamplerBinding cast[] = {
            {lattice.cast ? lattice.soft.get() : noTexture.get(), nearestSampler.get()},
            {lattice.cast ? lattice.depth.get() : noTexture.get(), nearestSampler.get()},
            {lattice.lampsCast ? lattice.lampSoft.get() : noTexture.get(), nearestSampler.get()}};
        SDL_BindGPUFragmentSamplers(pass, 0, cast, 3);
        drawBuildingTriangles(cmd, pass, frame, zLo, stats);
        stats.vertices += buildingCount;
    }
    /// Make room for a lattice of w x h texels.
    void reserveLattice(int w, int h) {
        auto& l = lattice;
        if (w <= l.capacityW && h <= l.capacityH && size_t(w) * h * 4 >= size_t(l.capacityW) * l.capacityH) {
            return;
        }
        l.capacityW = (w + 63) / 64 * 64;
        l.capacityH = (h + 63) / 64 * 64;
        const auto make = [this](int tw, int th, SDL_GPUTextureFormat format) {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.width = Uint32(tw);
            info.height = Uint32(th);
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            info.format = format;
            info.usage = format == stencilFormat
                             ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET
                             : SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
            requireGpu(bool(texture), "Create shadow lattice");
            return texture;
        };
        l.depth = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.min4 = make(l.capacityW / 4 + 1, l.capacityH / 4 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.min16 = make(l.capacityW / 16 + 1, l.capacityH / 16 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.hits = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.soft = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.lampHits = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.lampSoft = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.depthStencil = make(l.capacityW, l.capacityH, stencilFormat);
        l.back = {};
    }
    /// Give the lattice its `back` (models' back faces), as large as the rest.
    void reserveBack() {
        auto& l = lattice;
        if (l.back) {
            return;
        }
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.width = Uint32(l.capacityW);
        info.height = Uint32(l.capacityH);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.format = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        l.back = {SDL_CreateGPUTexture(device, &info), {device}};
        requireGpu(bool(l.back), "Create shadow lattice");
    }
    size_t stencilBytes() const {
        return stencilFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT ? 4 : 8;
    }
    /// Plan this frame's sun shadows (Appearance::shadows): how the sun casts them, as the terrain painter
    /// does (its step 4: TerrainShading, or without rock prkos::terrain::paint::shadowRay in the level's
    /// view), and where their lattice lies: at the screen's resolution (at most Lattice::finest texels per
    /// unit), fixed in the level, reaching as far beyond the view as the longest shadow on the side of the
    /// light (TerrainLayer::prepare paints the rock there).
    /// @return The part of the level whose rock, rooms and castings cast shadows into the view.
    organic::Bounds planShadows(const Backdrop& backdrop, const Camera& camera, const Viewport& viewport,
                                const Appearance& look, const organic::Bounds& view) {
        auto& l = lattice;
        l.planned = l.cast = l.lampsCast = false;
        const TerrainQuad* lead = nullptr;
        double nearest = INFINITY;
        for (const auto tiles : {backdrop.behind, backdrop.front}) {
            for (const auto& tile : tiles) {
                lead = lead ? lead : &tile;
                nearest = std::min(nearest, double(tile.shading->shadowLimits()[0]));
            }
        }
        // The depths of the frame, which the lamps need too.
        l.unitsPerMetre = lead ? lead->unitsPerMetre : TerrainQuad{}.unitsPerMetre;
        l.frontZ = lead ? lead->frontZ : 0;
        if (!look.shadows) {
            return view;
        }
        if (lead) {
            l.ray = lead->shading->shadowRay();
            l.reach = lead->shading->shadowLimits()[2];
        } else {
            const auto sun = sunlight(look.perspective);
            const auto rays = terrain::paint::shadowRay({sun[0], sun[1], sun[2]}, {0, look.perspective.rise});
            l.ray = {float(rays.step[0]), float(rays.step[1]), float(rays.step[2]), float(rays.bias)};
            l.reach = rays.reach;
        }
        // Nothing in the rooms and the buildings lies in front of their fronts.
        l.nearest = std::min(nearest, l.frontZ);
        const double ppm = camera.pixelsPerMeter(viewport);
        l.perMetre = std::min(ppm, Lattice::finest * l.unitsPerMetre);
        const double reach = l.reach / l.unitsPerMetre;
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        // fixed in the level, so that the shadows stay where they are as the view pans
        const double ix = std::floor((a.x - (l.ray[0] < -.05f ? reach : 0)) * l.perMetre) - 1;
        const double iy = std::floor((a.y - (l.ray[1] < -.05f ? reach : 0)) * l.perMetre) - 1;
        l.w = int(std::ceil((b.x + (l.ray[0] > .05f ? reach : 0)) * l.perMetre) - ix) + 1;
        l.h = int(std::ceil((b.y + (l.ray[1] > .05f ? reach : 0)) * l.perMetre) - iy) + 1;
        l.x0 = ix / l.perMetre;
        l.y0 = iy / l.perMetre;
        l.planned = true;
        return {l.x0, l.x0 + l.w / l.perMetre, l.y0, l.y0 + l.h / l.perMetre};
    }
    /// Choose this frame's model instances: those reaching into the view are drawn, and those reaching into
    /// the shadow lattice (`reach`, planShadows) cast shadows, as near as they are.
    void placeModels(std::span<const ModelInstance> instances, const organic::Bounds& view,
                     const organic::Bounds& reach) {
        modelsShown.clear();
        modelsCasting.clear();
        if (!modelPass) {
            return;
        }
        for (const ModelInstance& instance : instances) {
            const auto extent = modelPass->reach(instance, rise);
            if (!extent) {
                continue;
            }
            const auto& b = extent->drawn;
            const auto meets = [&b](const organic::Bounds& area) {
                return b.right >= area.left && b.left <= area.right && b.bottom >= area.top &&
                       b.top <= area.bottom;
            };
            if (meets(view)) {
                modelsShown.push_back(&instance);
            }
            if (lattice.planned && meets(reach)) {
                modelsCasting.push_back(&instance);
                // the rays need not look nearer than the nearest thing that can shadow them
                // (shadowMarch.frag)
                lattice.nearest =
                    std::min(lattice.nearest, lampDepth() + extent->nearestM * lattice.unitsPerMetre);
            }
        }
    }
    /// The vertex constants that place a mesh drawn at `offset` and `scale` in a view of `w` x `h`
    /// pixels around `centre` (level metres) at `ppm` pixels per metre (casting.vert): the view in the
    /// mesh's own frame, then the depths of its front and of the lattice.
    std::array<float, 8> placement(const Geometry& g, WorldPoint offset, double scale, WorldPoint centre,
                                   double ppm, double w, double h) const {
        const auto& l = lattice;
        return {float((centre.x - offset.x) / scale - g.mesh.origin.x),
                float((centre.y - offset.y) / scale - g.mesh.origin.y),
                float(2 * ppm * scale / w),
                float(-2 * ppm * scale / h),
                float(l.frontZ),
                float(l.unitsPerMetre),
                float(l.zLo()),
                float(1 / Lattice::span)};
    }
    /// Cast the sun's shadows planShadows() planned, for drawRock, paintPart and drawBuildings: step 4 of the
    /// terrain painter on the lattice, from the depth of the rock painted as its surface, of the rooms and
    /// castings placed this frame and of the buildings set into the rock, whichever lies nearest.
    void castShadows(SDL_GPUCommandBuffer* cmd, const Backdrop& backdrop, const Camera& camera,
                     const Viewport& viewport, RenderStats& stats) {
        auto& l = lattice;
        if (!l.planned || (backdrop.behind.empty() && backdrop.front.empty() && placements.empty() &&
                           !buildingCount && modelsCasting.empty())) {
            return;
        }
        reserveLattice(l.w, l.h);
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        // where the view needs shadows: the rays start there (and one texel more for the softening)
        const int vx = std::max(0, int((a.x - l.x0) * l.perMetre) - 3),
                  vy = std::max(0, int((a.y - l.y0) * l.perMetre) - 3);
        const SDL_Rect view{vx, vy, std::min(l.w - vx, int((b.x - a.x) * l.perMetre) + 7),
                            std::min(l.h - vy, int((b.y - a.y) * l.perMetre) + 7)};
        const WorldPoint centre{l.x0 + l.w / 2. / l.perMetre, l.y0 + l.h / 2. / l.perMetre};

        // the depth of the rock, the rooms and castings and the buildings: the nearest stays. A room dug into
        // the rock leaves none of the rock where it is drawn, but the rock laid over it (Backdrop::front)
        // stays. Models keep the depth and stencil for the pass that finds their back faces.
        const bool thin = !modelsCasting.empty();
        auto* pass = latticePass(cmd, l.depth.get(), l.w, l.h, 1e30f, l.depthStencil.get(), thin);
        const auto cuts = cutBlock(); // the rock buildings take casts none
        const auto rockTiles = [&](std::span<const TerrainQuad> tiles) {
            SDL_BindGPUGraphicsPipeline(pass, rockDepth.get());
            for (const auto& tile : tiles) {
                const std::array<float, 8> place{float(centre.x),
                                                 float(centre.y),
                                                 float(2 * l.perMetre / l.w),
                                                 float(-2 * l.perMetre / l.h),
                                                 float(tile.topLeft.x),
                                                 float(tile.topLeft.y),
                                                 float(tile.bottomRight.x),
                                                 float(tile.bottomRight.y)};
                SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
                const std::array<float, 4> zero{tile.shading->shadowLimits()[1], float(l.zLo()),
                                                float(1 / Lattice::span), 0};
                SDL_PushGPUFragmentUniformData(cmd, 0, zero.data(), sizeof(zero));
                SDL_PushGPUFragmentUniformData(cmd, 1, cuts.data(), sizeof(cuts));
                const SDL_GPUTextureSamplerBinding maps[] = {
                    {tile.geometry, nearestSampler.get()}, {tile.light, nearestSampler.get()}, cutBinding()};
                SDL_BindGPUFragmentSamplers(pass, 0, maps, 3);
                SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
                ++stats.draws;
            }
        };
        // each within its parity mask, which the second mask pass clears again
        SDL_SetGPUStencilReference(pass, 1);
        const auto masked = [&](const Placement& p, const Pipeline& within, bool whole) {
            const Geometry& g = *p.geometry;
            if (!g.buffer || g.count <= g.mesh.maskCount) {
                return;
            }
            const auto place = placement(g, p.offset, p.scale, centre, l.perMetre, l.w, l.h);
            SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
            const SDL_GPUBufferBinding vertices{g.buffer.get(), 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
            SDL_BindGPUGraphicsPipeline(pass, castingMask.get());
            SDL_DrawGPUPrimitives(pass, g.mesh.maskCount, 1, 0, 0);
            SDL_BindGPUGraphicsPipeline(pass, within.get());
            if (whole) { // the mask's own triangles cover all of it
                SDL_DrawGPUPrimitives(pass, g.mesh.maskCount, 1, 0, 0);
            } else {
                SDL_DrawGPUPrimitives(pass, g.count - g.mesh.maskCount, 1, g.mesh.maskCount, 0);
            }
            SDL_BindGPUGraphicsPipeline(pass, castingMask.get());
            SDL_DrawGPUPrimitives(pass, g.mesh.maskCount, 1, 0, 0);
            stats.draws += 3;
        };
        rockTiles(backdrop.behind);
        for (const auto& p : placements) {
            if (p.source->facade && p.source->facade->excavation) {
                masked(p, castingCut, true);
            }
        }
        rockTiles(backdrop.front);
        for (const auto& p : placements) {
            masked(p, castingDepth, false);
        }
        if (buildingCount) {
            SDL_BindGPUGraphicsPipeline(pass, buildingDepth.get());
            drawBuildingTriangles(
                cmd, pass,
                {float(centre.x), float(centre.y), float(2 * l.perMetre / l.w), float(-2 * l.perMetre / l.h)},
                l.zLo(), stats);
        }
        const ModelFrame frame{centre,
                               {2 * l.perMetre / l.w, -2 * l.perMetre / l.h},
                               rise,
                               lampDepth(),
                               l.unitsPerMetre,
                               l.zLo(),
                               Lattice::span};
        if (thin) {
            SDL_SetGPUStencilReference(pass, 2);
            modelPass->drawDepth(cmd, pass, modelsCasting, frame, false, stats);
        }
        SDL_EndGPURenderPass(pass);
        // where a model is nearest, the farthest of its back faces behind that: far everywhere else
        if (thin) {
            reserveBack();
            SDL_GPUColorTargetInfo target{};
            target.texture = l.back.get();
            target.clear_color = {65504, 0, 0, 0}; // the largest 16-bit float: solid as far back as there is
            target.load_op = SDL_GPU_LOADOP_CLEAR;
            target.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPUDepthStencilTargetInfo depth{};
            depth.texture = l.depthStencil.get();
            depth.load_op = depth.stencil_load_op = SDL_GPU_LOADOP_LOAD;
            depth.store_op = depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            auto* behind = SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
            const SDL_GPUViewport used{0, 0, float(l.w), float(l.h), 0, 1};
            SDL_SetGPUViewport(behind, &used);
            SDL_SetGPUStencilReference(behind, 2);
            modelPass->drawDepth(cmd, behind, modelsCasting, frame, true, stats);
            SDL_EndGPURenderPass(behind);
        }
        // the nearest depth of its blocks of 4 x 4 and 16 x 16 texels
        const auto pass1 = [&](const Pipeline& pipeline, SDL_GPUTexture* target, int w, int h, float clear,
                               std::initializer_list<SDL_GPUTexture*> sources, std::span<const float> uniform,
                               const SDL_Rect* scissor) {
            auto* p = latticePass(cmd, target, w, h, clear);
            if (scissor) {
                SDL_SetGPUScissor(p, scissor);
            }
            SDL_BindGPUGraphicsPipeline(p, pipeline.get());
            std::vector<SDL_GPUTextureSamplerBinding> maps;
            for (auto* source : sources) {
                maps.push_back({source, nearestSampler.get()});
            }
            SDL_BindGPUFragmentSamplers(p, 0, maps.data(), Uint32(maps.size()));
            SDL_PushGPUFragmentUniformData(cmd, 0, uniform.data(), Uint32(uniform.size_bytes()));
            SDL_DrawGPUPrimitives(p, 3, 1, 0, 0);
            SDL_EndGPURenderPass(p);
            ++stats.draws;
        };
        // a shadow softened into `soft`, along the rows into it and then along the columns back into `hits`,
        // which then trade places
        const auto soften = [&](const Pipeline& pipeline, Texture& hits, Texture& soft) {
            for (const float axis : {0.f, 1.f}) {
                pass1(pipeline, (axis == 0 ? soft : hits).get(), l.w, l.h, 0,
                      {(axis == 0 ? hits : soft).get()},
                      std::array<float, 4>{float(l.w), float(l.h), float(Lattice::soften), axis}, &view);
            }
            std::swap(hits, soft);
        };
        const int w4 = (l.w + 3) / 4, h4 = (l.h + 3) / 4;
        pass1(shadowMin, l.min4.get(), w4, h4, 1e30f, {l.depth.get()},
              std::array<float, 4>{float(l.w), float(l.h), 0, 0}, nullptr);
        pass1(shadowMin, l.min16.get(), (w4 + 3) / 4, (h4 + 3) / 4, 1e30f, {l.min4.get()},
              std::array<float, 4>{float(w4), float(h4), 0, 0}, nullptr);
        // the rays, one texel per step towards the light, and their softened shadow
        const double perUnit = l.perMetre / l.unitsPerMetre;
        const std::array<float, 12> march{l.ray[0],   l.ray[1],         float(l.ray[2] / perUnit),
                                          l.ray[3],   float(l.nearest), float(std::ceil(l.reach * perUnit)),
                                          float(l.w), float(l.h),       thin ? 1.f : 0.f};
        SDL_GPUTexture* back = thin ? l.back.get() : noTexture.get();
        pass1(shadowMarch, l.hits.get(), l.w, l.h, 0, {l.depth.get(), l.min4.get(), l.min16.get(), back},
              march, &view);
        soften(shadowSoften, l.hits, l.soft);
        l.cast = true;
        // the lamps': a ray from each texel to each lamp within its reach, a channel each
        if (!lamps.empty()) {
            std::array<float, 28> towards{l.ray[3],    float(l.nearest),      float(l.w),
                                          float(l.h),  float(1 / l.perMetre), float(1 / l.unitsPerMetre),
                                          float(rise), float(lamps.size())};
            for (size_t i = 0; i < lamps.size(); ++i) {
                towards[8 + 4 * i] = float((lamps[i].position.x - l.x0) * l.perMetre);
                towards[9 + 4 * i] = float((lamps[i].position.y - l.y0) * l.perMetre);
                towards[10 + 4 * i] = float(lampDepth());
                towards[11 + 4 * i] = lamps[i].reachM;
            }
            towards[24] = thin ? 1.f : 0.f;
            pass1(lampMarch, l.lampHits.get(), l.w, l.h, 0,
                  {l.depth.get(), l.min4.get(), l.min16.get(), back}, towards, &view);
            soften(lampSoften, l.lampHits, l.lampSoft);
            l.lampsCast = true;
        }
        stats.targetBytes += l.bytes(stencilBytes());
    }
    /// Draw rock tiles into the active pass, lit by the level's sun in the shadows castShadows cast, and by
    /// the lamps in theirs, as the rooms are.
    void drawRock(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<const TerrainQuad> tiles,
                  const Camera& camera, const Viewport& viewport, RenderStats& stats) {
        SDL_BindGPUGraphicsPipeline(pass, rock.get());
        // the lattice and the lamps, in level metres
        std::array<float, 44> light{};
        std::ranges::copy(latticeBlock({}, 1), light.begin());
        std::ranges::copy(lampBlock({}, 1), light.begin() + 8);
        SDL_PushGPUFragmentUniformData(cmd, 0, light.data(), sizeof(light));
        const auto cuts = cutBlock(); // what the buildings take is not drawn
        SDL_PushGPUFragmentUniformData(cmd, 2, cuts.data(), sizeof(cuts));
        const TerrainShading* pushed = nullptr;
        const double ppm = camera.pixelsPerMeter(viewport);
        for (const auto& tile : tiles) {
            if (tile.shading != pushed) {
                SDL_PushGPUFragmentUniformData(cmd, 1, tile.shading->block.data(),
                                               sizeof(tile.shading->block));
                pushed = tile.shading;
            }
            const std::array<float, 8> place{float(camera.center.x),    float(camera.center.y),
                                             float(2 * ppm / width),    float(-2 * ppm / height),
                                             float(tile.topLeft.x),     float(tile.topLeft.y),
                                             float(tile.bottomRight.x), float(tile.bottomRight.y)};
            SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
            const auto bound = [this](SDL_GPUTexture* texture) {
                return SDL_GPUTextureSamplerBinding{texture, rockSampler.get()};
            };
            const auto shadow = [this](const Texture& texture) {
                return SDL_GPUTextureSamplerBinding{lattice.cast ? texture.get() : noTexture.get(),
                                                    nearestSampler.get()};
            };
            const SDL_GPUTextureSamplerBinding maps[] = {
                bound(tile.geometry),
                bound(tile.light),
                bound(tile.material),
                shadow(lattice.soft),
                shadow(lattice.depth),
                {lattice.lampsCast ? lattice.lampSoft.get() : noTexture.get(), nearestSampler.get()},
                cutBinding()};
            SDL_BindGPUFragmentSamplers(pass, 0, maps, 7);
            SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
            ++stats.draws;
            stats.vertices += 6;
        }
    }
    void reloadSkins() {
        RenderStats uploads;
        if (loading.valid()) {
            publish(loading.get(), uploads);
        }
        auto next = loadSkins(materialFolder, catalog);
        // Image sets load when a visible room first uses them (prepare). Keep the ones the new library
        // still registers, and try again those that failed: their files may have been fixed.
        std::erase_if(replacements, [&](const auto& item) {
            return std::ranges::find(next.textures, item.first, &SkinTexture::key) == next.textures.end();
        });
        failed.clear();
        for (size_t i = 0; i < revisions.size(); ++i) {
            auto stamp = revision(catalog[i]);
            if (available.test(i) && stamp != revisions[i]) {
                try {
                    materials[i] = loadMaps(device, materialFolder, catalog[i], uploads, texelsPerMetre);
                    loadedAt[i] = texelsPerMetre;
                } catch (const std::exception& e) {
                    next.diagnostics.push_back(catalog[i].id + ": " + e.what());
                    continue;
                }
            }
            revisions[i] = std::move(stamp);
        }
        skins = std::move(next);
        wanted.assign(skins.textures.size(), 0);
        index();
        if (layerMaps) {
            layerMaps.reset();
            loadLayerMaps(uploads);
        }
    }
    void loadLayerMaps(RenderStats& stats) {
        try {
            layerMaps = loadLayers(device, materialFolder, skins.layers, stats);
        } catch (const std::exception& e) {
            skins.diagnostics.push_back(std::string("Layered material pack: ") + e.what());
            layerMaps = loadLayers(device, materialFolder, {}, stats);
        }
    }
    // Point each registered image set at its resident GPU copy, if it has one.
    void index() {
        resident.assign(skins.textures.size(), nullptr);
        for (size_t i = 0; i < skins.textures.size(); ++i) {
            const auto it = replacements.find(skins.textures[i].key);
            if (it != replacements.end()) {
                resident[i] = &it->second;
            }
        }
    }
    void want(int texture) {
        wanted[size_t(texture)] = frameNumber;
        if (auto* set = resident[size_t(texture)]) {
            set->used = frameNumber;
        }
    }
    const SkinFinish& finish(const Instance& source, const Batch& batch) const {
        static const std::string standard = "foundry-steel";
        auto role = batch.role;
        if (!source.facade) {
            switch (batch.material) {
            case Material::Deck:
                role = SkinRole::Floor;
                break;
            case Material::Brass:
                role = SkinRole::Trim;
                break;
            case Material::Rivet:
            case Material::Saddle:
            case Material::Foot:
                role = SkinRole::Detail;
                break;
            default:
                break;
            }
        }
        return skins.finish(source.skinNames.empty() ? standard : source.skinNames.at(batch.element), role,
                            source.variation);
    }
    void ensureRoomPipeline(RenderStats& stats) {
        if (roomPaint) {
            return;
        }
        const auto vertex =
            loadShader(device, assets / "shaders" / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto fragment =
            loadShader(device, assets / "shaders" / "room.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 12, 2);
        roomPaint = pipeline(device, vertex.get(), fragment.get(), stencilFormat, false);
        loadLayerMaps(stats);
    }
    void resize(int w, int h) {
        if (w == width && h == height) {
            return;
        }
        Canvas next{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h),
                    SDL_DestroyTexture};
        requireGpu(bool(next), "Create painterly canvas");
        requireGpu(SDL_SetTextureBlendMode(next.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED),
                   "Set canvas composition");
        auto* gpu = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
            SDL_GetTextureProperties(next.get()), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        requireGpu(gpu != nullptr, "Borrow GPU canvas texture");
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.format = stencilFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        Texture nextStencil{SDL_CreateGPUTexture(device, &info), {device}};
        requireGpu(bool(nextStencil), "Create viewport stencil");
        canvas = std::move(next);
        stencil = std::move(nextStencil);
        colorTarget = gpu;
        width = w;
        height = h;
    }
    Loaded load(Slots missing, const std::vector<SkinTexture>& sets, double density) const {
        Loaded result;
        result.density = density;
        for (size_t i = 0; i < materials.size(); ++i) {
            if (missing.test(i)) {
                try {
                    result.maps[i] = loadMaps(device, materialFolder, catalog[i], result.timing, density);
                } catch (const std::invalid_argument& e) {
                    result.maps[i] = neutralMaps(device);
                    result.diagnostics.push_back(catalog[i].id + ": " + e.what() +
                                                 "; displaying neutral steel.");
                }
            }
        }
        for (const auto& set : sets) {
            try {
                result.sets.emplace_back(
                    set.key,
                    Replacement{loadMaps(device, materialFolder, set.registration, result.timing, density),
                                set.registration, 0, density});
            } catch (const std::invalid_argument& e) {
                result.failures.push_back(set.key);
                result.diagnostics.push_back(set.registration.maps.at("albedo") + ": " + e.what() +
                                             "; displaying the built-in material.");
            }
        }
        return result;
    }
    void publish(Loaded loaded, RenderStats& stats) {
        skins.diagnostics.insert(skins.diagnostics.end(), loaded.diagnostics.begin(),
                                 loaded.diagnostics.end());
        for (size_t i = 0; i < materials.size(); ++i) {
            if (loaded.maps[i]) {
                materials[i] = std::move(loaded.maps[i]);
                available.set(i);
                loadedAt[i] = loaded.density;
                stats.mapUploads += 3;
            }
        }
        for (auto& [key, set] : loaded.sets) {
            set.used = frameNumber;
            replacements.insert_or_assign(key, std::move(set));
            stats.mapUploads += 3;
        }
        failed.insert(loaded.failures.begin(), loaded.failures.end());
        if (!loaded.sets.empty()) {
            index();
        }
        stats.decodeMs += loaded.timing.decodeMs;
        stats.uploadMs += loaded.timing.uploadMs;
    }
    bool hasReadyMaps() const {
        return loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    bool missingSet(size_t i) const {
        return wanted[i] == frameNumber && (!resident[i] || resident[i]->texelsPerMetre != texelsPerMetre) &&
               !failed.contains(skins.textures[i].key);
    }
    // Catalog maps to load: absent ones, and repeating ones loaded at another detail.
    Slots stale() const {
        Slots result = ~available;
        for (size_t i = 0; i < catalog.size(); ++i) {
            if (catalog[i].repeat != Repeat::None && loadedAt[i] != texelsPerMetre) {
                result.set(i);
            }
        }
        return result;
    }
    void requestMaps(Slots needed, RenderStats& stats) {
        auto missing = needed & stale();
        bool sets = false;
        for (size_t i = 0; i < wanted.size() && !sets; ++i) {
            sets = missingSet(i);
        }
        if (missing.none() && !sets) {
            return;
        }
        if (loading.valid()) {
            stats.pending = true;
            return;
        }
        std::vector<SkinTexture> queue;
        for (size_t i = 0; sets && i < wanted.size(); ++i) {
            if (missingSet(i)) {
                queue.push_back(skins.textures[i]);
            }
        }
        if (!background) {
            publish(load(missing, queue, texelsPerMetre), stats);
            return;
        }
        loading = std::async(std::launch::async,
                             [this, missing, queue = std::move(queue), density = texelsPerMetre] {
                                 // std::async owns this thread. SDL asks foreign threads to release their
                                 // thread-local state on exit, including when a decode or upload raises an
                                 // exception.
                                 struct ThreadCleanup {
                                     ~ThreadCleanup() {
                                         SDL_CleanupTLS();
                                     }
                                 } cleanup;
                                 return load(missing, queue, density);
                             });
        stats.pending = true;
    }
    // Release resident image sets beyond the budget that no visible batch used this frame.
    void evictReplacements() {
        size_t bytes = 0;
        for (const auto& [key, set] : replacements) {
            bytes += set.maps.bytes;
        }
        bool evicted = false;
        while (bytes > replacementBudget) {
            auto oldest = replacements.end();
            for (auto it = replacements.begin(); it != replacements.end(); ++it) {
                if (it->second.used != frameNumber &&
                    (oldest == replacements.end() || it->second.used < oldest->second.used)) {
                    oldest = it;
                }
            }
            if (oldest == replacements.end()) {
                break;
            }
            bytes -= oldest->second.maps.bytes;
            replacements.erase(oldest);
            evicted = true;
        }
        if (evicted) {
            index();
        }
    }
    /// Place what lies in `reach` (the view, and beyond it what casts shadows into it): build its meshes,
    /// and request the maps of what lies in the view.
    void prepare(std::span<const Instance> scene, const organic::Bounds& view, const organic::Bounds& reach,
                 const Appearance& look, RenderStats& stats) {
        ++frameNumber;
        placements.clear();
        Slots needed;
        // Surfaces loaded at another detail stay on screen until they are loaded again (requestMaps).
        texelsPerMetre = 256 * detailScale(look.detail);
        if (look.perspective != perspective) {
            // Rooms are prepared in projection: another view angle needs them again.
            std::erase_if(cache, [](const auto& item) { return item.second.facade; });
            perspective = look.perspective;
        }
        if (hasReadyMaps()) {
            publish(loading.get(), stats);
        }
        // Keep bounds for current immutable identities. Invisible islands need neither UV generation,
        // material requests nor draw calls. Frame stamps avoid per-frame allocation of a membership set.
        for (const auto& object : scene) {
            const void* key = object.world.get();
            if (object.facade) {
                key = (object.rearEnvelope ? object.facade->rearIdentity : object.facade->meshIdentity).get();
            } else if (object.landingFinishes) {
                key = object.landingFinishes.get();
            }
            if (!key || (!object.facade && object.world->contours.empty())) {
                continue;
            }
            auto [it, added] = cache.try_emplace(key);
            auto& g = it->second;
            if (added) {
                g.facade = bool(object.facade);
                g.identity = object.world;
                if (g.facade) {
                    g.identity =
                        object.rearEnvelope ? object.facade->rearIdentity : object.facade->meshIdentity;
                    g.bounds = facadeBounds(*object.facade, look.perspective);
                } else {
                    if (object.landingFinishes) {
                        g.identity = object.landingFinishes;
                    }
                    g.bounds = contourBounds(object.world->contours);
                }
            }
            g.present = frameNumber;
            const auto& b = g.bounds;
            const auto outside = [&](const organic::Bounds& area) {
                return b.right * object.scale + object.offset.x < area.left ||
                       b.left * object.scale + object.offset.x > area.right ||
                       b.bottom * object.scale + object.offset.y < area.top ||
                       b.top * object.scale + object.offset.y > area.bottom;
            };
            if (outside(reach)) {
                continue;
            }
            const bool shown = !outside(view);
            g.lastVisible = frameNumber;
            if (!object.skinNames.empty() || (object.facade && !object.facade->shell.empty())) {
                ensureRoomPipeline(stats);
            }
            placements.push_back({&g, object.offset, object.rear, object.scale, &object, shown});
            stats.visible += shown;
            if (!g.buffer) {
                std::span<const architecture::Entrance> landings;
                if (object.landingFinishes) {
                    landings = *object.landingFinishes;
                }
                auto mesh = object.facade ? prepareFacade(*object.facade, catalog, object.rearEnvelope,
                                                          look.perspective)
                                          : prepareMesh(*object.world, catalog, g.bounds, landings);
                stats.maskMs += mesh.maskMs;
                stats.uvMs += mesh.uvMs;
                if (layout == DrawLayout::Optimized) {
                    const auto begin = SDL_GetTicksNS();
                    // On small A/37 assemblies the reordered stream saved only two draws and
                    // slowed the 16-visible-instance pilot. Keep that source layout intact.
                    if (mesh.batches.size() >= 32) {
                        batchDisjoint(mesh);
                    }
                    g.partition.build(mesh);
                    stats.layoutMs += since(begin);
                }
                g.bytes = mesh.vertices.size() * sizeof(Vertex);
                g.count = std::uint32_t(mesh.vertices.size());
                const auto start = SDL_GetTicksNS();
                g.buffer = uploadMesh(device, mesh.vertices);
                stats.uploadMs += since(start);
                for (const auto& batch : mesh.batches) {
                    g.needed.set(size_t(batch.material));
                }
                std::vector<Vertex>().swap(mesh.vertices);
                g.mesh = std::move(mesh);
                ++stats.builds;
            } else {
                ++stats.reused;
            }
            if (shown && look.view != View::Silhouette) {
                needed |= g.needed;
                if (!object.skinNames.empty() || (object.facade && !object.facade->shell.empty())) {
                    for (const auto& batch : g.mesh.batches) {
                        const auto& style = finish(object, batch);
                        if (style.replaces(batch.material)) {
                            needed.set(size_t(*style.material));
                            if (style.texture >= 0) {
                                want(style.texture);
                            }
                        }
                    }
                }
            }
        }
        std::erase_if(cache, [&](const auto& item) { return item.second.present != frameNumber; });
        requestMaps(needed, stats);
        evictReplacements();
        for (const auto& item : cache) {
            stats.meshBytes += item.second.bytes;
            stats.indexBytes += item.second.partition.bytes();
        }
        // The visible working set is pinned for this frame. Evict the oldest invisible buffer only
        // under pressure. Returning to a warm island within the budget reuses its existing allocation.
        constexpr size_t meshBudget = 64 * 1024 * 1024;
        while (stats.meshBytes > meshBudget) {
            Geometry* oldest = nullptr;
            for (auto& entry : cache) {
                auto& g = entry.second;
                if (g.bytes && g.lastVisible != frameNumber &&
                    (!oldest || g.lastVisible < oldest->lastVisible)) {
                    oldest = &g;
                }
            }
            if (!oldest) {
                break;
            }
            stats.meshBytes -= oldest->bytes;
            oldest->bytes = 0;
            oldest->count = 0;
            oldest->buffer.reset();
            oldest->mesh = {};
            stats.indexBytes -= oldest->partition.bytes();
            oldest->partition = {};
        }

        for (const auto& m : materials) {
            if (m) {
                stats.textureBytes += m->bytes;
            }
        }
        for (const auto& [key, set] : replacements) {
            stats.textureBytes += set.maps.bytes;
        }
        if (layerMaps) {
            stats.textureBytes += layerMaps->bytes;
        }
    }
    /// A pass on the canvas, cleared first if `first`; its depth cleared to far if `depthTested` (models).
    SDL_GPURenderPass* beginPass(SDL_GPUCommandBuffer* cmd, bool first, bool depthTested = false) {
        SDL_GPUColorTargetInfo target{};
        target.texture = colorTarget;
        target.load_op = first ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = stencil.get();
        depth.clear_depth = 1;
        depth.load_op = depthTested ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
        depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
        depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        return SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
    }
    /// Record this frame's models in the view (placeModels) into the active pass, lit by the level's
    /// light: `light` (levelLight()), the sun `towards` them, the lamps, and when `level` is set the shadows
    /// castShadows cast and the daylight. In the camera's frame, so that the numbers stay small.
    void paintModels(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Camera& camera,
                     const Viewport& viewport, const std::array<float, 3>& towards, View view,
                     const std::array<float, 4>& light, bool level, RenderStats& stats) {
        std::array<float, 56> sun{};
        std::ranges::copy(latticeBlock(camera.center, 1), sun.begin());
        std::ranges::copy(light, sun.begin() + 8);
        std::ranges::copy(lampBlock(camera.center, 1), sun.begin() + 12);
        if (level) {
            std::ranges::copy(daylightBlock(camera.center, 1), sun.begin() + 48);
        }
        const auto shadow = [this](const Texture& texture, bool cast) {
            return SDL_GPUTextureSamplerBinding{cast ? texture.get() : noTexture.get(), nearestSampler.get()};
        };
        const ModelLightMaps maps{shadow(lattice.soft, lattice.cast),
                                  shadow(lattice.depth, lattice.cast),
                                  shadow(lattice.lampSoft, lattice.lampsCast),
                                  {level && daylight ? daylight.get() : noTexture.get(), rockSampler.get()}};
        // Depth-tested among themselves over the whole span of depths the lattice tells apart, centred on the
        // gameplay plane.
        const double ppm = camera.pixelsPerMeter(viewport);
        const ModelFrame frame{
            camera.center,         {2 * ppm / width, -2 * ppm / height}, rise,         lampDepth(),
            lattice.unitsPerMetre, lampDepth() - Lattice::span / 2,      Lattice::span};
        modelPass->drawColour(cmd, pass, modelsShown, frame, sun,
                              {towards[0], towards[1], towards[2], float(view)}, maps, stats);
    }
    /// Submit the frame's commands, waiting for the GPU when `synchronize` (profiling) is set, and composite
    /// the canvas into the SDL render target.
    void submit(SDL_GPUCommandBuffer* cmd, bool synchronize, Uint64 start, RenderStats& stats) {
        // Rendering and the later SDL compositor submit in order on the same device. Only the profiling
        // path waits on a fence; the interactive path neither reads pixels nor blocks for GPU completion.
        if (synchronize) {
            stats.encodeMs = since(start);
            const auto begin = SDL_GetTicksNS();
            auto* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
            stats.submitMs = since(begin);
            requireGpu(fence != nullptr, "Submit profiled material pass");
            const auto wait = SDL_GetTicksNS();
            const bool ok = SDL_WaitForGPUFences(device, true, &fence, 1);
            SDL_ReleaseGPUFence(device, fence);
            stats.fenceMs = since(wait);
            requireGpu(ok, "Wait for material pass");
        } else {
            requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit material pass");
        }
        requireGpu(SDL_RenderTexture(renderer, canvas.get(), nullptr, nullptr), "Composite painterly canvas");
        stats.frameMs = since(start) - stats.fenceMs;
    }
    /// Record one already visible assembly into the active shared colour target, lit by the level's light
    /// and the lamps in the shadows castShadows cast (`sun`, in the placement's metres: latticeBlock(), the
    /// level's light (levelLight()), lampBlock()).
    void paintPart(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Geometry& g, bool rear,
                   const Camera& camera, const Viewport& viewport, const Appearance& look,
                   const Instance& source, std::array<float, 56> sun, RenderStats& stats) {
        const double ppm = camera.pixelsPerMeter(viewport);
        const auto projection = placement(g, {}, 1, camera.center, ppm, width, height);
        SDL_PushGPUVertexUniformData(cmd, 0, projection.data(), sizeof(projection));
        SDL_GPUBufferBinding vb{g.buffer.get(), 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        SDL_BindGPUGraphicsPipeline(pass, mask.get());
        SDL_SetGPUStencilReference(pass, 1);
        std::span<const Batch> surfaces = g.mesh.batches;
        auto draw = [&](std::uint32_t firstVertex, std::uint32_t count) {
            SDL_DrawGPUPrimitives(pass, count, 1, firstVertex, 0);
            ++stats.draws;
            stats.vertices += count;
        };
        const double halfWidth = width / (2 * ppm), halfHeight = height / (2 * ppm);
        const auto center = camera.center;
        const bool fullyVisible =
            g.bounds.left >= center.x - halfWidth && g.bounds.right <= center.x + halfWidth &&
            g.bounds.top >= center.y - halfHeight && g.bounds.bottom <= center.y + halfHeight;
        if (!fullyVisible && g.partition.size()) {
            const auto x = center.x - g.mesh.origin.x, y = center.y - g.mesh.origin.y, guard = 1 / ppm;
            g.partition.select({x - halfWidth - guard, x + halfWidth + guard, y - halfHeight - guard,
                                y + halfHeight + guard},
                               cropped);
            stats.chunkTests += g.partition.size();
            surfaces = cropped;
            while (!surfaces.empty() && surfaces.front().material == Material::Count) {
                draw(surfaces.front().first, surfaces.front().count);
                surfaces = surfaces.subspan(1);
            }
        } else if (g.mesh.maskCount) {
            draw(0, g.mesh.maskCount);
        }
        if ((g.needed & ~available).any() || look.view == View::Silhouette) {
            SDL_BindGPUGraphicsPipeline(pass, solid.get());
            if (g.facade) {
                for (const auto& batch : surfaces) {
                    draw(batch.first, batch.count);
                }
            } else {
                draw(g.mesh.maskCount, 6);
            }
            return;
        }
        const bool styled = !source.skinNames.empty() || (source.facade && !source.facade->shell.empty());
        SDL_BindGPUGraphicsPipeline(pass, styled ? roomPaint.get() : paint.get());
        if (styled) {
            const SDL_GPUTextureSamplerBinding layers[] = {
                {layerMaps->albedo.get(), layerMaps->sampler.get()},
                {layerMaps->relief.get(), layerMaps->sampler.get()},
                {layerMaps->breakup.get(), layerMaps->sampler.get()},
                {layerMaps->coats.get(), layerMaps->sampler.get()},
                {layerMaps->brushwork.get(), layerMaps->sampler.get()}};
            SDL_BindGPUFragmentSamplers(pass, 3, layers, 5);
        }
        const auto shadow = [this](const Texture& texture) {
            return SDL_GPUTextureSamplerBinding{lattice.cast ? texture.get() : noTexture.get(),
                                                nearestSampler.get()};
        };
        const SDL_GPUTextureSamplerBinding cast[] = {
            shadow(lattice.soft),
            shadow(lattice.depth),
            {lattice.lampsCast ? lattice.lampSoft.get() : noTexture.get(), nearestSampler.get()}};
        SDL_BindGPUFragmentSamplers(pass, styled ? 8 : 3, cast, 3);
        const SDL_GPUTextureSamplerBinding day{daylight ? daylight.get() : noTexture.get(),
                                               rockSampler.get()};
        SDL_BindGPUFragmentSamplers(pass, styled ? 11 : 6, &day, 1);
        // The lattice, the lamps and the daylight in the mesh's own frame (the caller placed them in the
        // placement's). A room is drawn walkFrontM lower than where it lies (prepareFacade).
        sun[0] -= float(g.mesh.origin.x);
        sun[1] -= float(g.mesh.origin.y);
        sun[48] -= float(g.mesh.origin.x);
        sun[49] -= float(g.mesh.origin.y);
        sun[54] = g.facade ? sun[54] : 0.f;
        for (size_t i = 0; i < size_t(sun[14]); ++i) {
            sun[16 + 8 * i] -= float(g.mesh.origin.x);
            sun[17 + 8 * i] -= float(g.mesh.origin.y);
        }
        SDL_PushGPUFragmentUniformData(cmd, 1, sun.data(), sizeof(sun));
        const auto towards = sunlight(look.perspective);
        Material bound = Material::Count;
        const SkinFinish* boundStyle = nullptr;
        std::uint32_t boundElement{};
        for (const auto& batch : surfaces) {
            // Several visible spans can share one sampler triple and uniform block.
            const auto* style = styled ? &finish(source, batch) : nullptr;
            if (bound != batch.material || boundStyle != style || (style && boundElement != batch.element)) {
                boundStyle = style;
                bound = batch.material;
                boundElement = batch.element;
                // A role's own image set carries its physical size and relief; until it has loaded,
                // the room shows the built-in material it is based on.
                const bool own = style && style->replaces(bound);
                const auto requested = own ? *style->material : bound;
                const auto i = size_t(available.test(size_t(requested)) ? requested : bound);
                const auto* replacement =
                    own && style->texture >= 0 ? resident[size_t(style->texture)] : nullptr;
                const auto& m = replacement ? replacement->maps : *materials[i];
                const auto& d = replacement ? replacement->registration : catalog[i];
                const SDL_GPUTextureSamplerBinding bindings[] = {{m.albedo.get(), m.sampler.get()},
                                                                 {m.relief.get(), m.sampler.get()},
                                                                 {m.response.get(), m.sampler.get()}};
                SDL_BindGPUFragmentSamplers(pass, 0, bindings, 3);
                std::array<float, 56> params{float(d.sizeM.x),
                                             float(d.sizeM.y),
                                             float(d.reliefM),
                                             rear ? .72f : 1.f,
                                             towards[0],
                                             towards[1],
                                             towards[2],
                                             float(look.view),
                                             float(i),
                                             look.relief,
                                             float(m.constantHeight),
                                             0};
                if (style) {
                    params[8] = float(bound);
                    params[9] *= style->relief;
                    const auto tone = panelTone(batch.role, source.variation, batch.element);
                    for (size_t c = 0; c < 3; ++c) {
                        params[12 + c] = style->tint[c] * tone[c];
                    }
                    params[15] = style->wear;
                    params[16] = style->scaleX;
                    params[17] = style->scaleY;
                    params[18] = style->cosine;
                    params[19] = style->sine;
                    params[20] = style->opacity;
                    params[21] = style->transmission;
                    params[22] = style->returnShade;
                    params[23] = style->daylightReach;
                    params[26] = style->roughness;
                    // Repeating images start at a point of their own in each room and role. A sprite,
                    // and the fixed caps or profile of a strip, keep their registration.
                    const auto shift = patternShift(batch.role, source.variation);
                    if (d.repeat == Repeat::Both || d.repeat == Repeat::Along) {
                        params[24] = shift[0];
                    }
                    if (d.repeat == Repeat::Both) {
                        params[25] = shift[1];
                    }
                    // A layered base, weathered by the skin's amounts as the view adjusts them. Until its
                    // own image set has loaded, the built-in material shows unweathered.
                    if (style->layered && replacement) {
                        for (size_t k = 0; k < 3; ++k) {
                            params[28 + k] = weathered(style->weathering[k], look.weathering[k]);
                            params[32 + k] = style->stainColour[k];
                        }
                        params[31] = 1;
                        params[35] = .6f;
                        for (size_t k = 0; k < 4; ++k) {
                            params[36 + k] = float(style->layers[k]);
                        }
                        // The older coats over the paint, which the shader's colour already carries.
                        for (size_t k = 0; k < 3; ++k) {
                            for (size_t c = 0; c < 3; ++c) {
                                params[40 + 4 * k + c] = style->coats[k][c] / std::max(style->tint[c], 1e-3f);
                            }
                        }
                        params[52] = weathered(style->weathering[3], look.weathering[3]);
                        params[53] =
                            float(coatField(batch.role, source.variation, skins.layers.coats.size()));
                        params[54] = float(style->brushwork);
                    }
                }
                SDL_PushGPUFragmentUniformData(cmd, 0, params.data(), (styled ? 56 : 12) * sizeof(float));
            }
            draw(batch.first, batch.count);
        }
    }
};
PainterlyRenderer::PainterlyRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer,
                                     const std::filesystem::path& assets, bool backgroundLoading,
                                     DrawLayout layout)
    : impl(std::make_unique<Impl>(device, renderer, assets, backgroundLoading, layout)) {}
PainterlyRenderer::~PainterlyRenderer() = default;
const SkinLibrary& PainterlyRenderer::skins() const {
    return impl->skins;
}
void PainterlyRenderer::reloadSkins() {
    impl->reloadSkins();
}
bool PainterlyRenderer::hasReadyMaps() const {
    return impl->hasReadyMaps();
}
void PainterlyRenderer::compositeCached() {
    requireGpu(SDL_RenderTexture(impl->renderer, impl->canvas.get(), nullptr, nullptr),
               "Composite painterly canvas");
}
ModelHandle PainterlyRenderer::uploadModel(const model::Model& model) {
    if (!impl->modelPass) {
        impl->modelPass =
            std::make_unique<ModelPass>(impl->device, impl->assets / "shaders", impl->stencilFormat);
    }
    return impl->modelPass->upload(model);
}
void PainterlyRenderer::releaseModel(ModelHandle model) {
    if (impl->modelPass) {
        impl->modelPass->release(model);
    }
}
float weathered(float skin, float setting) {
    setting = std::clamp(setting, 0.f, 1.f);
    return setting <= .5f ? skin * setting * 2 : skin + (1 - skin) * (setting - .5f) * 2;
}
std::array<float, 3> sunlight(const Perspective& view) {
    const auto light = terrain::scene::lightFromAngle(view.sunDeg);
    return {float(light[0]), float(light[1]), float(light[2])};
}
namespace {
organic::Bounds viewOf(const Camera& camera, const Viewport& viewport) {
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight =
        camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    return {topLeft.x, bottomRight.x, topLeft.y, bottomRight.y};
}
} // namespace
RenderStats PainterlyRenderer::draw(std::span<const Instance> scene, const Camera& camera,
                                    const Viewport& viewport, const Appearance& look, bool synchronize,
                                    const Backdrop& rock, std::span<const ModelInstance> models) {
    RenderStats stats;
    const organic::Bounds view = viewOf(camera, viewport);
    impl->chooseLamps(look.lamps, look.perspective, view);
    const auto reach = impl->planShadows(rock, camera, viewport, look, view);
    impl->prepare(scene, view, reach, look, stats);
    impl->placeModels(models, view, reach);
    if (impl->modelPass) {
        stats.textureBytes += impl->modelPass->textureBytes();
        stats.meshBytes += impl->modelPass->meshBytes();
    }
    const bool buildings = rock.buildings && !rock.buildings->empty();
    if (!stats.visible && rock.behind.empty() && rock.front.empty() && !buildings &&
        impl->modelsShown.empty()) {
        stats.targetBytes = size_t(impl->width) * impl->height *
                            (impl->stencilFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT ? 8 : 12);
        return stats;
    }
    const auto start = SDL_GetTicksNS();
    impl->resize(viewport.pixelWidth, viewport.pixelHeight);
    stats.targetBytes = size_t(viewport.pixelWidth) * viewport.pixelHeight *
                        (impl->stencilFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT ? 8 : 12);
    auto* cmd = SDL_AcquireGPUCommandBuffer(impl->device);
    requireGpu(cmd != nullptr, "Acquire material command");
    impl->showBuildings(rock, stats);
    impl->castShadows(cmd, rock, camera, viewport, stats);
    impl->showDaylight(rock.daylight, stats);
    bool first = true;
    if (!rock.behind.empty()) {
        auto* pass = impl->beginPass(cmd, true);
        impl->drawRock(cmd, pass, rock.behind, camera, viewport, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    const auto light = Impl::levelLight(rock);
    for (bool rear : {true, false}) {
        for (const auto& placement : impl->placements) {
            if (placement.rear == rear && placement.shown) {
                auto localCamera = camera;
                localCamera.center.x -= placement.offset.x;
                localCamera.center.y -= placement.offset.y;
                localCamera.center.x /= placement.scale;
                localCamera.center.y /= placement.scale;
                localCamera.zoom *= placement.scale;
                // the lattice, the level's light and the lamps, in the placement's metres
                std::array<float, 56> sun{};
                std::ranges::copy(impl->latticeBlock(placement.offset, placement.scale), sun.begin());
                std::ranges::copy(light, sun.begin() + 8);
                std::ranges::copy(impl->lampBlock(placement.offset, placement.scale), sun.begin() + 12);
                std::ranges::copy(impl->daylightBlock(placement.offset, placement.scale), sun.begin() + 48);
                // Each casting requires an independent parity stencil clear.
                auto* pass = impl->beginPass(cmd, first);
                impl->paintPart(cmd, pass, *placement.geometry, rear, localCamera, viewport, look,
                                *placement.source, sun, stats);
                SDL_EndGPURenderPass(pass);
                first = false;
            }
        }
    }
    // The buildings set into the rock, in front of the rock left and behind the rock laid over the rooms.
    if (impl->buildingCount) {
        auto* pass = impl->beginPass(cmd, first, true);
        impl->drawBuildings(cmd, pass, rock.behind, camera, viewport, light, sunlight(look.perspective),
                            stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    if (!rock.front.empty() || (first && impl->modelsShown.empty())) {
        auto* pass = impl->beginPass(cmd, first);
        impl->drawRock(cmd, pass, rock.front, camera, viewport, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    // The models stand in the gameplay plane: in front of the rock and the rooms behind it, and of the rooms'
    // fronts and the rock laid over them (the earthworks), which never cover a character in the level's
    // plane: the plane's own ground and walls are solid. Among themselves they are depth tested.
    if (!impl->modelsShown.empty()) {
        auto* pass = impl->beginPass(cmd, first, true);
        impl->paintModels(cmd, pass, camera, viewport, sunlight(look.perspective), look.view, light, true,
                          stats);
        SDL_EndGPURenderPass(pass);
    }
    impl->submit(cmd, synchronize, start, stats);
    return stats;
}
RenderStats PainterlyRenderer::drawModels(std::span<const ModelInstance> models, const Camera& camera,
                                          const Viewport& viewport, const PlainLight& plain,
                                          bool synchronize) {
    RenderStats stats;
    const organic::Bounds view = viewOf(camera, viewport);
    // No level: the gameplay plane at the depths of a level without rock, and no shadow lattice.
    auto& l = impl->lattice;
    l.planned = l.cast = l.lampsCast = false;
    l.unitsPerMetre = TerrainQuad{}.unitsPerMetre;
    l.frontZ = 0;
    impl->chooseLamps(plain.lamps, Perspective{.rise = plain.rise}, view);
    impl->placeModels(models, view, view);
    const auto start = SDL_GetTicksNS();
    impl->resize(viewport.pixelWidth, viewport.pixelHeight);
    stats.targetBytes = size_t(viewport.pixelWidth) * viewport.pixelHeight *
                        (impl->stencilFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT ? 8 : 12);
    if (impl->modelPass) {
        stats.textureBytes = impl->modelPass->textureBytes();
        stats.meshBytes = impl->modelPass->meshBytes();
    }
    auto* cmd = SDL_AcquireGPUCommandBuffer(impl->device);
    requireGpu(cmd != nullptr, "Acquire model command");
    auto* pass = impl->beginPass(cmd, true, true);
    if (!impl->modelsShown.empty()) {
        impl->paintModels(cmd, pass, camera, viewport, plain.towardsSun, View::Lit,
                          {plain.ambient, plain.sun, 0, 0}, false, stats);
    }
    SDL_EndGPURenderPass(pass);
    impl->submit(cmd, synchronize, start, stats);
    return stats;
}
} // namespace prkos::paint
