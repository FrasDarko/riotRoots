#include "buildingFilter.hpp"
#include "ceramicTile.hpp"
#include "gpuResources.hpp"
#include "modelPass.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/render/grass.hpp"
#include "prkos/sokrat/scaleSteps.hpp"
#include "triangleRuns.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>
namespace prkos::paint {
namespace {
using Canvas = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
SDL_GPUTexture* canvasTexture(SDL_Texture* image, const Viewport& view) {
    if (!image) {
        return nullptr;
    }
    auto* texture = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
        SDL_GetTextureProperties(image), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    requireGpu(texture && image->w == view.pixelWidth && image->h == view.pixelHeight &&
                   image->format == SDL_PIXELFORMAT_RGBA32,
               "Get viewport texture");
    return texture;
}
int floorDiv(int a, int n) {
    return a >= 0 ? a / n : -((-a + n - 1) / n);
}
int ceilDiv(int a, int n) {
    return -floorDiv(-a, n);
}
/// A rectangle of texels of the shadow lattice, [x0, x1) x [y0, y1): in texels of the level (the lattice's
/// grid, fixed in the level) or of the lattice's textures, as said where it is used.
struct Area {
    int x0{}, y0{}, x1{}, y1{};
    bool empty() const {
        return x1 <= x0 || y1 <= y0;
    }
    long long size() const {
        return empty() ? 0 : static_cast<long long>(x1 - x0) * (y1 - y0);
    }
    Area grown(int dx, int dy) const {
        return {x0 - dx, y0 - dy, x1 + dx, y1 + dy};
    }
    Area shifted(int dx, int dy) const {
        return {x0 + dx, y0 + dy, x1 + dx, y1 + dy};
    }
    Area meet(const Area& o) const {
        return {std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)};
    }
    Area join(const Area& o) const {
        return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
    }
    bool contains(const Area& o) const {
        return o.x0 >= x0 && o.y0 >= y0 && o.x1 <= x1 && o.y1 <= y1;
    }
    /// The blocks of n x n texels it touches, in texels of the coarser level.
    Area blocks(int n) const {
        return {floorDiv(x0, n), floorDiv(y0, n), ceilDiv(x1, n), ceilDiv(y1, n)};
    }
    SDL_Rect rect() const {
        return {x0, y0, x1 - x0, y1 - y0};
    }
    auto operator<=>(const Area&) const = default;
};
/// `v` at length one; none for a direction that says nothing.
std::optional<std::array<float, 3>> unit(const std::array<float, 3>& v) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length > 0 && std::isfinite(length)) {
        return std::array{v[0] / length, v[1] / length, v[2] / length};
    }
    return std::nullopt;
}
/// `a` without `b`, in up to four rectangles.
std::vector<Area> without(const Area& a, const Area& b) {
    const Area both = a.meet(b);
    if (both.empty()) {
        return a.empty() ? std::vector<Area>{} : std::vector<Area>{a};
    }
    std::vector<Area> rest;
    for (const Area& part : {Area{a.x0, a.y0, a.x1, both.y0}, Area{a.x0, both.y1, a.x1, a.y1},
                             Area{a.x0, both.y0, both.x0, both.y1}, Area{both.x1, both.y0, a.x1, both.y1}}) {
        if (!part.empty()) {
            rest.push_back(part);
        }
    }
    return rest;
}
/// The non-empty ones of `areas` within `within`, joined where a join covers no more than the two do, then
/// cut apart where they still overlap: what to draw once each.
std::vector<Area> tidy(std::vector<Area> areas, const Area& within) {
    for (auto& a : areas) {
        a = a.meet(within);
    }
    std::erase_if(areas, [](const Area& a) { return a.empty(); });
    for (bool joined = true; joined;) {
        joined = false;
        for (size_t i = 0; i < areas.size() && !joined; ++i) {
            for (size_t j = i + 1; j < areas.size() && !joined; ++j) {
                const Area both = areas[i].join(areas[j]);
                if (both.size() <= areas[i].size() + areas[j].size()) {
                    areas[i] = both;
                    areas.erase(areas.begin() + static_cast<std::ptrdiff_t>(j));
                    joined = true;
                }
            }
        }
    }
    std::vector<Area> apart;
    for (const Area& a : areas) {
        std::vector<Area> pieces{a};
        for (const Area& taken : apart) {
            std::vector<Area> left;
            for (const Area& piece : pieces) {
                const auto rest = without(piece, taken);
                left.insert(left.end(), rest.begin(), rest.end());
            }
            pieces = std::move(left);
        }
        apart.insert(apart.end(), pieces.begin(), pieces.end());
    }
    return apart;
}
/// One thing that casts into the shadows the lattice keeps: a rock tile, the buildings or what they take of
/// the rock as drawn (its data, how much of it), and where it lies in texels of the level.
struct Caster {
    enum class Kind { Rock, Buildings, Cut };
    std::array<std::uint64_t, 2> data{};
    std::uint32_t count{};
    Kind kind{};
    Area area;
    auto operator<=>(const Caster&) const = default;
};
double since(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
// Canvas passes generate vertices in the shader. The optional underlay already includes alpha.
Pipeline canvasPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                        SDL_GPUTextureFormat depth, bool premultiplied = false) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    auto target = paintTarget(false);
    if (premultiplied) {
        target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    }
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = depth;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create terrain pipeline");
    return result;
}
// The depth of the rock left where buildings are set into it (rockCut.frag), of the screen: no colour.
Pipeline rockCutPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                         SDL_GPUTextureFormat depth) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(true);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = depth;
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
    {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(BuildingVertex, normal)},
    {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(BuildingVertex, settled)},
}};
const SDL_GPUVertexBufferDescription buildingBuffer{0, sizeof(BuildingVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX,
                                                    0};
static_assert(sizeof(BuildingVertex) == 20 && offsetof(BuildingVertex, depthM) == 8);
// The buildings set into the rock (building.vert): in their own order, each pixel where it lies in front of
// the rock's depth, which they leave as it is.
Pipeline buildingPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                          SDL_GPUTextureFormat depth) {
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
    info.target_info.depth_stencil_format = depth;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS; // the rock wins a tie
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create building pipeline");
    return result;
}
// How a pass of the shadow lattice uses its depth: not at all (a value per texel), the depth test of rock
// tiles or of the buildings set into the rock, or the buildings one over the other in their own order,
// without depths (Overlaid).
enum class LatticeUse { Texels, Rock, Building, Overlaid };
// The passes of the shadow lattice: one value per texel into a target of `format`, no blending.
Pipeline latticePipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                         SDL_GPUTextureFormat format, LatticeUse use = LatticeUse::Texels,
                         SDL_GPUTextureFormat depth = SDL_GPU_TEXTUREFORMAT_INVALID) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    SDL_GPUColorTargetDescription target{};
    target.format = format;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    if (use == LatticeUse::Building || use == LatticeUse::Overlaid) {
        info.vertex_input_state = {&buildingBuffer, 1, buildingAttributes.data(),
                                   Uint32(buildingAttributes.size())};
    }
    if (use == LatticeUse::Rock || use == LatticeUse::Building) {
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = depth;
        // the nearest depth stays
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    }
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create shadow pipeline");
    return result;
}
/// A render pass into the part of `texture` in use, cleared to `clear` unless `load` keeps what it holds,
/// with `depth` cleared to far if given.
SDL_GPURenderPass* latticePass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* texture, int w, int h, float clear,
                               SDL_GPUTexture* depth = nullptr, bool load = false) {
    SDL_GPUColorTargetInfo target{};
    target.texture = texture;
    target.clear_color = {clear, 0, 0, 0};
    target.load_op = load ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo tested{};
    tested.texture = depth;
    tested.clear_depth = 1;
    tested.load_op = SDL_GPU_LOADOP_CLEAR;
    tested.store_op = SDL_GPU_STOREOP_DONT_CARE;
    tested.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    tested.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, depth ? &tested : nullptr);
    const SDL_GPUViewport viewport{0, 0, float(w), float(h), 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    return pass;
}
} // namespace
struct PainterlyRenderer::Impl {
    // Optional queue profiler identifies the two existing grass passes.
    int* grassMarker =
        static_cast<int*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), "prkos.profile.grass", nullptr));
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path assets;
    SDL_GPUTextureFormat depthFormat;
    Pipeline rock;
    Sampler rockSampler, nearestSampler;
    Texture noTexture; ///< Bound in the place of the textures a rock tile does not have.
    /// The daylight of the level (Backdrop::daylight) as an RG texture, and the field it was uploaded from.
    Texture daylight;
    std::shared_ptr<const geometry::Daylight> daylightShown;
    Pipeline underlay;
    Pipeline rockDepth, shadowMin, shadowMarch, shadowSoften, lampMarch, lampSoften, modelShadow,
        lampModelShadow, modelSamples;
    /// The buildings set into the rock (Backdrop::cut, Backdrop::buildings): the rock's depth they are drawn
    /// against, their triangles, and the depth of these in the shadow lattice; the field of what they take
    /// (four floats a texel: the distance to the cut, the depth, the distance to the envelope) and the
    /// object it was uploaded from.
    Pipeline rockCut, buildingPaint, buildingGlass, buildingDepth, buildingSkin, buildingSkinNone;
    Texture cut;
    std::shared_ptr<const buildings::CutField> cutShown;
    /// Triangles of buildings on the GPU, and the object they were uploaded from: those set into the rock,
    /// and those it covers (Backdrop::buildingsBehind).
    struct BuildingSet {
        Buffer vertices;
        Uint32 count{};
        TriangleRuns runs;
        std::unique_ptr<BuildingFilter> filter;
        int segmentMetres{};
        std::shared_ptr<const std::vector<BuildingVertex>> shown;
    };
    BuildingSet buildingsSet, buildingsBehind;
    BuildingSet glassSet, glassBehind;       ///< Their glass (Backdrop::glass, Backdrop::glassBehind).
    bool nearBuildings = true;               ///< Appearance::nearBuildings, of this frame.
    std::vector<TriangleRuns::Run> runsNear; ///< What findTriangles found last.
    /// The fine surface of their material, loaded with the first building.
    struct Ceramic {
        Texture surface, wear;
        Sampler sampler;
        double periodM{}, wearPeriodM{}, toneShare{};
        size_t bytes{};
    };
    std::optional<Ceramic> ceramic;
    /// The relief of the material's skin as buildingSkin.frag takes it (its uniform block Skin).
    struct SkinBlock {
        std::array<float, 4> cellNet, crackleNet, cellRelief, crackle, zones, fading;
        std::array<std::uint32_t, 4> seeds;
        bool operator==(const SkinBlock&) const = default;
    };
    /// The slopes of that relief (keepSkin), which takes a search for the nearest borders at every place: too
    /// much for every pixel of every frame. The level's view only ever moves over the buildings as they are
    /// drawn, so the slopes are worked out once into texels of a grid fixed in the level. Texel (x, y) of the
    /// level lies at (x mod w, y mod h), so that nothing is copied as the view moves: what comes into it
    /// replaces what left it on the other side. Worked out anew where the view comes to lie, or all over
    /// when the buildings, the material, the view's rise or the texels' size change. 4 bytes a texel, 17
    /// MiB for a target of 1920 x 1080.
    struct Skin {
        Texture slopes;
        int w{}, h{}; ///< Multiples of `step`.
        Sampler sampler;
        Area held;         ///< What they hold, in texels of the level.
        double perMetre{}; ///< Texels per metre: the screen's pixels, up to the next half octave.
        double rise{};
        SkinBlock block{};
        std::array<std::shared_ptr<const std::vector<BuildingVertex>>, 2> shown;
        bool used{}; ///< In this frame.
        /// The view gets new texels in strips of so many.
        static constexpr int step = 64;
    } skin;
    /// For the shadows the lattice keeps (castersOf): how many times each was uploaded, and how far back the
    /// deepest of what the buildings take reaches, metres.
    std::uint32_t cutUploads{}, buildingUploads{};
    double cutDepthM{};
    /// The shadow lattice (castShadows): the depth of the rock and the buildings, the nearest depth of its
    /// 4 x 4 and 16 x 16 blocks, the texels in the sun's shadow (`hits`) and softened, and those in each
    /// lamp's (a channel each), with the depth its depth pass tests. Its texels are a grid fixed in the level
    /// (`ox`, `oy` its corner in that grid) at the screen's resolution. It keeps the shadows the rock and the
    /// buildings cast from frame to frame (`kept` says what they were cast from) and casts them again only
    /// where those change, where the lattice comes to lie anew as the view moves (in steps of `step` texels),
    /// or all over when the resolution or the depths change. When only the light turns the depth stays, and
    /// the rays are cast again over the view alone. The lamps' shadows are cast every
    /// frame over the view. The models are not in it: each stands for a few capsules (ModelPass::capsules),
    /// whose shadows are found every frame where the view shows them and laid over those of the rest, into
    /// `shaded` and `lampShaded`; what that casts on the models is found at both ends of each capsule
    /// (`ends`) and spread over them. The kept textures come in two sets, so that moving the lattice copies
    /// from one to the other; they have room to spare and are made smaller only after a while, so that
    /// panning and zooming seldom replace them; w x h texels are in use.
    struct Lattice {
        struct Kept {
            Texture depth, min4, min16, soft;
        };
        std::array<Kept, 2> sets;
        int current{}; ///< The set in use.
        Texture hits, rows, lampHits, lampSoft, shaded, lampShaded, ends, depthTest;
        int capacityW{}, capacityH{}, w{}, h{};
        int roomy{};    ///< Frames in a row that used less than a quarter of the textures.
        int ox{}, oy{}; ///< Its corner in texels of the level, a multiple of 16.
        Area core;      ///< Where the sun's shadow is cast, in texels of the level.
        Area seen;      ///< The view, in texels of the level.
        Area lampView;  ///< Visible lattice for model samples within each lamp's reach.
        std::optional<WorldPoint> focus;
        std::vector<Area> lampAreas;   ///< Receivers inside it, including filtering margins.
        double x0{}, y0{}, perMetre{}; ///< Its corner in level metres; texels per metre.
        sokrat::ScaleSteps scales;     ///< The texels per metre while the view zooms.
        /// How the sun casts the shadows (TerrainShading::shadowRay): the ray, its bias; the nearest depth
        /// there is and the longest shadow, in the terrain's units.
        std::array<float, 4> ray{};
        double nearest{}, reach{};
        double unitsPerMetre{24}, frontZ{}; ///< The terrain's units, and the depth of the buildings' fronts.
        bool planned{};                     ///< planShadows() chose to cast them in this frame.
        bool keepDepth{};                   ///< Appearance::keepShadowDepth.
        bool sunless{};                     ///< The sun gives no light: only the lamps need the depth.
        int steady = settled;               ///< Frames since the light last turned.
        bool cast{};                        ///< Cast in this frame.
        bool lampsCast{};                   ///< The lamps' shadows too.
        bool modelsCast{};                  ///< And the models' laid over them (`shaded`, `lampShaded`).
        /// What the kept shadows were cast from: valid, the resolution, depths and light, where the lattice
        /// and its core lay (texels of the level), and the rock tiles and buildings that cast them, in order.
        struct Source {
            bool valid{};
            double perMetre{}, nearest{}, unitsPerMetre{}, frontZ{};
            std::array<float, 4> ray{};
            Area whole, core;
            std::vector<Caster> casters;
        } kept;
        /// The depths the depth pass tells apart: from somewhat nearer than the nearest, so many units.
        static constexpr double span = 8192;
        /// At most so many texels per unit of the terrain: one per pixel up to 192 pixels per metre, past the
        /// game's closest view of a 1920 pixel window.
        static constexpr double finest = 8;
        /// The softening (shadowSoften.frag) reaches so many texels on every side: an edge about as soft on
        /// the screen as the painter's at half the screen's resolution.
        /// lampMarch.frag spreads the rays towards a strip over squares of 2 x soften + 1 texels.
        static constexpr int soften = 3;
        /// The lattice moves in steps of so many texels and keeps at least as many cast around the view.
        static constexpr int step = 128;
        /// After so many frames that used less than a quarter of the textures they are made smaller.
        static constexpr int roomyFor = 1200;
        /// A light that stood still for so many frames is taken to go on doing so.
        static constexpr int settled = 60;
        /// So many models at most cast shadows, from so many capsules in all (capsules.glsl).
        static constexpr size_t casters = 16, capsules = 96;
        /// A model's shadow is soft over the width of the lattice's softening where it leaves a capsule,
        /// and so much wider per metre on.
        static constexpr double widening = .03;
        double zLo() const {
            return nearest - 64;
        }
        size_t bytes() const {
            const auto area = [](int a, int b) { return size_t(a) * size_t(b); };
            // two sets of depth and soft, hits, rows, the lamps' two, shaded and lampShaded, the depth test,
            // and the ends
            return area(capacityW, capacityH) * (2 * 5 + 2 + 8 + 5 + 4) + 2 * capsules * 2 * 4 +
                   2 * area(capacityW / 4 + 1, capacityH / 4 + 1) * 4 +
                   2 * area(capacityW / 16 + 1, capacityH / 16 + 1) * 4;
        }
    } lattice;
    struct RankedLamp {
        const Lamp* lamp;
        double weight;
    };
    std::vector<RankedLamp> ranked;
    std::vector<Lamp> lamps; ///< The lamps with detailed shadow channels.
    std::array<float, maxLamps> shadowWeights{};
    using LampRow = std::array<float, 4>;
    std::vector<std::vector<LampRow>> bins;
    int lampColumns{};
    Uint32 lampCapacity{};
    Buffer lampTiles;
    GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> lampStaging;
    double rise{}, gameplayDepthM{}; ///< The frame's perspective.
    float rearWallM{};               ///< Appearance::rearWallM of the frame.
    /// This frame's light of the sky (chooseSky): towards it (unit), whether it is the level's own, and
    /// for the ambient light and the direct light (surfaceLight.glsl's skyLight and sunLight) each one's
    /// colour at a luma of one and its strength.
    std::array<float, 3> towardsSky{};
    bool ownSky = true;
    std::array<float, 8> skyTints{1, 1, 1, 1, 1, 1, 1, 1};
    std::array<float, 4> nightTint{}; ///< The ambient light where it is always night.
    float skyFront = 0; ///< The share of the direct light that comes round to the front (SkyLight::front).
    /// The uploaded models and their pipelines, made with the first model (uploadModel).
    std::unique_ptr<ModelPass> modelPass;
    /// This frame's model instances (placeModels): those in the view, and those that cast shadows into it.
    /// Borrowed from draw()'s argument for the call.
    std::vector<const ModelInstance*> modelsShown, modelsCasting;
    /// The capsules of modelsCasting (as many as Lattice::casters and Lattice::capsules let in), for each
    /// of them the sphere round its capsules, where they lie in `capsules` and the box around it as drawn,
    /// and for each of modelsShown its index among them or -1.
    std::vector<Capsule> capsules, optical;
    struct Shadower {
        std::array<double, 3> centre{};
        double radius{};
        size_t first{}, count{};
        Bounds drawn{};
    };
    std::vector<Shadower> shadowers;
    std::vector<int> shownShadowers;
    std::vector<int> shadowerOf; ///< For each of draw()'s models, its index among `shadowers` or -1.
    Canvas canvas{nullptr, SDL_DestroyTexture};
    Texture depthTarget;
    SDL_GPUTexture* colorTarget{}; // Borrowed from canvas, for offscreen native GPU passes only.
    int width{}, height{};
    Impl(SDL_GPUDevice* dev, SDL_Renderer* ren, const std::filesystem::path& folder)
        : device(dev), renderer(ren), assets(folder), depthFormat(paintDepth(dev)) {
        const auto shaders = folder / "shaders";
        const auto tileVertex =
            loadShader(dev, shaders / "terrain.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        rock = canvasPipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "terrain.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 3, 1).get(),
            depthFormat);
        rockCut = rockCutPipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "rockCut.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 2).get(),
            depthFormat);
        const auto buildingVertex =
            loadShader(dev, shaders / "building.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        buildingPaint = buildingPipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "building.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 3, 1).get(),
            depthFormat);
        buildingGlass = buildingPipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "glass.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1).get(),
            depthFormat);
        buildingDepth = latticePipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "buildingDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Building, depthFormat);
        buildingSkin = latticePipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "buildingSkin.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1).get(),
            SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, LatticeUse::Overlaid);
        const auto texelVertex =
            loadShader(dev, shaders / "fullscreen.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
        buildingSkinNone = latticePipeline(
            dev, texelVertex.get(),
            loadShader(dev, shaders / "buildingSkinNone.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        const auto fragment = [&](const char* name, unsigned samplers) {
            return loadShader(dev, shaders / name, SDL_GPU_SHADERSTAGE_FRAGMENT, samplers, 1);
        };
        underlay =
            canvasPipeline(dev, texelVertex.get(), fragment("underlay.frag.spv", 4).get(), depthFormat, true);
        rockDepth = latticePipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "rockDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 2).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Rock, depthFormat);
        shadowMin = latticePipeline(dev, texelVertex.get(), fragment("shadowMin.frag.spv", 1).get(),
                                    SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        shadowMarch = latticePipeline(dev, texelVertex.get(), fragment("shadowMarch.frag.spv", 3).get(),
                                      SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        const auto soften = fragment("shadowSoften.frag.spv", 1);
        shadowSoften = latticePipeline(dev, texelVertex.get(), soften.get(), SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        lampMarch = latticePipeline(dev, texelVertex.get(), fragment("lampMarch.frag.spv", 4).get(),
                                    SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        lampSoften =
            latticePipeline(dev, texelVertex.get(), soften.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        modelShadow = latticePipeline(dev, texelVertex.get(), fragment("modelShadow.frag.spv", 2).get(),
                                      SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        lampModelShadow =
            latticePipeline(dev, texelVertex.get(), fragment("lampModelShadow.frag.spv", 2).get(),
                            SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        modelSamples = latticePipeline(dev, texelVertex.get(), fragment("modelSamples.frag.spv", 5).get(),
                                       SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        rockSampler = {SDL_CreateGPUSampler(dev, &sampler), {dev}};
        requireGpu(bool(rockSampler), "Create terrain sampler");
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
        nearestSampler = {SDL_CreateGPUSampler(dev, &sampler), {dev}};
        requireGpu(bool(nearestSampler), "Create nearest sampler");
        size_t bytes = 0;
        noTexture = uploadTexture(dev, {0, 0, 0, 0}, 1, 1, false, bytes, false);
    }
    /// The level's light (TerrainShading::light): the rock's, or without rock the terrain's own default.
    static std::array<float, 4> levelLight(const Backdrop& level) {
        return level.rock.empty() ? defaultLevelLight() : level.rock.front().shading->light();
    }
    // Keep every light that can reach the view. Only the four channels in the shadow
    // lattice are scarce. Fade a shadow to zero as its priority approaches the fifth
    // lamp's, so the two shading paths agree exactly at a handover.
    void chooseLamps(std::span<const Lamp> candidates, const Perspective& seen, const Bounds& view) {
        lamps.clear();
        ranked.clear();
        rise = seen.rise;
        gameplayDepthM = seen.gameplayDepthM();
        for (const Lamp& lamp : candidates) {
            if (lamp.strength <= 0 || lamp.reachM <= 0)
                continue;
            const auto p = lamp.position;
            const double half = lamp.stripLengthM / 2;
            const double dx = std::max({view.left - p.x - half, p.x - half - view.right, 0.});
            const double dy = std::max({view.top - p.y, p.y - view.bottom, 0.});
            const double outside = std::max(dx, dy / std::hypot(1., rise)) / lamp.reachM;
            if (outside >= 1.)
                continue;
            const double x = std::max(std::abs(p.x - (view.left + view.right) * .5) - half, 0.);
            const double y = p.y - (view.top + view.bottom) * .5;
            const double power = lamp.strength * std::ranges::max(lamp.colour);
            const double weight = power * (1. - outside) * (1. - outside) / (1. + x * x + y * y);
            ranked.push_back({&lamp, weight});
        }
        if (ranked.size() > maxLamps) {
            std::partial_sort(ranked.begin(), ranked.begin() + maxLamps + 1, ranked.end(),
                              [](const auto& a, const auto& b) { return a.weight > b.weight; });
        }
        const double cutoff = ranked.size() > maxLamps ? ranked[maxLamps].weight : 0.;
        for (size_t i = 0; i < std::min(ranked.size(), maxLamps); ++i) {
            const auto& entry = ranked[i];
            lamps.push_back(*entry.lamp);
            const double t = cutoff == 0 ? 1 : std::clamp((1. - cutoff / entry.weight) * 3., 0., 1.);
            shadowWeights[i] = float(t * t * (3. - 2. * t));
        }
    }

    // One header per 128-pixel tile, then three rows, position, colour and cone, for all
    // additional lights that can reach that tile. Reuse staging and GPU allocations.
    void uploadLampTiles(SDL_GPUCommandBuffer* cmd, const Camera& camera, const Viewport& viewport) {
        constexpr int tile = 128;
        lampColumns = 0;
        if (ranked.size() <= maxLamps) {
            if (!lampTiles)
                lampTiles = meshBuffer(device, 16, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
            return;
        }
        lampColumns = ceilDiv(width, tile);
        const int rows = ceilDiv(height, tile);
        const double ppm = camera.pixelsPerMeter(viewport);
        const auto edge = [](double x, int end) {
            return int(std::clamp(std::floor(x / tile), 0., double(end)));
        };
        bins.resize(size_t(lampColumns) * size_t(rows));
        for (auto& bin : bins)
            bin.clear();
        for (size_t i = maxLamps; i < ranked.size(); ++i) {
            const auto& lamp = *ranked[i].lamp;
            const auto at = camera.project(lamp.position, viewport);
            const double half = lamp.stripLengthM / 2;
            const double rx = (lamp.reachM + half) * ppm, ry = lamp.reachM * ppm * std::hypot(1., rise);
            const int x0 = edge(at.x - rx, lampColumns), x1 = edge(at.x + rx, lampColumns - 1);
            const int y0 = edge(at.y - ry, rows), y1 = edge(at.y + ry, rows - 1);
            const auto& c = lamp.colour;
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    auto& bin = bins[size_t(y * lampColumns + x)];
                    bin.push_back({float(at.x), float(at.y), float(half), lamp.reachM});
                    bin.push_back({c[0] * lamp.strength, c[1] * lamp.strength, c[2] * lamp.strength, 0});
                    bin.push_back(coneOf(lamp));
                }
        }
        size_t count = bins.size();
        for (const auto& bin : bins)
            count += bin.size();
        requireGpu(count <= UINT32_MAX / sizeof(LampRow), "Lamp tile list too large");
        const auto bytes = Uint32(count * sizeof(LampRow));
        if (bytes > lampCapacity) {
            const auto capacity = bytes > (1u << 30) ? bytes : std::bit_ceil(bytes);
            lampTiles = meshBuffer(device, capacity, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            info.size = capacity;
            lampStaging = {SDL_CreateGPUTransferBuffer(device, &info), {device}};
            requireGpu(bool(lampStaging), "Create lamp tile upload");
            lampCapacity = capacity;
        }
        auto* data = static_cast<LampRow*>(SDL_MapGPUTransferBuffer(device, lampStaging.get(), true));
        requireGpu(data != nullptr, "Map lamp tile upload");
        size_t first = bins.size();
        for (size_t i = 0; i < bins.size(); ++i) {
            const auto& bin = bins[i];
            data[i] = {std::bit_cast<float>(Uint32(first)), std::bit_cast<float>(Uint32(first + bin.size())),
                       float(1 / ppm), float(lampDepth())};
            std::ranges::copy(bin, data + first);
            first += bin.size();
        }
        SDL_UnmapGPUTransferBuffer(device, lampStaging.get());
        const SDL_GPUTransferBufferLocation src{lampStaging.get(), 0};
        const SDL_GPUBufferRegion dst{lampTiles.get(), 0, bytes};
        auto* copy = SDL_BeginGPUCopyPass(cmd);
        SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        SDL_EndGPUCopyPass(copy);
    }
    /// Take this frame's light of the sky (Appearance::sky): the level's sun and light (`seen`), or `given`.
    void chooseSky(const Perspective& seen, const std::optional<SkyLight>& given) {
        towardsSky = sunlight(seen);
        skyTints = {1, 1, 1, 1, 1, 1, 1, 1};
        skyFront = 0;
        const auto tint = [](const std::array<float, 3>& colour, float strength, float* out) {
            const float luma = .2126f * colour[0] + .7152f * colour[1] + .0722f * colour[2];
            for (size_t c = 0; c < 3; ++c) {
                out[c] = luma > 0 ? std::max(colour[c], 0.f) / luma : 1;
            }
            out[3] = std::max(strength, 0.f);
        };
        const SkyLight unlit{};
        tint((given ? *given : unlit).nightColour, (given ? *given : unlit).night, nightTint.data());
        ownSky = !given;
        if (ownSky) {
            return;
        }
        const SkyLight& sky = *given;
        towardsSky = unit(sky.towards).value_or(towardsSky);
        tint(sky.ambientColour, sky.ambient, &skyTints[0]);
        tint(sky.directColour, sky.direct, &skyTints[4]);
        skyFront = towardsSky[2] < 0 ? std::max(sky.front, 0.f) : 0.f;
    }
    /// The depth the lamps hang at, the plane characters move in, in the terrain's units.
    double lampDepth() const {
        return lattice.frontZ + gameplayDepthM * lattice.unitsPerMetre;
    }
    /// The lattice as the lighting shaders take it (shadow.glsl), in a frame whose metres are level metres
    /// less `offset`: its corner, its texels per metre, 1 when cast; its texels in use, 1 when the lamps'
    /// shadows are cast.
    std::array<float, 8> latticeBlock(WorldPoint offset) const {
        const auto& l = lattice;
        return {float(l.x0 - offset.x),
                float(l.y0 - offset.y),
                float(l.perMetre),
                l.cast ? 1.f : 0.f,
                float(l.w),
                float(l.h),
                l.lampsCast ? 1.f : 0.f,
                0};
    }
    /// Where a lamp shines and the cosine of half its opening; -1 all round.
    static LampRow coneOf(const Lamp& lamp) {
        const auto& d = lamp.direction;
        return {d[0], d[1], d[2], lamp.apertureRad > 0 ? std::cos(lamp.apertureRad / 2) : -1.f};
    }
    /// The cones of the lamps with shadow channels: the last rows of every block with lampBlock().
    std::array<float, 16> coneBlock() const {
        std::array<float, 16> block{};
        for (size_t i = 0; i < lamps.size(); ++i) {
            std::ranges::copy(coneOf(lamps[i]), block.begin() + std::ptrdiff_t(4 * i));
        }
        return block;
    }
    /// Half the length of each of them that is a strip, metres.
    LampRow halfBlock() const {
        LampRow block{};
        for (size_t i = 0; i < lamps.size(); ++i) {
            block[i] = float(lamps[i].stripLengthM / 2);
        }
        return block;
    }
    /// The lamps lighting this frame as lamp.glsl takes them, in the frame latticeBlock() describes: the
    /// view's rise, one over the terrain's units per metre, their number; then for each where it is drawn,
    /// its depth, its reach, its colour times its strength and its shadow weight.
    std::array<float, 36> lampBlock(WorldPoint offset) const {
        std::array<float, 36> block{float(rise), float(1 / lattice.unitsPerMetre), float(lamps.size()),
                                    float(lampColumns)};
        for (size_t i = 0; i < lamps.size(); ++i) {
            const Lamp& lamp = lamps[i];
            float* at = &block[4 + 8 * i];
            at[0] = float(lamp.position.x - offset.x);
            at[1] = float(lamp.position.y - offset.y);
            at[2] = float(lampDepth());
            at[3] = float(lamp.reachM);
            for (size_t c = 0; c < 3; ++c) {
                at[4 + c] = lamp.colour[c] * lamp.strength;
            }
            at[7] = shadowWeights[i];
        }
        return block;
    }
    /// @return The index among `shadowers` of the model that carries `lamp` (Lamp::carrier), or -1.
    int carrier(const Lamp& lamp) const {
        return lamp.carrier >= 0 && size_t(lamp.carrier) < shadowerOf.size()
                   ? shadowerOf[size_t(lamp.carrier)]
                   : -1;
    }
    /// The daylight as model.frag takes it (surfaceLight.glsl), in the frame latticeBlock() describes: its
    /// first node, its nodes per metre, 1 when there is one; its nodes across and down.
    std::array<float, 8> daylightBlock(WorldPoint offset) const {
        const auto* d = daylightShown.get();
        if (!d || !daylight) {
            return {};
        }
        return {float(d->corner.x - offset.x),
                float(d->corner.y - offset.y),
                float(1 / d->cell),
                1.f,
                float(d->width),
                float(d->height)};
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
                                    SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, stats.textureBytes);
        }
    }
    /// Upload what the buildings take of the rock, and their triangles, when they are other objects than
    /// those shown.
    void showBuildings(const Backdrop& level, RenderStats& stats) {
        if (level.cut != cutShown) {
            cut = {};
            cutShown = level.cut;
            cutDepthM = 0;
            ++cutUploads;
            if (cutShown && !cutShown->empty()) {
                const auto& f = *cutShown;
                std::vector<float> texels(f.distance.size() * 4);
                for (size_t i = 0; i < f.distance.size(); ++i) {
                    texels[4 * i] = f.distance[i];
                    texels[4 * i + 1] = f.depth[i];
                    texels[4 * i + 2] = f.envelope[i];
                    cutDepthM = std::max(cutDepthM, double(f.depth[i]));
                }
                cut = uploadPixels(device, texels.data(), Uint32(f.width), Uint32(f.height),
                                   SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, 16, stats.textureBytes);
            }
        }
        if (cut) {
            stats.textureBytes += size_t(cutShown->width) * size_t(cutShown->height) * 16;
        }
        // Returns whether the set is another one than before.
        const auto show = [this](BuildingSet& set,
                                 const std::shared_ptr<const std::vector<BuildingVertex>>& given) {
            if (given == set.shown) {
                return false;
            }
            set = {};
            set.shown = given;
            if (given && !given->empty()) {
                set.vertices =
                    uploadBuffer(device, std::as_bytes(std::span{*given}), SDL_GPU_BUFFERUSAGE_VERTEX);
                set.count = Uint32(given->size());
                set.runs = TriangleRuns(*given);
            }
            return true;
        };
        if (show(buildingsSet, level.buildings)) {
            ++buildingUploads;
        }
        show(buildingsBehind, level.buildingsBehind);
        show(glassSet, level.glass);
        show(glassBehind, level.glassBehind);
        stats.meshBytes +=
            size_t(buildingsSet.count + buildingsBehind.count + glassSet.count + glassBehind.count) *
            sizeof(BuildingVertex);
        stats.buildings.all = size_t(buildingsSet.count + buildingsBehind.count) / 3;
        if (!ceramic && (buildingsSet.count || buildingsBehind.count)) {
            loadCeramic();
        }
        stats.textureBytes += ceramic ? ceramic->bytes : 0;
    }
    /// Load the material's tile; a plain one, with a note in the log, when it is faulty.
    void loadCeramic() {
        CeramicTile tile;
        try {
            tile = loadCeramicTile(assets / "materials");
        } catch (const std::exception& error) {
            SDL_Log("Ceramic: %s", error.what());
            tile = loadCeramicTile({});
        }
        Ceramic made;
        made.periodM = tile.periodM;
        made.wearPeriodM = tile.wearPeriodM;
        made.toneShare = tile.toneShare;
        made.surface = uploadTexture(device, tile.surface, tile.pixels, tile.pixels, false, made.bytes);
        made.wear = uploadTexture(device, tile.wear, tile.wearPixels, tile.wearPixels, false, made.bytes);
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        sampler.max_lod = 32;
        sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        // A floor is seen nearly edge on: across it the tile is drawn six times narrower than along it.
        sampler.enable_anisotropy = true;
        sampler.max_anisotropy = 4;
        made.sampler = {SDL_CreateGPUSampler(device, &sampler), {device}};
        requireGpu(bool(made.sampler), "Create ceramic sampler");
        ceramic = std::move(made);
    }
    /// The material as buildingMaterial.glsl takes it (its uniform block Ceramic), its relief as strong as
    /// the look shows it.
    struct CeramicBlock {
        std::array<std::array<float, 4>, 4> pigments;
        std::array<float, 4> scales, weights, thresholds, tile, chipping, minerals, sediment, skin, windows;
        std::array<std::uint32_t, 4> seeds;
    };
    CeramicBlock ceramicBlock(const Backdrop& level, const Appearance& look) const {
        constexpr auto& field = buildings::pigmentField;
        const auto& m = level.buildingMaterial;
        CeramicBlock block{};
        const auto& palette =
            buildings::palettes[std::min<size_t>(m.palette, buildings::palettes.size() - 1)];
        for (size_t k = 0; k < buildings::pigmentCount; ++k) {
            for (size_t c = 0; c < 3; ++c) {
                block.pigments[k][c] = float(terrain::paint::ochre::toLinear(palette.colours[k][c] / 255.));
            }
        }
        block.pigments[0][3] = float(m.strength);
        block.pigments[1][3] = float(m.relief) * look.relief;
        block.pigments[2][3] = float(m.wear);
        block.pigments[3][3] = float(look.view);
        block.scales = {float(1 / m.patchM), float(1 / field.warpScaleM), float(1 / field.rimM),
                        float(field.warpM)};
        block.weights = {float(field.patches), float(field.detail), float(field.rim), float(field.rareScale)};
        block.thresholds = {float(field.secondaryBelow), float(field.accentAbove), float(field.rareAbove),
                            float(field.edge)};
        block.tile = {float(1 / ceramic->periodM), float(1 / ceramic->wearPeriodM), float(ceramic->toneShare),
                      float(CeramicTile::slopeRange)};
        // Where the skin of pigment has come off: the warm grey mass, between every palette's light and dark.
        block.chipping = {.42f, .38f, .33f, float(CeramicTile::growthRange)};
        const auto settles = [](const terrain::paint::Colour& colour, double share) {
            return std::array<float, 4>{float(colour[0]), float(colour[1]), float(colour[2]), float(share)};
        };
        block.minerals = settles(level.settling.minerals, level.settling.mineralShare);
        block.sediment = settles(level.settling.sediment, level.settling.sedimentShare);
        if (skin.used) {
            block.skin = {float(skin.perMetre / skin.w), float(skin.perMetre / skin.h),
                          float(buildings::reliefField.steepest), 0};
        }
        block.windows = {float(buildings::grooveDepthM), float(buildings::cleanRelief), 0, 0};
        block.seeds = {m.seed, 0, 0, 0};
        return block;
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
    /// The box of texels `area`, of `perMetre` to the metre, in level metres, with a texel to spare.
    static Bounds metresOf(const Area& area, double perMetre) {
        return {(area.x0 - 1) / perMetre, (area.x1 + 1) / perMetre, (area.y0 - 1) / perMetre,
                (area.y1 + 1) / perMetre};
    }
    /// Find the triangles of a set of buildings to draw where only `area` is drawn (metresOf), for
    /// drawBuildingTriangles. @return Whether there are any.
    bool findTriangles(const BuildingSet& set, const Bounds& area) {
        if (nearBuildings) {
            set.runs.within(area, runsNear);
        } else {
            runsNear.assign(set.count ? 1 : 0, {0, set.count});
        }
        return !runsNear.empty();
    }
    /// Draw the triangles of a set of buildings that findTriangles found with the bound pipeline
    /// (building.vert), in a target whose centre and scale `frame` holds, its depths from `zLo` on.
    /// @return How many.
    size_t drawBuildingTriangles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const BuildingSet& set,
                                 const std::array<float, 4>& frame, double zLo, RenderStats& stats,
                                 std::span<const TriangleRuns::Run> selected = {}) {
        const std::array<float, 12> place{frame[0],
                                          frame[1],
                                          frame[2],
                                          frame[3],
                                          float(lattice.frontZ),
                                          float(lattice.unitsPerMetre),
                                          float(zLo),
                                          float(1 / Lattice::span),
                                          float(rise),
                                          float(walkFrontM)};
        SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
        const SDL_GPUBufferBinding vertices{set.vertices.get(), 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
        size_t drawn = 0;
        for (const auto& run : selected.empty() ? std::span<const TriangleRuns::Run>(runsNear)
                                                : selected) { // in their order, which is the picture's
            SDL_DrawGPUPrimitives(pass, run.count, 1, run.first, 0);
            drawn += run.count;
        }
        stats.draws += selected.empty() ? runsNear.size() : selected.size();
        stats.vertices += drawn;
        return drawn / 3;
    }
    SkinBlock skinBlock(const buildings::Material& m) const {
        constexpr auto& f = buildings::reliefField;
        const auto sizes = buildings::reliefSizes(m);
        const auto net = [](const buildings::ReliefSizes::Network& network) {
            return std::array<float, 4>{float(1 / network.cellM), float(network.warpM),
                                        float(1 / network.warpScaleM), float(network.reachM)};
        };
        return {
            .cellNet = net(sizes.cells),
            .crackleNet = net(sizes.crackle),
            .cellRelief = {float(sizes.riseM), float(m.cellReliefM), float(f.crackM),
                           float(m.crackleStrength * f.crackDepthM)},
            .crackle = {float(sizes.fineCrackM), float(m.crackleStrength * f.fineCrackDepthM),
                        float(f.restCracks), float(f.steepest)},
            .zones = {float(1 / f.zoneM), float(sizes.zonesAbove), float(f.zoneEdge), float(f.finestM)},
            .fading = {float(f.fadeFrom), float(f.fadeTo), 0, 0},
            .seeds = {m.seed, f.cells.seed, f.crackle.seed, f.zoneSeed},
        };
    }
    /// Make the kept slopes of the material's skin hold what `view` shows of the buildings, for
    /// drawBuildings.
    void keepSkin(SDL_GPUCommandBuffer* cmd, const Backdrop& level, const Camera& camera,
                  const Viewport& viewport, const Appearance& look, const Bounds& view, RenderStats& stats) {
        const auto& m = level.buildingMaterial;
        skin.used = (buildingsSet.count || buildingsBehind.count) && m.relief * look.relief > 0 &&
                    (m.cellReliefM > 0 || m.crackleStrength > 0);
        if (!skin.used) {
            return;
        }
        constexpr int step = Skin::step;
        // (a hair less than the next half octave, so that one the view is at stays it)
        const double perMetre =
            std::exp2(std::ceil(2 * std::log2(camera.pixelsPerMeter(viewport)) - 1e-6) / 2);
        // Room for any view of this target at any zoom, which takes up to sqrt(2) texels a pixel, with a
        // texel more around it for the filter, wherever it lies among the strips.
        const auto room = [](int pixels) {
            return (ceilDiv(int(std::ceil(pixels * std::numbers::sqrt2)) + 3, step) + 1) * step;
        };
        if (skin.w != room(width) || skin.h != room(height)) {
            skin.w = room(width);
            skin.h = room(height);
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.width = Uint32(skin.w);
            info.height = Uint32(skin.h);
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            skin.slopes = {SDL_CreateGPUTexture(device, &info), {device}};
            requireGpu(bool(skin.slopes), "Create the buildings' skin");
            skin.held = {};
        }
        if (!skin.sampler) {
            SDL_GPUSamplerCreateInfo sampler{};
            sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
            sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
            skin.sampler = {SDL_CreateGPUSampler(device, &sampler), {device}};
            requireGpu(bool(skin.sampler), "Create the skin's sampler");
        }
        stats.textureBytes += size_t(skin.w) * size_t(skin.h) * 4;
        const auto block = skinBlock(m);
        const std::array shown{buildingsBehind.shown, buildingsSet.shown};
        if (skin.perMetre != perMetre || skin.rise != rise || skin.block != block || skin.shown != shown) {
            skin.held = {};
            skin.perMetre = perMetre;
            skin.rise = rise;
            skin.block = block;
            skin.shown = shown;
        }
        const Area strips =
            Area{int(std::floor(view.left * perMetre)) - 1, int(std::floor(view.top * perMetre)) - 1,
                 int(std::ceil(view.right * perMetre)) + 1, int(std::ceil(view.bottom * perMetre)) + 1}
                .blocks(step);
        const Area needed{strips.x0 * step, strips.y0 * step, strips.x1 * step, strips.y1 * step};
        if (skin.held.contains(needed)) {
            return;
        }
        auto* pass = latticePass(cmd, skin.slopes.get(), skin.w, skin.h, 0, nullptr, true);
        SDL_PushGPUFragmentUniformData(cmd, 0, &block, sizeof(block));
        for (const Area& fresh : without(needed, skin.held)) {
            // the parts of it in each repeat of the texture
            const Area repeats{floorDiv(fresh.x0, skin.w), floorDiv(fresh.y0, skin.h),
                               ceilDiv(fresh.x1, skin.w), ceilDiv(fresh.y1, skin.h)};
            for (int j = repeats.y0; j < repeats.y1; j++) {
                for (int i = repeats.x0; i < repeats.x1; i++) {
                    const Area repeat{i * skin.w, j * skin.h, (i + 1) * skin.w, (j + 1) * skin.h};
                    const Area part = fresh.meet(repeat);
                    const SDL_Rect scissor = part.shifted(-repeat.x0, -repeat.y0).rect();
                    SDL_SetGPUScissor(pass, &scissor);
                    SDL_BindGPUGraphicsPipeline(pass, buildingSkinNone.get());
                    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                    ++stats.draws;
                    SDL_BindGPUGraphicsPipeline(pass, buildingSkin.get());
                    const std::array<float, 4> frame{
                        float((i + .5) * skin.w / perMetre), float((j + .5) * skin.h / perMetre),
                        float(2 * perMetre / skin.w), float(-2 * perMetre / skin.h)};
                    for (const auto* set : {&buildingsBehind, &buildingsSet}) { // as they are drawn
                        if (findTriangles(*set, metresOf(part, perMetre))) {
                            stats.buildings.skin += drawBuildingTriangles(cmd, pass, *set, frame, 0, stats);
                        }
                    }
                }
            }
        }
        SDL_EndGPURenderPass(pass);
        skin.held = needed;
    }
    /// Draw a set of buildings into the active pass (its depth cleared), lit by the lamps too. Those set into
    /// the rock (buildingsSet): the depth of the rock left in front of them first (rockCut.frag, the contact
    /// in front of their fronts), then their triangles in their own order where they lie in front of it, in
    /// the shadows castShadows cast. Those the rock covers: their triangles only, without shadows. Depths as
    /// the models' (paintModels).
    /// @pre findTriangles found those of this set.
    /// @param light The level's light (levelLight()).
    /// @param sun Towards the level's sun (sunlight()).
    void drawBuildings(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const BuildingSet& set,
                       const Backdrop& level, const Camera& camera, const Viewport& viewport,
                       const Appearance& look, const std::array<float, 4>& light,
                       const std::array<float, 3>& sun, RenderStats& stats) {
        const bool setIn = &set == &buildingsSet;
        const auto tiles = setIn ? level.rock : std::span<const TerrainQuad>{};
        const double ppm = camera.pixelsPerMeter(viewport);
        const double zLo = lampDepth() - Lattice::span / 2;
        const std::array<float, 4> frame{float(camera.center.x), float(camera.center.y),
                                         float(2 * ppm / width), float(-2 * ppm / height)};
        SDL_BindGPUGraphicsPipeline(pass, rockCut.get());
        const auto cuts = cutBlock();
        SDL_PushGPUFragmentUniformData(cmd, 1, cuts.data(), sizeof(cuts));
        for (const auto& tile : tiles) {
            if (!tile.drawn) {
                continue;
            }
            const auto place = tileBlock(tile, frame);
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
        auto* lampBuffer = lampTiles.get();
        SDL_BindGPUFragmentStorageBuffers(pass, 0, &lampBuffer, 1);
        // the lattice, the level's light on a building, the lamps and the sky's light
        std::array<float, 96> lit{};
        std::ranges::copy(latticeBlock({}), lit.begin());
        if (!setIn) {
            lit[3] = lit[6] = 0; // the lattice knows nothing of what the rock covers
        }
        lit[8] = buildings::ambientLight;
        // What a lamp as strong as the sun adds to a surface facing it: against a face turned to the viewer
        // in full sun as much as on the rock and the models (levelLight in surfaceLight.glsl).
        const buildings::MeshVertex front{.normal = {0, 0, 1}, .face = buildings::Face::Front};
        lit[9] = light[1] / std::max(light[0] + light[1] * std::max(sun[2], 0.f), 1e-4f) *
                 buildings::lightness(front, sun);
        lit[10] = light[2];
        lit[11] = buildings::directLight;
        std::ranges::copy(lampBlock({}), lit.begin() + 12);
        std::ranges::copy(skyTints, lit.begin() + 48);
        std::ranges::copy(towardsSky, lit.begin() + 56);
        if (setIn && lattice.cast && towardsSky[2] < 0) {
            lit[7] = look.rearWallM;
            lit[59] = look.rearFog;
            const auto casters = capsuleBlock({});
            SDL_PushGPUFragmentUniformData(cmd, 2, casters.data(), sizeof(casters));
        } else {
            SDL_PushGPUFragmentUniformData(cmd, 2, noCapsules.data(), sizeof(noCapsules));
        }
        lit[60] = skyFront;
        lit[61] = float(gameplayDepthM);
        std::ranges::copy(coneBlock(), lit.begin() + 64);
        std::ranges::copy(daylightBlock({}), lit.begin() + 80);
        std::ranges::copy(nightTint, lit.begin() + 88);
        std::ranges::copy(halfBlock(), lit.begin() + 92);
        SDL_PushGPUFragmentUniformData(cmd, 0, lit.data(), sizeof(lit));
        const auto material = ceramicBlock(level, look);
        SDL_PushGPUFragmentUniformData(cmd, 1, &material, sizeof(material));
        const auto& kept = lattice.sets[lattice.current];
        const SDL_GPUTextureSamplerBinding maps[] = {
            {lattice.cast ? sunShadows().get() : noTexture.get(), nearestSampler.get()},
            {lattice.cast ? kept.depth.get() : noTexture.get(), nearestSampler.get()},
            {lampShadows(), nearestSampler.get()},
            {ceramic->surface.get(), ceramic->sampler.get()},
            {ceramic->wear.get(), ceramic->sampler.get()},
            {skin.used ? skin.slopes.get() : noTexture.get(),
             skin.used ? skin.sampler.get() : nearestSampler.get()},
            {daylight ? daylight.get() : noTexture.get(), rockSampler.get()}};
        SDL_BindGPUFragmentSamplers(pass, 0, maps, 7);
        std::span<const TriangleRuns::Run> selected;
        if (set.filter) {
            const auto start = SDL_GetTicksNS();
            const BuildingView view{frame,      float(lattice.frontZ),    float(lattice.unitsPerMetre),
                                    float(zLo), float(1 / Lattice::span), width,
                                    height,     look.gridColumns};
            const bool adaptive = look.occlusion == Occlusion::Adaptive;
            if (!adaptive || set.filter->adaptiveTrial()) {
                const bool hidden = set.filter->filter(*set.shown, view, runsNear, stats.occlusion);

#ifdef PRKOS_INSPECT_VIEW
                if (look.inspect && look.inspect->requestMask && set.filter->ready) {
                    auto& target = *look.inspect;
                    set.filter->mask.inspect(target.coverage, target.columns, target.rows);
                }
#endif
                if (adaptive) {
                    set.filter->benefit(hidden);
                }
                if (hidden && look.occlusion != Occlusion::Observe) {
                    selected = std::span(set.filter->output).first(set.filter->retained);
                }
            }
            stats.occlusion.cpuMs += double(SDL_GetTicksNS() - start) * 1e-6;
        }
        stats.buildings.picture += drawBuildingTriangles(cmd, pass, set, frame, zLo, stats, selected);
    }
    /// Blend the glass of a set of buildings over them, in the pass drawBuildings drew them in: where the
    /// rock left in front of them covers it, it is covered too.
    void drawGlass(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const BuildingSet& set,
                   const Bounds& seen, const Camera& camera, const Viewport& viewport, RenderStats& stats) {
        if (!set.count || !findTriangles(set, seen)) {
            return;
        }
        const double ppm = camera.pixelsPerMeter(viewport);
        SDL_BindGPUGraphicsPipeline(pass, buildingGlass.get());
        std::array<float, 16> lit{};
        std::ranges::copy(skyTints, lit.begin());
        std::ranges::copy(towardsSky, lit.begin() + 8);
        lit[11] = float(rise);
        lit[12] = buildings::ambientLight;
        lit[13] = buildings::directLight;
        SDL_PushGPUFragmentUniformData(cmd, 0, lit.data(), sizeof(lit));
        drawBuildingTriangles(cmd, pass, set,
                              {float(camera.center.x), float(camera.center.y), float(2 * ppm / width),
                               float(-2 * ppm / height)},
                              lampDepth() - Lattice::span / 2, stats);
    }
    /// Make room for a lattice of w x h texels.
    /// @return True when its textures were made anew: what they kept is gone.
    bool reserveLattice(int w, int h) {
        auto& l = lattice;
        const bool fits = w <= l.capacityW && h <= l.capacityH;
        l.roomy = fits && size_t(w) * h * 4 < size_t(l.capacityW) * l.capacityH ? l.roomy + 1 : 0;
        if (fits && l.roomy < Lattice::roomyFor) {
            return false;
        }
        // Making them takes a busy GPU 20 to 40 ms: what one direction needs more does not take from the
        // other, and what a view needed a moment ago it may soon need again.
        const auto room = [&](int needs, int has) {
            const int spare = needs + needs / 8;
            return (std::max(needs > has ? spare : needs, fits ? 0 : has) + 63) / 64 * 64;
        };
        l.capacityW = room(w, l.capacityW);
        l.capacityH = room(h, l.capacityH);
        l.roomy = 0;
        const auto make = [this](int tw, int th, SDL_GPUTextureFormat format) {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.width = Uint32(tw);
            info.height = Uint32(th);
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            info.format = format;
            info.usage = format == depthFormat
                             ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET
                             : SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
            requireGpu(bool(texture), "Create shadow lattice");
            return texture;
        };
        for (auto& kept : l.sets) {
            kept.depth = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
            kept.min4 = make(l.capacityW / 4 + 1, l.capacityH / 4 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
            kept.min16 = make(l.capacityW / 16 + 1, l.capacityH / 16 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
            kept.soft = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        }
        l.hits = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.rows = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.shaded = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.lampHits = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.lampSoft = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.lampShaded = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.ends = make(2 * Lattice::capsules, 2, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        l.depthTest = make(l.capacityW, l.capacityH, depthFormat);
        return true;
    }
    /// Plan this frame's sun shadows (Appearance::shadows): how the sun casts them, as the terrain painter
    /// does (its step 4: TerrainShading, or under the sky's light or without rock
    /// prkos::terrain::paint::shadowRay in the level's view), and where their lattice lies: at the screen's
    /// resolution (at most Lattice::finest texels per unit) times Appearance::shadowDetail, fixed in the
    /// level, around the view with Lattice::step texels or more to spare (where the last frame's lay, while
    /// the view stays well within it), and as far beyond that towards the light as their rays go
    /// (TerrainLayer::prepare paints the rock there).
    /// @return The part of the level whose rock and buildings cast shadows into the lattice.
    Bounds planShadows(const Backdrop& level, const Camera& camera, const Viewport& viewport,
                       const Appearance& look, const Bounds& view) {
        auto& l = lattice;
        l.planned = l.cast = l.lampsCast = l.modelsCast = false;
        l.focus = look.shadowFocus;
        const TerrainQuad* lead = nullptr;
        double nearest = INFINITY;
        for (const auto& tile : level.rock) {
            lead = lead ? lead : &tile;
            nearest = std::min(nearest, double(tile.shading->shadowLimits()[0]));
        }
        // The depths of the frame, which the lamps need too.
        l.unitsPerMetre = lead ? lead->unitsPerMetre : TerrainQuad{}.unitsPerMetre;
        l.frontZ = lead ? lead->frontZ : 0;
        if (!look.shadows) {
            return view;
        }
        if (lead && ownSky && !look.shadowRay) {
            l.ray = lead->shading->shadowRay();
            l.reach = lead->shading->shadowLimits()[2];
        } else {
            const auto rays = look.shadowRay.value_or(
                shadowRay(look.sky.value_or(SkyLight{.towards = towardsSky}), look.perspective));
            l.ray = {float(rays.step[0]), float(rays.step[1]), float(rays.step[2]), float(rays.bias)};
            l.reach = rays.reach;
        }
        // Nothing in the buildings lies in front of their fronts.
        l.nearest = std::min(nearest, l.frontZ);
        l.sunless = look.sky && look.sky->direct <= 0;
        const double ppm = camera.pixelsPerMeter(viewport);
        l.perMetre = std::min(ppm, Lattice::finest * l.unitsPerMetre) * detailScale(look.shadowDetail);
        if (look.stepShadowScale) {
            l.perMetre = l.scales.follow(l.perMetre);
        }
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        const Area seen{int(std::floor(a.x * l.perMetre)), int(std::floor(a.y * l.perMetre)),
                        int(std::ceil(b.x * l.perMetre)), int(std::ceil(b.y * l.perMetre))};
        l.seen = seen;
        const auto& k = l.kept;
        l.keepDepth = look.keepShadowDepth;
        const bool same = k.valid && k.perMetre == l.perMetre;
        const bool turned = same && k.ray != l.ray;
        l.steady = k.valid && k.ray != l.ray ? 0 : std::min(l.steady + 1, Lattice::settled);
        const bool restless = l.keepDepth && l.steady < Lattice::settled;
        const Area needed = seen.grown(Lattice::soften + 2, Lattice::soften + 2);
        if (same && restless && (turned || !l.core.contains(needed))) {
            l.core = needed; // a light that turned may soon turn again: no more than the view
        } else if (!same || turned || !l.core.contains(needed)) {
            const Area around = seen.grown(Lattice::step, Lattice::step);
            constexpr int s = Lattice::step;
            l.core = {floorDiv(around.x0, s) * s, floorDiv(around.y0, s) * s, ceilDiv(around.x1, s) * s,
                      ceilDiv(around.y1, s) * s};
        }
        // the rock there casts into the core and into the texels its softening takes in: as far towards
        // the light as their rays go, so that none ends early at the lattice's edge
        const auto [dx, dy] = rayReach();
        Area whole = l.core.grown(2 * Lattice::soften, 2 * Lattice::soften);
        whole.x0 -= l.ray[0] < 0 ? dx : 0;
        whole.x1 += l.ray[0] > 0 ? dx : 0;
        whole.y0 -= l.ray[1] < 0 ? dy : 0;
        whole.y1 += l.ray[1] > 0 ? dy : 0;
        // It stays where it lies while it holds that and not much more, and shrinks within it; a turning
        // light gets some to spare, so that the depth is not moved with every turn.
        if (same && l.keepDepth) {
            const bool holds = k.whole.contains(whole);
            const Area spare = whole.grown(Lattice::step / 2, Lattice::step / 2);
            if (holds) {
                whole = double(k.whole.size()) < 1.6 * double(whole.size()) ? k.whole : spare.meet(k.whole);
            } else if (restless) {
                whole = spare;
            }
        }
        whole = whole.blocks(16);
        l.ox = whole.x0 * 16;
        l.oy = whole.y0 * 16;
        l.w = (whole.x1 - whole.x0) * 16;
        l.h = (whole.y1 - whole.y0) * 16;
        l.x0 = l.ox / l.perMetre;
        l.y0 = l.oy / l.perMetre;
        l.planned = true;
        return {l.x0, l.x0 + l.w / l.perMetre, l.y0, l.y0 + l.h / l.perMetre};
    }
    /// The most steps a ray of the lattice takes towards the light: the longest shadow, in texels.
    int marchSteps() const {
        const auto& l = lattice;
        return int(std::ceil(l.reach * l.perMetre / l.unitsPerMetre));
    }
    /// Choose this frame's model instances: those reaching into the view are drawn, and those reaching into
    /// the shadow lattice (`reach`, planShadows) cast shadows, from their capsules.
    void placeModels(std::span<const ModelInstance> instances, const Bounds& view, const Bounds& reach
#ifdef PRKOS_INSPECT_VIEW
                     ,
                     ViewInspection* inspection = nullptr
#endif
    ) {
        modelsShown.clear();
        modelsCasting.clear();
        capsules.clear();
        shadowers.clear();
        shownShadowers.clear();
        shadowerOf.assign(instances.size(), -1);
        if (!modelPass) {
            return;
        }
        for (size_t index = 0; index < instances.size(); ++index) {
            const ModelInstance& instance = instances[index];
            const auto b = modelPass->reach(instance, rise);
            if (!b) {
                continue;
            }
            const auto meets = [&b](const Bounds& area) {
                return b->right >= area.left && b->left <= area.right && b->bottom >= area.top &&
                       b->top <= area.bottom;
            };
            int shadower = -1;
            if (lattice.planned && meets(reach)) {
                modelsCasting.push_back(&instance);
                const size_t first = capsules.size();
                modelPass->capsules(instance, capsules);
                if (shadowers.size() == Lattice::casters || capsules.size() > Lattice::capsules ||
                    capsules.size() == first) {
                    capsules.resize(first);
                } else {
                    // the sphere round the box round its capsules
                    constexpr double inf = std::numeric_limits<double>::infinity();
                    std::array<double, 3> lo{inf, inf, inf}, hi{-inf, -inf, -inf};
                    for (size_t c = first; c < capsules.size(); ++c) {
                        const Capsule& k = capsules[c];
                        for (size_t i = 0; i < 3; ++i) {
                            lo[i] = std::min({lo[i], k.a[i] - k.radius, k.b[i] - k.radius});
                            hi[i] = std::max({hi[i], k.a[i] + k.radius, k.b[i] + k.radius});
                        }
                    }
                    shadower = shadowerOf[index] = int(shadowers.size());
                    shadowers.push_back({{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2},
                                         std::hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]) / 2,
                                         first,
                                         capsules.size() - first,
                                         *b});
                }
            }

#ifdef PRKOS_INSPECT_VIEW
            if (inspection) {
                if (inspection->count < inspection->models.size()) {
                    inspection->models[inspection->count++] = {
                        index,           instance.model.id, {b->left, b->top, b->right, b->bottom},
                        instance.depthM, meets(view),       shadower >= 0};
                } else {
                    ++inspection->omitted;
                }
            }
#endif
            if (meets(view)) {
                modelsShown.push_back(&instance);
                shownShadowers.push_back(shadower);
            }
        }
    }
    /// The models' capsules as capsules.glsl takes them, in a frame whose metres are level metres less
    /// `offset`, as the level lies (Capsule): their number and their shadows' soft edge, the sphere round
    /// each one's capsules and where those lie, the capsules.
    static constexpr size_t capsuleFloats = 4 * (1 + 2 * Lattice::casters + 2 * Lattice::capsules);
    static constexpr std::array<float, capsuleFloats> noCapsules{};
    std::array<float, capsuleFloats> capsuleBlock(WorldPoint offset) const {
        std::array<float, capsuleFloats> block{};
        const auto& l = lattice;
        if (!l.cast) {
            return block;
        }
        block[0] = float(shadowers.size());
        block[1] = float((Lattice::soften + .5) / l.perMetre);
        block[2] = float(Lattice::widening);
        const auto placed = [&](float* at, const std::array<double, 3>& p, double w) {
            at[0] = float(p[0] - offset.x);
            at[1] = float(p[1] - offset.y);
            at[2] = float(p[2]);
            at[3] = float(w);
        };
        for (size_t m = 0; m < shadowers.size(); ++m) {
            const Shadower& s = shadowers[m];
            placed(&block[4 + 8 * m], s.centre, s.radius);
            block[8 + 8 * m] = float(s.first);
            block[9 + 8 * m] = float(s.count);
            // A receiver's ray never goes farther from a lamp than its reach. Include the
            // widest penumbra, even when the light hangs just outside the caster sphere.
            unsigned mask = 0;
            for (size_t i = 0; i < lamps.size(); ++i) {
                const auto& lamp = lamps[i];
                // The shadow of a strip widens by up to an eighth of half a turn more (lampCapsulesShadow).
                const double half = lamp.stripLengthM / 2;
                const double widening = Lattice::widening + (half > 0 ? std::numbers::pi / 8 : 0);
                const double r = lamp.reachM + s.radius + block[1] + widening * lamp.reachM;
                const double x = std::max(std::abs(s.centre[0] - lamp.position.x) - half, 0.);
                const double y = s.centre[1] - lamp.position.y;
                if (carrier(lamp) != int(m) && x * x + y * y + s.centre[2] * s.centre[2] <= r * r) {
                    mask |= 1u << i;
                }
            }
            block[10 + 8 * m] = float(mask);
        }
        for (size_t c = 0; c < capsules.size(); ++c) {
            float* at = &block[4 * (1 + 2 * Lattice::casters) + 8 * c];
            placed(at, capsules[c].a, capsules[c].radius);
            placed(at + 4, capsules[c].b, 0);
        }
        return block;
    }
    /// The direction towards the sun as the level lies (x right, y down, z behind the gameplay plane; unit),
    /// and how far the shadows' rays go along it, metres: drawn, the lattice's ray moves ray[0], ray[1] and
    /// comes ray[2] nearer per metre, and what lies d metres further back is drawn rise x d higher.
    std::array<float, 4> sunAsLaid() const {
        const auto& l = lattice;
        const double x = l.ray[0], y = l.ray[1] - rise * l.ray[2], z = -l.ray[2];
        const double n = std::max(std::sqrt(x * x + y * y + z * z), 1e-9);
        return {float(x / n), float(y / n), float(z / n), float(marchSteps() / l.perMetre * n)};
    }
    /// The texels of the level a rock tile covers in the lattice, and a box of level metres (with one to
    /// spare).
    Area texelsOf(const TerrainQuad& tile) const {
        return texelsOf(tile.topLeft.x, tile.topLeft.y, tile.bottomRight.x, tile.bottomRight.y);
    }
    Area texelsOf(const Bounds& b) const {
        return texelsOf(b.left, b.top, b.right, b.bottom);
    }
    Area texelsOf(double left, double top, double right, double bottom) const {
        const double k = lattice.perMetre;
        return {int(std::floor(left * k)) - 1, int(std::floor(top * k)) - 1, int(std::ceil(right * k)) + 1,
                int(std::ceil(bottom * k)) + 1};
    }
    /// What casts into the lattice this frame, in order (Lattice::Source): the rock tiles, the buildings, and
    /// what those take of the rock, which changes the rock's depth where it is drawn: between where its front
    /// is drawn and as much higher as its deepest part rises (terrainCut.glsl).
    std::vector<Caster> castersOf(const Backdrop& level) const {
        std::vector<Caster> casters;
        for (const auto& tile : level.rock) {
            if (!tile.casts) {
                continue;
            }
            casters.push_back(
                {{std::uintptr_t(tile.geometry), tile.upload}, 0, Caster::Kind::Rock, texelsOf(tile)});
        }
        if (buildingsSet.count) {
            casters.push_back({{buildingUploads, 0},
                               buildingsSet.count,
                               Caster::Kind::Buildings,
                               texelsOf(buildingsSet.runs.bounds())});
        }
        if (cut) {
            const auto& f = *cutShown;
            const double top = f.origin.y + walkFrontM;
            casters.push_back(
                {{cutUploads, 0},
                 std::bit_cast<std::uint32_t>(float(rise)),
                 Caster::Kind::Cut,
                 texelsOf(f.origin.x, top - rise * cutDepthM, f.origin.x + (f.width - 1) / f.perMetre,
                          top + (f.height - 1) / f.perMetre)});
        }
        std::ranges::sort(casters);
        return casters;
    }
    /// How far a ray of the lattice goes towards the light (marchSteps), in texels along x and along y.
    std::array<int, 2> rayReach() const {
        const auto& l = lattice;
        const double steps = marchSteps();
        return {int(std::ceil(std::abs(l.ray[0]) * steps)) + 1,
                int(std::ceil(std::abs(l.ray[1]) * steps)) + 1};
    }
    /// The texels whose rays towards the sun can pass through `a` (texels of the level): `a` moved away from
    /// the sun as far as the longest shadow, in pieces along the way, as many as cover the least.
    std::vector<Area> swept(const Area& a) const {
        const auto& l = lattice;
        const auto [dx, dy] = rayReach();
        const int sx = l.ray[0] > 0   ? -1
                       : l.ray[0] < 0 ? 1
                                      : 0,
                  sy = l.ray[1] > 0   ? -1
                       : l.ray[1] < 0 ? 1
                                      : 0;
        const double size = std::max(1., double(a.x1 - a.x0) * double(a.y1 - a.y0));
        const int pieces = std::clamp(int(std::lround(std::sqrt(double(dx) * dy / size))), 1, 16);
        const auto moved = [&](int i) { return a.shifted(sx * (dx * i / pieces), sy * (dy * i / pieces)); };
        std::vector<Area> areas;
        for (int i = 0; i < pieces; i++) {
            // between two places the way is straight: the box around both holds it
            areas.push_back(moved(i).join(moved(i + 1)).grown(1, 1));
        }
        return areas;
    }
    /// `a` (texels of the level) in texels of the lattice's textures.
    Area inLattice(const Area& a) const {
        return a.shifted(-lattice.ox, -lattice.oy);
    }
    /// Copy `areas` of `from` into `to`, each moved by (dx, dy) texels.
    static void copyAreas(SDL_GPUCopyPass* copy, SDL_GPUTexture* from, SDL_GPUTexture* to,
                          std::span<const Area> areas, int dx = 0, int dy = 0) {
        for (const Area& a : areas) {
            if (a.empty()) {
                continue;
            }
            SDL_GPUTextureLocation source{}, target{};
            source.texture = from;
            source.x = Uint32(a.x0);
            source.y = Uint32(a.y0);
            target.texture = to;
            target.x = Uint32(a.x0 + dx);
            target.y = Uint32(a.y0 + dy);
            SDL_CopyGPUTextureToTexture(copy, &source, &target, Uint32(a.x1 - a.x0), Uint32(a.y1 - a.y0), 1,
                                        false);
        }
    }
    /// The blocks of n x n texels `areas` (texels of the lattice) touch, within the lattice's.
    std::vector<Area> blocksOf(std::span<const Area> areas, int n) const {
        const Area within{0, 0, ceilDiv(lattice.w, n), ceilDiv(lattice.h, n)};
        std::vector<Area> blocks;
        for (const Area& a : areas) {
            blocks.push_back(a.blocks(n).meet(within));
        }
        return blocks;
    }
    /// Move the kept shadows from where the lattice lay (`before`, texels of the level) to where it lies
    /// now: what both hold is copied into the other set, which takes over; the shadows themselves only where
    /// `shadows` says they still hold. @return How many texels both hold.
    size_t moveKept(SDL_GPUCommandBuffer* cmd, const Area& before, bool shadows) {
        auto& l = lattice;
        const Area now{l.ox, l.oy, l.ox + l.w, l.oy + l.h};
        const auto& from = l.sets[l.current];
        l.current = 1 - l.current;
        const auto& to = l.sets[l.current];
        const Area both = before.meet(now).shifted(-before.x0, -before.y0);
        if (both.empty()) {
            return 0;
        }
        // Both corners are multiples of 16: the blocks of the coarser levels line up.
        const int dx = before.x0 - now.x0, dy = before.y0 - now.y0;
        auto* copy = SDL_BeginGPUCopyPass(cmd);
        copyAreas(copy, from.depth.get(), to.depth.get(), std::span(&both, 1), dx, dy);
        if (shadows) {
            copyAreas(copy, from.soft.get(), to.soft.get(), std::span(&both, 1), dx, dy);
        }
        const Area four = both.blocks(4), sixteen = both.blocks(16);
        copyAreas(copy, from.min4.get(), to.min4.get(), std::span(&four, 1), dx / 4, dy / 4);
        copyAreas(copy, from.min16.get(), to.min16.get(), std::span(&sixteen, 1), dx / 16, dy / 16);
        SDL_EndGPUCopyPass(copy);
        return size_t(both.size());
    }
    /// A pass of `pipeline` over each of `areas` of `target` (its texels), w x h of them in use, keeping
    /// the rest of it.
    void texelPass(SDL_GPUCommandBuffer* cmd, const Pipeline& pipeline, SDL_GPUTexture* target, int w, int h,
                   std::initializer_list<SDL_GPUTexture*> sources, std::span<const float> uniform,
                   std::span<const Area> areas, RenderStats& stats) {
        if (areas.empty()) {
            return;
        }
        auto* pass = latticePass(cmd, target, w, h, 0, nullptr, true);
        SDL_BindGPUGraphicsPipeline(pass, pipeline.get());
        std::vector<SDL_GPUTextureSamplerBinding> maps;
        for (auto* source : sources) {
            maps.push_back({source, nearestSampler.get()});
        }
        SDL_BindGPUFragmentSamplers(pass, 0, maps.data(), Uint32(maps.size()));
        SDL_PushGPUFragmentUniformData(cmd, 0, uniform.data(), Uint32(uniform.size_bytes()));
        for (const Area& a : areas) {
            const SDL_Rect scissor = a.rect();
            SDL_SetGPUScissor(pass, &scissor);
            SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
            ++stats.draws;
        }
        SDL_EndGPURenderPass(pass);
    }
    /// The depth of the rock and of the buildings, whichever lies nearest, into the kept set within `areas`
    /// (texels of the lattice, apart from each other); then the nearest depth of their blocks.
    void castDepth(SDL_GPUCommandBuffer* cmd, const Backdrop& level, std::span<const Area> areas,
                   RenderStats& stats) {
        auto& l = lattice;
        auto& kept = l.sets[l.current];
        // nothing there yet: the shadow lattice's far depth (shadowMin over no texels at all)
        texelPass(cmd, shadowMin, kept.depth.get(), l.w, l.h, {kept.min4.get()}, std::array<float, 4>{},
                  areas, stats);
        const double zLo = l.zLo();
        const WorldPoint centre{l.x0 + l.w / 2. / l.perMetre, l.y0 + l.h / 2. / l.perMetre};
        // the depth of the rock and of the buildings: the nearest stays
        auto* pass = latticePass(cmd, kept.depth.get(), l.w, l.h, 0, l.depthTest.get(), true);
        const auto cuts = cutBlock(); // the rock buildings take casts none
        for (const Area& a : areas) {
            const SDL_Rect scissor = a.rect();
            SDL_SetGPUScissor(pass, &scissor);
            // the area drawn, in texels of the level: what lies elsewhere is left out
            const Area here = a.shifted(l.ox, l.oy);
            SDL_BindGPUGraphicsPipeline(pass, rockDepth.get());
            for (const auto& tile : level.rock) {
                if (!tile.casts || texelsOf(tile).meet(here).empty()) {
                    continue;
                }
                const auto place =
                    tileBlock(tile, {float(centre.x), float(centre.y), float(2 * l.perMetre / l.w),
                                     float(-2 * l.perMetre / l.h)});
                SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
                const std::array<float, 4> zero{tile.shading->shadowLimits()[1], float(zLo),
                                                float(1 / Lattice::span), 0};
                SDL_PushGPUFragmentUniformData(cmd, 0, zero.data(), sizeof(zero));
                SDL_PushGPUFragmentUniformData(cmd, 1, cuts.data(), sizeof(cuts));
                const SDL_GPUTextureSamplerBinding maps[] = {
                    {tile.geometry, nearestSampler.get()}, {tile.light, nearestSampler.get()}, cutBinding()};
                SDL_BindGPUFragmentSamplers(pass, 0, maps, 3);
                SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
                ++stats.draws;
            }
            if (findTriangles(buildingsSet, metresOf(here, l.perMetre))) {
                SDL_BindGPUGraphicsPipeline(pass, buildingDepth.get());
                stats.buildings.depth +=
                    drawBuildingTriangles(cmd, pass, buildingsSet,
                                          {float(centre.x), float(centre.y), float(2 * l.perMetre / l.w),
                                           float(-2 * l.perMetre / l.h)},
                                          zLo, stats);
            }
        }
        SDL_EndGPURenderPass(pass);
        // the nearest depth of their blocks of 4 x 4 and 16 x 16 texels
        const int w4 = ceilDiv(l.w, 4), h4 = ceilDiv(l.h, 4);
        texelPass(cmd, shadowMin, kept.min4.get(), w4, h4, {kept.depth.get()},
                  std::array<float, 4>{float(l.w), float(l.h), 0, 0}, blocksOf(areas, 4), stats);
        texelPass(cmd, shadowMin, kept.min16.get(), ceilDiv(l.w, 16), ceilDiv(l.h, 16), {kept.min4.get()},
                  std::array<float, 4>{float(w4), float(h4), 0, 0}, blocksOf(areas, 16), stats);
    }
    /// The sun's shadow of the texels `areas` (of the lattice) into the kept set, softened: the rays, one
    /// texel per step towards the light, of those and of the texels the softening takes in.
    void castSun(SDL_GPUCommandBuffer* cmd, std::span<const Area> areas, RenderStats& stats) {
        if (areas.empty()) {
            return;
        }
        auto& l = lattice;
        auto& kept = l.sets[l.current];
        const Area whole{0, 0, l.w, l.h};
        const double perUnit = l.perMetre / l.unitsPerMetre;
        const std::array<float, 8> march{l.ray[0],   l.ray[1],         float(l.ray[2] / perUnit),
                                         l.ray[3],   float(l.nearest), float(marchSteps()),
                                         float(l.w), float(l.h)};
        constexpr int r = Lattice::soften;
        std::vector<Area> rays, rows, soft;
        for (const Area& a : areas) {
            rays.push_back(a.grown(2 * r, 2 * r).meet(whole));
            rows.push_back(a.grown(r, 2 * r).meet(whole));
            soft.push_back(a.grown(r, r).meet(whole));
        }
        texelPass(cmd, shadowMarch, l.hits.get(), l.w, l.h,
                  {kept.depth.get(), kept.min4.get(), kept.min16.get()}, march, rays, stats);
        // along the rows into `rows`, then along the columns into the kept softened shadow
        texelPass(cmd, shadowSoften, l.rows.get(), l.w, l.h, {l.hits.get()},
                  std::array<float, 4>{float(l.w), float(l.h), float(r), 0}, rows, stats);
        texelPass(cmd, shadowSoften, kept.soft.get(), l.w, l.h, {l.rows.get()},
                  std::array<float, 4>{float(l.w), float(l.h), float(r), 1}, soft, stats);
    }
    /// Cast the shadows planShadows() planned, for drawRock, drawBuildings and paintModels: step 4 of the
    /// terrain painter on the lattice, from the depth of the rock painted as its surface and of the buildings
    /// set into it, whichever lies nearest. What those cast is kept and cast again only where it changed
    /// (Lattice); the models' shadows are laid over it where the view shows it.
    void castShadows(SDL_GPUCommandBuffer* cmd, const Backdrop& level, const Camera& camera,
                     const Viewport& viewport, RenderStats& stats) {
        auto& l = lattice;
        if (!l.planned || (level.rock.empty() && !buildingsSet.count && modelsCasting.empty())) {
            return;
        }
        auto& k = l.kept;
        if (reserveLattice(l.w, l.h)) {
            k.valid = false;
        }
        // what the rock and the buildings cast anew (texels of the level): all of it, or where the lattice
        // came to lie and where they changed
        const Area whole{l.ox, l.oy, l.ox + l.w, l.oy + l.h};
        auto casters = castersOf(level);
        auto& work = stats.shadows;
        using Cause = ShadowWork::Cause;
        const bool scaled = k.perMetre != l.perMetre || k.nearest != l.nearest ||
                            k.unitsPerMetre != l.unitsPerMetre || k.frontZ != l.frontZ;
        const bool turned = k.ray != l.ray;
        std::vector<Area> depths, rays;
        if (!k.valid || scaled || (turned && !l.keepDepth)) {
            depths = {whole};
            rays = {l.core};
            work.cause = !k.valid ? Cause::First : scaled ? Cause::Scale : Cause::Light;
        } else {
            if (k.whole != whole) {
                work.moved = moveKept(cmd, k.whole, !turned);
                depths = without(whole, k.whole);
                work.cause = Cause::Moved;
            }
            // the depth is the same in any light: only the rays go another way
            rays = turned ? std::vector{l.core} : without(l.core, k.core);
            std::vector<Caster> changed;
            std::ranges::set_symmetric_difference(casters, k.casters, std::back_inserter(changed));
            for (const Caster& c : changed) {
                depths.push_back(c.area);
            }
            if (turned) {
                work.cause = Cause::Light;
            } else if (work.cause == Cause::Nothing && !rays.empty()) {
                work.cause = Cause::Moved;
            } else if (work.cause == Cause::Nothing && !changed.empty()) {
                work.cause = Cause::Casters;
            }
        }
        depths = tidy(std::move(depths), whole);
        for (const Area& a : depths) {
            std::ranges::copy(swept(a), std::back_inserter(rays));
        }
        // without the sun's light its shadows are not looked at; when it comes back they are cast anew
        rays = l.sunless ? std::vector<Area>{} : tidy(std::move(rays), l.core);
        for (auto* areas : {&depths, &rays}) {
            for (auto& a : *areas) {
                a = inLattice(a);
            }
        }
        const auto texels = [](std::span<const Area> areas) {
            size_t sum = 0;
            for (const Area& a : areas) {
                sum += size_t(a.size());
            }
            return sum;
        };
        work.depth = texels(depths);
        work.rays = texels(rays);
        work.lattice = size_t(l.w) * size_t(l.h);
        if (!depths.empty()) {
            castDepth(cmd, level, depths, stats);
        }
        castSun(cmd, rays, stats);
        k = {true,
             l.perMetre,
             l.nearest,
             l.unitsPerMetre,
             l.frontZ,
             l.ray,
             whole,
             l.sunless ? Area{} : l.core,
             std::move(casters)};
        l.cast = true;
        castLamps(cmd, camera, viewport, stats);
        shadeModels(cmd, stats);
        shadeCapsules(cmd, stats);
        stats.targetBytes += l.bytes();
        stats.shadowBytes = l.bytes();
    }
    /// Lay the models' shadows over the sun's and the lamps' where the view shows them (modelShadow.frag):
    /// into `shaded` and `lampShaded`, which the rock and the buildings take instead.
    void shadeModels(SDL_GPUCommandBuffer* cmd, RenderStats& stats) {
        auto& l = lattice;
        if (shadowers.empty()) {
            return;
        }
        auto& kept = l.sets[l.current];
        const Area inUse{0, 0, l.w, l.h};
        const Area seen = inLattice(l.seen.grown(2, 2)).meet(inUse);
        // the sun's: what the rock and the buildings cast, then the models' over it where their shadows can
        // reach (within their soft edge of the boxes round them, and as far as the rays go)
        const auto sun = sunAsLaid();
        const int soft =
            int(std::ceil(((Lattice::soften + .5) / l.perMetre + Lattice::widening * sun[3]) * l.perMetre));
        std::vector<Area> shade;
        for (const Shadower& m : shadowers) {
            const auto& b = m.drawn;
            const Area drawn = texelsOf(b.left, b.top, b.right, b.bottom).grown(soft, soft);
            std::ranges::copy(swept(drawn), std::back_inserter(shade));
        }
        shade = tidy(std::move(shade), l.seen.grown(2, 2));
        for (auto& a : shade) {
            a = inLattice(a);
        }
        auto* copy = SDL_BeginGPUCopyPass(cmd);
        copyAreas(copy, kept.soft.get(), l.shaded.get(), std::span(&seen, 1));
        SDL_EndGPUCopyPass(copy);
        std::array<float, 28 + capsuleFloats> block{float(1 / l.perMetre), float(lampDepth()),
                                                    float(1 / l.unitsPerMetre), float(rise)};
        const WorldPoint corner{l.x0, l.y0};
        std::ranges::copy(capsuleBlock(corner), block.begin() + 28);
        std::ranges::copy(sun, block.begin() + 4);
        texelPass(cmd, modelShadow, l.shaded.get(), l.w, l.h, {kept.depth.get(), kept.soft.get()}, block,
                  shade, stats);
        // the lamps': where they cast theirs, which hang in the gameplay plane
        if (l.lampsCast) {
            block[4] = float(lamps.size());
            for (size_t i = 0; i < lamps.size(); ++i) {
                block[8 + 4 * i] = float(lamps[i].position.x - corner.x);
                block[9 + 4 * i] = float(lamps[i].position.y - corner.y);
                block[10 + 4 * i] = lamps[i].reachM;
                block[11 + 4 * i] = float(carrier(lamps[i]));
            }
            std::ranges::copy(halfBlock(), block.begin() + 24);
            texelPass(cmd, lampModelShadow, l.lampShaded.get(), l.w, l.h,
                      {kept.depth.get(), l.lampSoft.get()}, block, l.lampAreas, stats);
        }
        l.modelsCast = true;
    }
    /// The shadows the rock and the buildings cast at both ends of each capsule of the models
    /// (modelSamples.frag): into `ends`, which model.vert spreads over each model.
    void shadeCapsules(SDL_GPUCommandBuffer* cmd, RenderStats& stats) {
        auto& l = lattice;
        if (capsules.empty()) {
            return;
        }
        auto& kept = l.sets[l.current];
        const double perUnit = l.perMetre / l.unitsPerMetre;
        const Area core = inLattice(l.core);
        std::array<float, 40 + 8 * Lattice::capsules> block{l.ray[0],
                                                            l.ray[1],
                                                            float(l.ray[2] / perUnit),
                                                            l.ray[3],
                                                            float(l.nearest),
                                                            float(marchSteps()),
                                                            float(l.w),
                                                            float(l.h),
                                                            float(core.x0),
                                                            float(core.y0),
                                                            float(core.x1),
                                                            float(core.y1),
                                                            float(l.lampView.x0),
                                                            float(l.lampView.y0),
                                                            float(l.lampView.x1),
                                                            float(l.lampView.y1),
                                                            float(1 / l.perMetre),
                                                            float(1 / l.unitsPerMetre),
                                                            float(rise),
                                                            float(l.lampsCast ? lamps.size() : 0)};
        for (size_t i = 0; i < lamps.size() && l.lampsCast; ++i) {
            block[20 + 4 * i] = float((lamps[i].position.x - l.x0) * l.perMetre);
            block[21 + 4 * i] = float((lamps[i].position.y - l.y0) * l.perMetre);
            block[22 + 4 * i] = float(lampDepth());
            block[23 + 4 * i] = float(lamps[i].reachM);
        }
        std::ranges::copy(halfBlock(), block.begin() + 36);
        // each end where it is drawn, rise x its depth higher, in the lattice's texels, and its depth
        for (size_t c = 0; c < capsules.size(); ++c) {
            for (size_t k = 0; k < 2; ++k) {
                const auto& p = k == 0 ? capsules[c].a : capsules[c].b;
                float* at = &block[40 + 8 * c + 4 * k];
                at[0] = float((p[0] - l.x0) * l.perMetre);
                at[1] = float((p[1] - rise * p[2] - l.y0) * l.perMetre);
                at[2] = float(lampDepth() + p[2] * l.unitsPerMetre);
            }
        }
        const Area ends{0, 0, int(2 * capsules.size()), 2};
        texelPass(cmd, modelSamples, l.ends.get(), 2 * int(Lattice::capsules), 2,
                  {kept.depth.get(), kept.min4.get(), kept.min16.get(), kept.soft.get(), l.lampSoft.get()},
                  block, std::span(&ends, 1), stats);
    }
    /// The lamps' shadows over the view: a ray from each texel to each lamp within its reach, a channel each,
    /// softened.
    void castLamps(SDL_GPUCommandBuffer* cmd, const Camera& camera, const Viewport& viewport,
                   RenderStats& stats) {
        auto& l = lattice;
        if (lamps.empty()) {
            return;
        }
        auto& kept = l.sets[l.current];
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        // where the view needs shadows: the rays start there (and one texel more for the softening)
        const int vx = std::max(0, int((a.x - l.x0) * l.perMetre) - 3),
                  vy = std::max(0, int((a.y - l.y0) * l.perMetre) - 3);
        const Area view =
            Area{vx, vy, vx + int((b.x - a.x) * l.perMetre) + 7, vy + int((b.y - a.y) * l.perMetre) + 7}.meet(
                {0, 0, l.w, l.h});
        l.lampView = view;
        l.lampAreas.clear();
        if (view.empty()) {
            return;
        }
        // Projecting a sphere stretches its vertical radius by the length of (1, rise).
        // Rewrite the blur taps and the four neighbouring samples even for a moving lamp.
        const double stretch = std::hypot(1., rise);
        constexpr int margin = Lattice::soften + 1;
        std::array<float, 32> towards{l.ray[3],    float(l.nearest),      float(l.w),
                                      float(l.h),  float(1 / l.perMetre), float(1 / l.unitsPerMetre),
                                      float(rise), float(lamps.size())};
        for (size_t i = 0; i < lamps.size(); ++i) {
            towards[8 + 4 * i] = float((lamps[i].position.x - l.x0) * l.perMetre);
            towards[9 + 4 * i] = float((lamps[i].position.y - l.y0) * l.perMetre);
            towards[10 + 4 * i] = float(lampDepth());
            towards[11 + 4 * i] = lamps[i].reachM;
            const double x = towards[8 + 4 * i], y = towards[9 + 4 * i];
            const double r = lamps[i].reachM * l.perMetre;
            const double across = r + lamps[i].stripLengthM / 2 * l.perMetre;
            const auto bound = [](double value, int lo, int hi) {
                return int(std::clamp(value, double(lo), double(hi)));
            };
            const Area area{bound(std::floor(x - across) - margin, view.x0, view.x1),
                            bound(std::floor(y - r * stretch) - margin, view.y0, view.y1),
                            bound(std::ceil(x + across) + margin, view.x0, view.x1),
                            bound(std::ceil(y + r * stretch) + margin, view.y0, view.y1)};
            if (!area.empty()) {
                l.lampAreas.push_back(area);
            }
        }
        if (l.lampAreas.empty()) {
            return;
        }
        std::ranges::copy(halfBlock(), towards.begin() + 28);
        if (l.lampAreas.size() > 1) {
            l.lampAreas = tidy(std::move(l.lampAreas), view);
            long long covered = 0;
            for (const auto& area : l.lampAreas) {
                covered += area.size();
            }
            // Avoid extra draws when the lamps already fill most of the view.
            if (covered * 4 >= view.size() * 3) {
                l.lampAreas.assign(1, view);
            }
        }
        SDL_GPUTexture* coarse = noTexture.get();
        if (l.focus) {
            // Borrow the model pass's output until shadeModels. The lattice origin is a
            // multiple of 16, so each 2x2 footprint stays fixed in world space while panning.
            const auto areas = blocksOf(l.lampAreas, 2);
            towards[27] = -1;
            texelPass(cmd, lampMarch, l.lampShaded.get(), l.w / 2, l.h / 2,
                      {kept.depth.get(), kept.min4.get(), kept.min16.get(), coarse}, towards, areas, stats);
            coarse = l.lampShaded.get();
            towards[24] = float((l.focus->x - l.x0) * l.perMetre);
            towards[25] = float((l.focus->y - l.y0) * l.perMetre);
            towards[26] = float(2.2 * l.perMetre);
            towards[27] = float(std::max(1., .55 * l.perMetre));
        }
        texelPass(cmd, lampMarch, l.lampHits.get(), l.w, l.h,
                  {kept.depth.get(), kept.min4.get(), kept.min16.get(), coarse}, towards, l.lampAreas, stats);
        // along the rows into `lampSoft`, then along the columns back into `lampHits`, which then trade
        // places
        for (const float axis : {0.f, 1.f}) {
            texelPass(cmd, lampSoften, (axis == 0 ? l.lampSoft : l.lampHits).get(), l.w, l.h,
                      {(axis == 0 ? l.lampHits : l.lampSoft).get()},
                      std::array<float, 4>{float(l.w), float(l.h), float(Lattice::soften), axis}, l.lampAreas,
                      stats);
        }
        std::swap(l.lampHits, l.lampSoft);
        l.lampsCast = true;
    }
    /// The shadows rock and buildings are drawn in (castShadows): the sun's and the lamps', with the models'
    /// when they cast them.
    const Texture& sunShadows() const {
        const auto& l = lattice;
        return l.modelsCast ? l.shaded : l.sets[l.current].soft;
    }
    SDL_GPUTexture* lampShadows() const {
        const auto& l = lattice;
        return !l.lampsCast ? noTexture.get() : (l.modelsCast ? l.lampShaded : l.lampSoft).get();
    }
    /// A rock tile as terrain.vert takes it, in a target whose centre and scale `frame` holds.
    static std::array<float, 12> tileBlock(const TerrainQuad& tile, const std::array<float, 4>& frame) {
        return {frame[0],
                frame[1],
                frame[2],
                frame[3],
                float(tile.topLeft.x),
                float(tile.topLeft.y),
                float(tile.bottomRight.x),
                float(tile.bottomRight.y),
                tile.part[0],
                tile.part[1],
                tile.part[2],
                tile.part[3]};
    }
    /// Draw rock tiles into the active pass, lit by the level's sun in the shadows castShadows cast, and by
    /// the lamps in theirs, as the buildings are.
    void drawRock(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<const TerrainQuad> tiles,
                  const Camera& camera, const Viewport& viewport, RenderStats& stats) {
        SDL_BindGPUGraphicsPipeline(pass, rock.get());
        auto* lampBuffer = lampTiles.get();
        SDL_BindGPUFragmentStorageBuffers(pass, 0, &lampBuffer, 1);
        // the lattice, the lamps and the sky's light, in level metres
        std::array<float, 76> light{};
        std::ranges::copy(latticeBlock({}), light.begin());
        std::ranges::copy(lampBlock({}), light.begin() + 8);
        std::ranges::copy(skyTints, light.begin() + 44);
        light[52] = skyFront;
        std::ranges::copy(coneBlock(), light.begin() + 56);
        std::ranges::copy(halfBlock(), light.begin() + 72);
        SDL_PushGPUFragmentUniformData(cmd, 0, light.data(), sizeof(light));
        const auto cuts = cutBlock(); // what the buildings take is not drawn
        SDL_PushGPUFragmentUniformData(cmd, 2, cuts.data(), sizeof(cuts));
        const TerrainShading* pushed = nullptr;
        TerrainShading lit; // a tile's shading towards the sky's light, when it is not the level's own
        const double ppm = camera.pixelsPerMeter(viewport);
        const std::array<float, 4> frame{float(camera.center.x), float(camera.center.y),
                                         float(2 * ppm / width), float(-2 * ppm / height)};
        for (const auto& tile : tiles) {
            if (!tile.drawn) {
                continue;
            }
            if (tile.shading != pushed) {
                const float* block = tile.shading->block.data();
                if (!ownSky) {
                    lit.block = tile.shading->block;
                    const auto& t = towardsSky;
                    const float across = std::hypot(t[0], t[1]);
                    std::ranges::copy(std::array{t[0], t[1], t[2], across != 0 ? across : 1.f},
                                      lit.block.begin());
                    block = lit.block.data();
                }
                SDL_PushGPUFragmentUniformData(cmd, 1, block, sizeof(tile.shading->block));
                pushed = tile.shading;
            }
            const auto place = tileBlock(tile, frame);
            SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
            const auto bound = [this](SDL_GPUTexture* texture) {
                return SDL_GPUTextureSamplerBinding{texture, rockSampler.get()};
            };
            const auto shadow = [this](const Texture& texture) {
                return SDL_GPUTextureSamplerBinding{lattice.cast ? texture.get() : noTexture.get(),
                                                    nearestSampler.get()};
            };
            const SDL_GPUTextureSamplerBinding maps[] = {bound(tile.geometry),
                                                         bound(tile.light),
                                                         bound(tile.material),
                                                         shadow(sunShadows()),
                                                         shadow(lattice.sets[lattice.current].depth),
                                                         {lampShadows(), nearestSampler.get()},
                                                         cutBinding()};
            SDL_BindGPUFragmentSamplers(pass, 0, maps, 7);
            SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
            ++stats.draws;
            stats.vertices += 6;
        }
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
        info.format = depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        Texture nextDepth{SDL_CreateGPUTexture(device, &info), {device}};
        requireGpu(bool(nextDepth), "Create viewport depth");
        canvas = std::move(next);
        depthTarget = std::move(nextDepth);
        colorTarget = gpu;
        width = w;
        height = h;
    }
    /// The bytes of the canvas and its depth: four a texel each.
    size_t targetBytes() const {
        return size_t(width) * size_t(height) * 8;
    }
    /// A pass on the canvas, cleared first if `first`; its depth cleared to far if `depthTested`
    /// (buildings, models).
    SDL_GPURenderPass* beginPass(SDL_GPUCommandBuffer* cmd, bool first, bool depthTested = false,
                                 SDL_GPUTexture* destination = nullptr) {
        SDL_GPUColorTargetInfo target{};
        target.texture = destination ? destination : colorTarget;
        target.load_op = first ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = depthTarget.get();
        depth.clear_depth = 1;
        depth.load_op = depthTested ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
        depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        return SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
    }
    /// Record this frame's models in the view (placeModels) into the active pass, lit by the level's
    /// light: `light` (levelLight()), the sun `towards` them, the lamps, and when `level` is set the shadows
    /// castShadows cast and the daylight. In the camera's frame, so that the numbers stay small.
    void paintModels(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Camera& camera,
                     const Viewport& viewport, const std::array<float, 3>& towards, View view,
                     const std::array<float, 4>& light, bool level, RenderStats& stats) {
        std::array<float, sunFloats> sun{};
        std::ranges::copy(latticeBlock(camera.center), sun.begin());
        std::ranges::copy(light, sun.begin() + 8);
        std::ranges::copy(lampBlock(camera.center), sun.begin() + 12);
        if (level) {
            std::ranges::copy(daylightBlock(camera.center), sun.begin() + 48);
        }
        std::ranges::copy(skyTints, sun.begin() + 56);
        std::ranges::copy(coneBlock(), sun.begin() + 64);
        std::ranges::copy(nightTint, sun.begin() + 80);
        std::ranges::copy(halfBlock(), sun.begin() + 84);
        const auto& l = lattice;
        if (level) {
            sun[7] = l.cast && towards[2] < 0 ? rearWallM : 0.f;
            sun[54] = skyFront;
            sun[55] = float(gameplayDepthM);
        }
        const bool cast = l.cast && !capsules.empty();
        const ModelLightMaps maps{
            {level && daylight ? daylight.get() : noTexture.get(), rockSampler.get()},
            {cast ? l.ends.get() : noTexture.get(), nearestSampler.get()},
            {l.cast ? l.sets[l.current].depth.get() : noTexture.get(), nearestSampler.get()},
            lampTiles.get()};
        std::array<float, 4 + capsuleFloats> shadows{};
        if (l.cast) {
            std::ranges::copy(sunAsLaid(), shadows.begin());
            std::ranges::copy(capsuleBlock(camera.center), shadows.begin() + 4);
        }
        // Depth-tested among themselves over the whole span of depths the lattice tells apart, centred on the
        // gameplay plane.
        const double ppm = camera.pixelsPerMeter(viewport);
        const ModelFrame frame{
            camera.center,         {2 * ppm / width, -2 * ppm / height}, rise,         lampDepth(),
            lattice.unitsPerMetre, lampDepth() - Lattice::span / 2,      Lattice::span};
        modelPass->drawColour(cmd, pass, modelsShown, shownShadowers, frame, sun, shadows,
                              {towards[0], towards[1], towards[2], float(view)}, maps, stats);
    }
    /// Submit the frame's commands, waiting for the GPU when `synchronize` (profiling) is set, and composite
    /// the canvas into the SDL render target.
    void submit(SDL_GPUCommandBuffer* cmd, bool synchronize, Uint64 start, RenderStats& stats,
                bool composite = true) {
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
        if (composite) {
            requireGpu(SDL_RenderTexture(renderer, canvas.get(), nullptr, nullptr),
                       "Composite painterly canvas");
        }
        stats.frameMs = since(start) - stats.fenceMs;
    }
};
PainterlyRenderer::PainterlyRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer,
                                     const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(device, renderer, assets)) {}
PainterlyRenderer::~PainterlyRenderer() = default;
void PainterlyRenderer::opticalCasters(std::span<const ModelInstance> models, const Bounds& area, double rise,
                                       std::vector<aether::ObstacleShape>& out) {
    if (!impl->modelPass) {
        return;
    }
    const auto project = [rise](const std::array<double, 3>& p) {
        return WorldPoint{p[0], p[1] - rise * p[2]};
    };
    for (const auto& model : models) {
        const auto bounds = impl->modelPass->reach(model, rise);
        if (!bounds || bounds->left > area.right || bounds->right < area.left || bounds->top > area.bottom ||
            bounds->bottom < area.top) {
            continue;
        }
        impl->optical.clear();
        impl->modelPass->capsules(model, impl->optical);
        for (const auto& c : impl->optical) {
            out.push_back({.kind = aether::ObstacleKind::Segment,
                           .centre = project(c.a),
                           .to = project(c.b),
                           .radius = c.radius,
                           .collides = false});
        }
    }
}

void PainterlyRenderer::compositeCached() {
    requireGpu(SDL_RenderTexture(impl->renderer, impl->canvas.get(), nullptr, nullptr),
               "Composite painterly canvas");
}
ModelHandle PainterlyRenderer::uploadModel(const model::Model& model, std::span<const int> shadowJoints) {
    if (!impl->modelPass) {
        impl->modelPass =
            std::make_unique<ModelPass>(impl->device, impl->assets / "shaders", impl->depthFormat);
    }
    return impl->modelPass->upload(model, shadowJoints);
}
ModelHandle PainterlyRenderer::uploadMaps(const model::Model& material) {
    if (!impl->modelPass) {
        impl->modelPass =
            std::make_unique<ModelPass>(impl->device, impl->assets / "shaders", impl->depthFormat);
    }
    return impl->modelPass->uploadMaps(material);
}
void PainterlyRenderer::releaseModel(ModelHandle model) {
    if (impl->modelPass) {
        impl->modelPass->release(model);
    }
}
const char* viewName(View view) {
    constexpr std::array names{"Lit", "Silhouette", "Albedo", "Metric UV", "World normals", "Grayscale"};
    static_assert(names.size() == size_t(View::Count));
    return names.at(static_cast<size_t>(view));
}
const char* causeName(ShadowWork::Cause cause) {
    constexpr std::array names{"nothing", "casters", "moved", "light", "scale", "first"};
    return names.at(static_cast<size_t>(cause));
}
terrain::paint::ShadowRay shadowRay(const SkyLight& sky, const Perspective& view) {
    const auto sun = unit(sky.towards).value_or(sunlight(view));
    // as the terrain painter casts them in the level's view (its rock is seen with this rise)
    return terrain::paint::shadowRay({sun[0], sun[1], sun[2]}, {0, view.rise});
}
std::array<float, 3> sunlight(const Perspective& view) {
    const auto light = terrain::scene::lightFromAngle(view.sunDeg);
    return {float(light[0]), float(light[1]), float(light[2])};
}
namespace {
Bounds viewOf(const Camera& camera, const Viewport& viewport) {
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight =
        camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    return {topLeft.x, bottomRight.x, topLeft.y, bottomRight.y};
}
} // namespace
RenderStats PainterlyRenderer::draw(const Camera& camera, const Viewport& viewport, const Appearance& look,
                                    bool synchronize, const Backdrop& level,
                                    std::span<const ModelInstance> models) {
    RenderStats stats;
    const Bounds view = viewOf(camera, viewport);
    impl->chooseLamps(look.lamps, look.perspective, view);
    impl->chooseSky(look.perspective, look.sky);
    impl->rearWallM = look.rearWallM;
    const auto reach = impl->planShadows(level, camera, viewport, look, view);
    impl->placeModels(models, view, reach
#ifdef PRKOS_INSPECT_VIEW
                      ,
                      look.inspect
#endif
    );
    if (impl->modelPass) {
        stats.textureBytes += impl->modelPass->textureBytes();
        stats.meshBytes += impl->modelPass->meshBytes();
    }
    const auto any = [](const auto& triangles) { return triangles && !triangles->empty(); };
    const bool buildings = any(level.buildings) || any(level.buildingsBehind);
    if (level.rock.empty() && !buildings && !level.behindModels && !level.beforeFrontGrass &&
        !level.atmosphere && !level.grass && impl->modelsShown.empty()) {
        stats.targetBytes = impl->targetBytes();
        return stats;
    }
    auto* underlay = canvasTexture(level.behindModels, viewport);
    auto* frontFlowers = canvasTexture(level.beforeFrontGrass, viewport);
    const auto start = SDL_GetTicksNS();
    impl->resize(viewport.pixelWidth, viewport.pixelHeight);
    stats.targetBytes = impl->targetBytes();
    auto* cmd = SDL_AcquireGPUCommandBuffer(impl->device);
    requireGpu(cmd != nullptr, "Acquire material command");
    impl->uploadLampTiles(cmd, camera, viewport);
    stats.targetBytes += impl->lampCapacity;
    impl->nearBuildings = look.nearBuildings;
    impl->showBuildings(level, stats);
    for (auto* set : {&impl->buildingsSet, &impl->buildingsBehind}) {
        if (look.occlusion == Occlusion::Off || !look.nearBuildings || !set->count) {
            set->filter.reset();
        } else {
            if (!set->filter || set->segmentMetres != look.segmentMetres) {
                const auto started = SDL_GetTicksNS();
                if (!set->filter) {
                    set->filter.reset(new (std::nothrow) BuildingFilter);
                    ++stats.occlusion.allocations;
                }
                if (set->filter) {
                    set->segmentMetres = look.segmentMetres;
                    set->filter->prepare(*set->shown, look.segmentMetres);
                } else {
                    ++stats.occlusion.overflow;
                }
                stats.occlusion.cpuMs += double(SDL_GetTicksNS() - started) * 1e-6;
            }
            if (set->filter) {
                stats.occlusion.peakBytes += sizeof(BuildingFilter);
            }
        }
    }
    impl->keepSkin(cmd, level, camera, viewport, look, view, stats);
    const auto beforeShadows = stats.draws;
    impl->castShadows(cmd, level, camera, viewport, stats);
    stats.shadowDraws = stats.draws - beforeShadows;
    impl->showDaylight(level.daylight, stats);
    bool first = true;
    const auto light = Impl::levelLight(level);
    const double pixel = 1 / camera.pixelsPerMeter(viewport);
    const Bounds seen{view.left - pixel, view.right + pixel, view.top - pixel, view.bottom + pixel};
    const auto drawBuildings = [&](const Impl::BuildingSet& set, const Impl::BuildingSet& glass) {
        if (impl->findTriangles(set, seen)) {
            auto* pass = impl->beginPass(cmd, first, true);
            impl->drawBuildings(cmd, pass, set, level, camera, viewport, look, light,
                                sunlight(look.perspective), stats);
            if (look.view == View::Lit) {
                impl->drawGlass(cmd, pass, glass, seen, camera, viewport, stats);
            }
            SDL_EndGPURenderPass(pass);
            first = false;
        }
    };
    drawBuildings(impl->buildingsBehind, impl->glassBehind);
    if (!level.rock.empty()) {
        auto* pass = impl->beginPass(cmd, first);
        impl->drawRock(cmd, pass, level.rock, camera, viewport, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    drawBuildings(impl->buildingsSet, impl->glassSet);
    auto overlay = [&](SDL_GPUTexture* image, float brightness, const AtmosphereLayer& air = {}) {
        if (!image) {
            return;
        }
        auto* pass = impl->beginPass(cmd, first);
        SDL_BindGPUGraphicsPipeline(pass, impl->underlay.get());
        const auto bind = [&](SDL_GPUTexture* imageOrNull, bool linear) {
            return SDL_GPUTextureSamplerBinding{imageOrNull ? imageOrNull : image,
                                                linear ? impl->rockSampler.get()
                                                       : impl->nearestSampler.get()};
        };
        const std::array sources{bind(image, bool(air)), bind(air.cover, true), bind(air.pages, false),
                                 bind(air.foreground, true)};
        SDL_BindGPUFragmentSamplers(pass, 0, sources.data(), Uint32(sources.size()));
        const float mode = !air.cover ? 0.f : air.pages ? 3.f : air.sdf ? 2.f : 1.f;
        const std::array<std::array<float, 4>, 4> params{{{brightness, air ? 1.f / viewport.pixelWidth : 0.f,
                                                           air ? 1.f / viewport.pixelHeight : 0.f, mode},
                                                          air.mapping,
                                                          air.wall,
                                                          {air.opacity, air.foreground ? 1.f : 0.f, 0, 0}}};
        SDL_PushGPUFragmentUniformData(cmd, 0, params.data(), sizeof(params));
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        first = false;
    };
    overlay(underlay, level.layerLight);
    auto grass = [&](bool front) {
        if (!level.grass) {
            return;
        }
        const auto t = SDL_GetTicksNS();
        auto& g = *level.grass;
        if (impl->grassMarker)
            *impl->grassMarker = front ? 2 : 1;
        auto* pass = g.view->enabled ? impl->beginPass(cmd, first, true) : nullptr;
        GrassLight sun;
        auto& lattice = impl->lattice;
        if (lattice.cast) {
            auto strengths = Impl::levelLight(level);
            float a = strengths[0] * impl->skyTints[3], d = strengths[1] * impl->skyTints[7];
            sun = {impl->sunShadows().get(),   lattice.sets[lattice.current].depth.get(),
                   impl->nearestSampler.get(), impl->latticeBlock({}),
                   float(lattice.frontZ),      float(2 * impl->gameplayDepthM * lattice.unitsPerMetre),
                   d / std::max(.0001f, a + d)};
        }
        g.renderer->record(cmd, pass, g.objects, *g.view, front, level.layerLight, sun);
        if (pass) {
            SDL_EndGPURenderPass(pass);
            first = false;
        }
        if (impl->grassMarker)
            *impl->grassMarker = 0;
        stats.grassMs += (SDL_GetTicksNS() - t) * 1e-6;
    };
    grass(false);
    if (first && impl->modelsShown.empty()) { // nothing is in the view: the picture is an empty one
        SDL_EndGPURenderPass(impl->beginPass(cmd, first));
    }
    // The models stand in the gameplay plane: in front of the rock and the buildings behind it, and of the
    // buildings' fronts, which never cover a character in the level's plane: the plane's own ground and walls
    // are solid. Among themselves they are depth tested.
    if (!impl->modelsShown.empty()) {
        auto* pass = impl->beginPass(cmd, first, true);
        impl->paintModels(cmd, pass, camera, viewport, impl->towardsSky, look.view, light, true, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    // Keep optical effects above plants too. With no intervening artwork both
    // layers can still share one HDR composite and one display pass.
    auto air = level.atmosphere;
    auto* optics = (frontFlowers || level.grass) ? std::exchange(air.foreground, nullptr) : nullptr;
    overlay(air.image, 1, air);
    overlay(frontFlowers, level.layerLight);
    grass(true);
    overlay(optics, 1, {.image = optics});
    impl->submit(cmd, synchronize, start, stats);
    return stats;
}
RenderStats PainterlyRenderer::drawModels(std::span<const ModelInstance> models, const Camera& camera,
                                          const Viewport& viewport, const PlainLight& plain, bool synchronize,
                                          SDL_Texture* destination) {
    RenderStats stats;
    const Bounds view = viewOf(camera, viewport);
    // No level: the gameplay plane at the depths of a level without rock, and no shadow lattice.
    auto& l = impl->lattice;
    l.planned = l.cast = l.lampsCast = false;
    l.unitsPerMetre = TerrainQuad{}.unitsPerMetre;
    l.frontZ = 0;
    impl->chooseLamps(plain.lamps, Perspective{.rise = plain.rise}, view);
    impl->chooseSky({}, std::nullopt);
    impl->placeModels(models, view, view);
    const auto start = SDL_GetTicksNS();
    impl->resize(viewport.pixelWidth, viewport.pixelHeight);
    stats.targetBytes = impl->targetBytes();
    if (impl->modelPass) {
        stats.textureBytes = impl->modelPass->textureBytes();
        stats.meshBytes = impl->modelPass->meshBytes();
    }
    auto* image = canvasTexture(destination, viewport);
    auto* cmd = SDL_AcquireGPUCommandBuffer(impl->device);
    requireGpu(cmd != nullptr, "Acquire model command");
    impl->uploadLampTiles(cmd, camera, viewport);
    stats.targetBytes += impl->lampCapacity;
    auto* pass = impl->beginPass(cmd, !image, true, image);
    if (!impl->modelsShown.empty()) {
        impl->paintModels(cmd, pass, camera, viewport, plain.towardsSun, View::Lit,
                          {plain.ambient, plain.sun, 0, 0}, false, stats);
    }
    SDL_EndGPURenderPass(pass);
    impl->submit(cmd, synchronize, start, stats, !image);
    return stats;
}
} // namespace prkos::paint
