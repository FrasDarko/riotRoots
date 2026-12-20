#include "ceramicTile.hpp"
#include "gpuResources.hpp"
#include "modelPass.hpp"
#include "paintLayout.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include <algorithm>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <iterator>
#include <numbers>
#include <optional>
#include <ranges>
#include <set>
namespace prkos::paint {
namespace {
using Canvas = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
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
/// One thing that casts into the shadows the lattice keeps: a rock tile, a room, the buildings or what they
/// take of the rock as drawn (what, its data, how it is drawn), and where it lies in texels of the level.
struct Caster {
    std::uintptr_t what{}, data{};
    std::uint32_t count{};
    int kind{};
    Area area;
    auto operator<=>(const Caster&) const = default;
};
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
    {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(BuildingVertex, normal)},
    {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(BuildingVertex, settled)},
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
// its depth clipped to it, or that mask cleared of all depth (a room dug into the rock: Cut). Or the
// buildings one over the other in their own order, without depths (Overlaid).
enum class LatticeUse { Texels, Rock, Building, Mask, Clip, Cut, Overlaid };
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
    } else if (use == LatticeUse::Building || use == LatticeUse::Overlaid) {
        info.vertex_input_state = {&buildingBuffer, 1, buildingAttributes.data(),
                                   Uint32(buildingAttributes.size())};
    }
    const bool depths = use != LatticeUse::Texels && use != LatticeUse::Overlaid;
    if (depths) {
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = depthStencil;
    }
    auto& ds = info.depth_stencil_state;
    if (depths && use != LatticeUse::Mask) {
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
                               SDL_GPUTexture* depthStencil = nullptr, bool keep = false, bool load = false) {
    SDL_GPUColorTargetInfo target{};
    target.texture = texture;
    target.clear_color = {clear, 0, 0, 0};
    target.load_op = load ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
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
        lampMarch, lampSoften, modelShadow, lampModelShadow, modelSamples;
    /// The buildings set into the rock (Backdrop::cut, Backdrop::buildings): the rock's depth they are drawn
    /// against, their triangles, and the depth of these in the shadow lattice; the field of what they take
    /// (four floats a texel: the distance to the cut, the depth, the distance to the envelope) and the
    /// object it was uploaded from.
    Pipeline rockCut, buildingPaint, buildingDepth, buildingSkin, buildingSkinNone;
    Texture cut;
    std::shared_ptr<const buildings::CutField> cutShown;
    /// Triangles of buildings on the GPU, and the object they were uploaded from: those set into the rock,
    /// and those it covers (Backdrop::buildingsBehind).
    struct BuildingSet {
        Buffer vertices;
        Uint32 count{};
        std::shared_ptr<const std::vector<BuildingVertex>> shown;
    };
    BuildingSet buildingsSet, buildingsBehind;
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
    /// For the shadows the lattice keeps (castersOf): how many times each was uploaded, the box round the
    /// buildings as drawn, and how far back the deepest of what they take reaches, metres.
    std::uint32_t cutUploads{}, buildingUploads{};
    organic::Bounds buildingBounds{};
    double cutDepthM{};
    /// The shadow lattice (castShadows): the depth of the rock, the rooms and castings and the buildings, the
    /// nearest depth of its 4 x 4 and 16 x 16 blocks, the texels in the sun's shadow (`hits`) and softened,
    /// and those in each lamp's (a channel each), with the depth and stencil its depth pass tests. Its texels
    /// are a grid fixed in the level (`ox`, `oy` its corner in that grid) at the screen's resolution. It
    /// keeps the shadows the rock, the rooms and the buildings cast from frame to frame (`kept` says what
    /// they were cast from) and casts them again only where those change, where the lattice comes to lie anew
    /// as the view moves (in steps of `step` texels), or all over when the light, the resolution or the
    /// depths change. The lamps' shadows are cast every frame over the view. The models are not in it: each
    /// stands for a few capsules (ModelPass::capsules), whose shadows are found every frame where the view
    /// shows them and laid over those of the rest, into `shaded` and `lampShaded`; what that casts on the
    /// models is found at both ends of each capsule (`ends`) and spread over them. The kept textures come in
    /// two sets, so that moving the lattice copies from one to the other; they have room to spare, so that
    /// panning and zooming seldom replace them; w x h texels are in use.
    struct Lattice {
        struct Kept {
            Texture depth, min4, min16, soft;
        };
        std::array<Kept, 2> sets;
        int current{}; ///< The set in use.
        Texture hits, rows, lampHits, lampSoft, shaded, lampShaded, ends, depthStencil;
        int capacityW{}, capacityH{}, w{}, h{};
        int ox{}, oy{};                ///< Its corner in texels of the level, a multiple of 16.
        Area core;                     ///< Where the sun's shadow is cast, in texels of the level.
        Area seen;                     ///< The view, in texels of the level.
        Area lampView;                 ///< Where the lamps' shadows are cast, in texels of the lattice.
        double x0{}, y0{}, perMetre{}; ///< Its corner in level metres; texels per metre.
        /// How the sun casts the shadows (TerrainShading::shadowRay): the ray, its bias; the nearest depth
        /// there is and the longest shadow, in the terrain's units.
        std::array<float, 4> ray{};
        double nearest{}, reach{};
        double unitsPerMetre{24}, frontZ{}; ///< The terrain's units, and the depth of the rooms' fronts.
        bool planned{};                     ///< planShadows() chose to cast them in this frame.
        bool cast{};                        ///< Cast in this frame.
        bool lampsCast{};                   ///< The lamps' shadows too.
        bool modelsCast{};                  ///< And the models' laid over them (`shaded`, `lampShaded`).
        /// What the kept shadows were cast from: valid, the resolution, depths and light, where the lattice
        /// and its core lay (texels of the level), and the rock tiles and rooms that cast them, in order.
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
        static constexpr int soften = 3;
        /// The lattice moves in steps of so many texels and keeps at least as many cast around the view.
        static constexpr int step = 128;
        /// So many models at most cast shadows, from so many capsules in all (capsules.glsl).
        static constexpr size_t casters = 16, capsules = 96;
        /// A model's shadow is soft over the width of the lattice's softening where it leaves a capsule,
        /// and so much wider per metre on.
        static constexpr double widening = .03;
        double zLo() const {
            return nearest - 64;
        }
        size_t bytes(size_t depthStencilTexel) const {
            const auto area = [](int a, int b) { return size_t(a) * size_t(b); };
            // two sets of depth and soft, hits, rows, the lamps' two, shaded and lampShaded, and the ends
            return area(capacityW, capacityH) * (2 * 5 + 2 + 8 + 5 + depthStencilTexel) +
                   2 * capsules * 2 * 4 + 2 * area(capacityW / 4 + 1, capacityH / 4 + 1) * 4 +
                   2 * area(capacityW / 16 + 1, capacityH / 16 + 1) * 4;
        }
    } lattice;
    std::vector<Lamp> lamps;         ///< Those lighting this frame (chooseLamps).
    double rise{}, gameplayDepthM{}; ///< The frame's perspective.
    /// This frame's light of the sky (chooseSky): towards it (unit), whether it is the level's own, and
    /// for the ambient light and the direct light (surfaceLight.glsl's skyLight and sunLight) each one's
    /// colour at a luma of one and its strength.
    std::array<float, 3> towardsSky{};
    bool ownSky = true;
    std::array<float, 8> skyTints{1, 1, 1, 1, 1, 1, 1, 1};
    /// The uploaded models and their pipelines, made with the first model (uploadModel).
    std::unique_ptr<ModelPass> modelPass;
    /// This frame's model instances (placeModels): those in the view, and those that cast shadows into it.
    /// Borrowed from draw()'s argument for the call.
    std::vector<const ModelInstance*> modelsShown, modelsCasting;
    /// The capsules of modelsCasting (as many as Lattice::casters and Lattice::capsules let in), for each
    /// of them the sphere round its capsules, where they lie in `capsules` and the box around it as drawn,
    /// and for each of modelsShown its index among them or -1.
    std::vector<Capsule> capsules;
    struct Shadower {
        std::array<double, 3> centre{};
        double radius{};
        size_t first{}, count{};
        organic::Bounds drawn{};
    };
    std::vector<Shadower> shadowers;
    std::vector<int> shownShadowers;
    std::vector<int> shadowerOf; ///< For each of draw()'s models, its index among `shadowers` or -1.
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
            loadShader(dev, shaders / "building.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 6, 2).get(),
            stencilFormat);
        buildingDepth = latticePipeline(
            dev, buildingVertex.get(),
            loadShader(dev, shaders / "buildingDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0).get(),
            SDL_GPU_TEXTUREFORMAT_R32_FLOAT, LatticeUse::Building, stencilFormat);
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
        shadowMarch = latticePipeline(dev, texelVertex.get(), fragment("shadowMarch.frag.spv", 3).get(),
                                      SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        const auto soften = fragment("shadowSoften.frag.spv", 1);
        shadowSoften = latticePipeline(dev, texelVertex.get(), soften.get(), SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        lampMarch = latticePipeline(dev, texelVertex.get(), fragment("lampMarch.frag.spv", 3).get(),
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
    /// Take this frame's light of the sky (Appearance::sky): the level's sun and light (`seen`), or `given`.
    void chooseSky(const Perspective& seen, const std::optional<SkyLight>& given) {
        towardsSky = sunlight(seen);
        skyTints = {1, 1, 1, 1, 1, 1, 1, 1};
        ownSky = !given;
        if (ownSky) {
            return;
        }
        const SkyLight& sky = *given;
        const auto& t = sky.towards;
        const float length = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        if (length > 0 && std::isfinite(length)) {
            towardsSky = {t[0] / length, t[1] / length, t[2] / length};
        }
        const auto tint = [](const std::array<float, 3>& colour, float strength, float* out) {
            const float luma = .2126f * colour[0] + .7152f * colour[1] + .0722f * colour[2];
            for (size_t c = 0; c < 3; ++c) {
                out[c] = luma > 0 ? std::max(colour[c], 0.f) / luma : 1;
            }
            out[3] = std::max(strength, 0.f);
        };
        tint(sky.ambientColour, sky.ambient, &skyTints[0]);
        tint(sky.directColour, sky.direct, &skyTints[4]);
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
    /// drawn, its depth, its reach, its colour times its strength and the model that carries it (carrier()).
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
            at[7] = float(carrier(lamp));
        }
        return block;
    }
    /// @return The index among `shadowers` of the model that carries `lamp` (Lamp::carrier), or -1.
    int carrier(const Lamp& lamp) const {
        return lamp.carrier >= 0 && size_t(lamp.carrier) < shadowerOf.size()
                   ? shadowerOf[size_t(lamp.carrier)]
                   : -1;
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
            }
            return true;
        };
        if (show(buildingsSet, backdrop.buildings)) {
            buildingBounds = {};
            ++buildingUploads;
            if (buildingsSet.count) {
                const auto& shown = *buildingsSet.shown;
                const auto [left, right] =
                    std::ranges::minmax(shown | std::views::transform(&BuildingVertex::x));
                const auto [top, bottom] =
                    std::ranges::minmax(shown | std::views::transform(&BuildingVertex::y));
                buildingBounds = {left, right, top, bottom};
            }
        }
        show(buildingsBehind, backdrop.buildingsBehind);
        stats.meshBytes += size_t(buildingsSet.count + buildingsBehind.count) * sizeof(BuildingVertex);
        if (!ceramic && (buildingsSet.count || buildingsBehind.count)) {
            loadCeramic();
        }
        stats.textureBytes += ceramic ? ceramic->bytes : 0;
    }
    /// Load the material's tile; a plain one, with a note in SkinLibrary::diagnostics, when it is faulty.
    void loadCeramic() {
        CeramicTile tile;
        try {
            tile = loadCeramicTile(materialFolder);
        } catch (const std::exception& error) {
            skins.diagnostics.push_back(std::string("Ceramic: ") + error.what());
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
    CeramicBlock ceramicBlock(const Backdrop& backdrop, const Appearance& look) const {
        constexpr auto& field = buildings::pigmentField;
        const auto& m = backdrop.buildingMaterial;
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
        block.minerals = settles(backdrop.settling.minerals, backdrop.settling.mineralShare);
        block.sediment = settles(backdrop.settling.sediment, backdrop.settling.sedimentShare);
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
    /// Draw the triangles of a set of buildings with the bound pipeline (building.vert), in a target whose
    /// centre and scale `frame` holds, its depths from `zLo` on.
    void drawBuildingTriangles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const BuildingSet& set,
                               const std::array<float, 4>& frame, double zLo, RenderStats& stats) {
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
        SDL_DrawGPUPrimitives(pass, set.count, 1, 0, 0);
        ++stats.draws;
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
    void keepSkin(SDL_GPUCommandBuffer* cmd, const Backdrop& backdrop, const Camera& camera,
                  const Viewport& viewport, const Appearance& look, const organic::Bounds& view,
                  RenderStats& stats) {
        const auto& m = backdrop.buildingMaterial;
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
        auto* pass = latticePass(cmd, skin.slopes.get(), skin.w, skin.h, 0, nullptr, false, true);
        SDL_PushGPUFragmentUniformData(cmd, 0, &block, sizeof(block));
        for (const Area& fresh : without(needed, skin.held)) {
            // the parts of it in each repeat of the texture
            const Area repeats{floorDiv(fresh.x0, skin.w), floorDiv(fresh.y0, skin.h),
                               ceilDiv(fresh.x1, skin.w), ceilDiv(fresh.y1, skin.h)};
            for (int j = repeats.y0; j < repeats.y1; j++) {
                for (int i = repeats.x0; i < repeats.x1; i++) {
                    const Area repeat{i * skin.w, j * skin.h, (i + 1) * skin.w, (j + 1) * skin.h};
                    const SDL_Rect scissor = fresh.meet(repeat).shifted(-repeat.x0, -repeat.y0).rect();
                    SDL_SetGPUScissor(pass, &scissor);
                    SDL_BindGPUGraphicsPipeline(pass, buildingSkinNone.get());
                    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                    ++stats.draws;
                    SDL_BindGPUGraphicsPipeline(pass, buildingSkin.get());
                    const std::array<float, 4> frame{
                        float((i + .5) * skin.w / perMetre), float((j + .5) * skin.h / perMetre),
                        float(2 * perMetre / skin.w), float(-2 * perMetre / skin.h)};
                    for (const auto* set : {&buildingsBehind, &buildingsSet}) { // as they are drawn
                        if (set->count) {
                            drawBuildingTriangles(cmd, pass, *set, frame, 0, stats);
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
    /// @param light The level's light (levelLight()).
    /// @param sun Towards the level's sun (sunlight()).
    void drawBuildings(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const BuildingSet& set,
                       const Backdrop& backdrop, const Camera& camera, const Viewport& viewport,
                       const Appearance& look, const std::array<float, 4>& light,
                       const std::array<float, 3>& sun, RenderStats& stats) {
        const bool setIn = &set == &buildingsSet;
        const auto tiles = setIn ? backdrop.behind : std::span<const TerrainQuad>{};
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
        // the lattice, the level's light on a building, the lamps and the sky's light
        std::array<float, 60> lit{};
        std::ranges::copy(latticeBlock({}, 1), lit.begin());
        if (!setIn) {
            lit[3] = lit[6] = 0; // the lattice knows nothing of what the rock covers
        }
        lit[8] = buildings::ambientLight;
        // What a lamp as strong as the sun adds to a surface facing it: against a face turned to the viewer
        // in full sun as much as on the rock and the rooms (levelLight in surfaceLight.glsl).
        const buildings::MeshVertex front{.normal = {0, 0, 1}, .face = buildings::Face::Front};
        lit[9] = light[1] / std::max(light[0] + light[1] * std::max(sun[2], 0.f), 1e-4f) *
                 buildings::lightness(front, sun);
        lit[10] = light[2];
        lit[11] = buildings::directLight;
        std::ranges::copy(lampBlock({}, 1), lit.begin() + 12);
        std::ranges::copy(skyTints, lit.begin() + 48);
        std::ranges::copy(towardsSky, lit.begin() + 56);
        SDL_PushGPUFragmentUniformData(cmd, 0, lit.data(), sizeof(lit));
        const auto material = ceramicBlock(backdrop, look);
        SDL_PushGPUFragmentUniformData(cmd, 1, &material, sizeof(material));
        const auto& kept = lattice.sets[lattice.current];
        const SDL_GPUTextureSamplerBinding maps[] = {
            {lattice.cast ? sunShadows().get() : noTexture.get(), nearestSampler.get()},
            {lattice.cast ? kept.depth.get() : noTexture.get(), nearestSampler.get()},
            {lampShadows(), nearestSampler.get()},
            {ceramic->surface.get(), ceramic->sampler.get()},
            {ceramic->wear.get(), ceramic->sampler.get()},
            {skin.used ? skin.slopes.get() : noTexture.get(),
             skin.used ? skin.sampler.get() : nearestSampler.get()}};
        SDL_BindGPUFragmentSamplers(pass, 0, maps, 6);
        drawBuildingTriangles(cmd, pass, set, frame, zLo, stats);
        stats.vertices += set.count;
    }
    /// Make room for a lattice of w x h texels.
    /// @return True when its textures were made anew: what they kept is gone.
    bool reserveLattice(int w, int h) {
        auto& l = lattice;
        if (w <= l.capacityW && h <= l.capacityH && size_t(w) * h * 4 >= size_t(l.capacityW) * l.capacityH) {
            return false;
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
        l.depthStencil = make(l.capacityW, l.capacityH, stencilFormat);
        return true;
    }
    size_t stencilBytes() const {
        return stencilFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT ? 4 : 8;
    }
    /// Plan this frame's sun shadows (Appearance::shadows): how the sun casts them, as the terrain painter
    /// does (its step 4: TerrainShading, or under the sky's light or without rock
    /// prkos::terrain::paint::shadowRay in the level's view), and where their lattice lies: at the screen's
    /// resolution (at most Lattice::finest texels per unit) times Appearance::shadowDetail, fixed in the
    /// level, around the view with Lattice::step texels or more to spare (where the last frame's lay, while
    /// the view stays well within it), and as far beyond that towards the light as their rays go
    /// (TerrainLayer::prepare paints the rock there).
    /// @return The part of the level whose rock, rooms and castings cast shadows into the lattice.
    organic::Bounds planShadows(const Backdrop& backdrop, const Camera& camera, const Viewport& viewport,
                                const Appearance& look, const organic::Bounds& view) {
        auto& l = lattice;
        l.planned = l.cast = l.lampsCast = l.modelsCast = false;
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
        if (lead && ownSky) {
            l.ray = lead->shading->shadowRay();
            l.reach = lead->shading->shadowLimits()[2];
        } else {
            // as the terrain painter casts them in the level's view (its rock is seen with this rise)
            const auto& sun = towardsSky;
            const auto rays = terrain::paint::shadowRay({sun[0], sun[1], sun[2]}, {0, look.perspective.rise});
            l.ray = {float(rays.step[0]), float(rays.step[1]), float(rays.step[2]), float(rays.bias)};
            l.reach = rays.reach;
        }
        // Nothing in the rooms and the buildings lies in front of their fronts.
        l.nearest = std::min(nearest, l.frontZ);
        const double ppm = camera.pixelsPerMeter(viewport);
        l.perMetre = std::min(ppm, Lattice::finest * l.unitsPerMetre) * detailScale(look.shadowDetail);
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        const Area seen{int(std::floor(a.x * l.perMetre)), int(std::floor(a.y * l.perMetre)),
                        int(std::ceil(b.x * l.perMetre)), int(std::ceil(b.y * l.perMetre))};
        l.seen = seen;
        const auto& k = l.kept;
        if (!k.valid || k.perMetre != l.perMetre || k.ray != l.ray ||
            !l.core.contains(seen.grown(Lattice::soften + 2, Lattice::soften + 2))) {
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
    void placeModels(std::span<const ModelInstance> instances, const organic::Bounds& view,
                     const organic::Bounds& reach) {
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
            const auto meets = [&b](const organic::Bounds& area) {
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
    /// The vertex constants that place a mesh drawn at `offset` and `scale` in a view of `w` x `h`
    /// pixels around `centre` (level metres) at `ppm` pixels per metre (casting.vert): the view in the
    /// mesh's own frame, then the depths of its front and of the lattice.
    std::array<float, 8> placement(const Geometry& g, WorldPoint offset, double scale, WorldPoint centre,
                                   double ppm, double w, double h, double zLo) const {
        const auto& l = lattice;
        return {float((centre.x - offset.x) / scale - g.mesh.origin.x),
                float((centre.y - offset.y) / scale - g.mesh.origin.y),
                float(2 * ppm * scale / w),
                float(-2 * ppm * scale / h),
                float(l.frontZ),
                float(l.unitsPerMetre),
                float(zLo),
                float(1 / Lattice::span)};
    }
    /// The texels of the level a rock tile covers in the lattice, a room or casting and a box of level metres
    /// (with one to spare).
    Area texelsOf(const TerrainQuad& tile) const {
        return texelsOf(tile.topLeft.x, tile.topLeft.y, tile.bottomRight.x, tile.bottomRight.y);
    }
    Area texelsOf(const Placement& p) const {
        const auto& b = p.geometry->bounds;
        return texelsOf(b.left * p.scale + p.offset.x, b.top * p.scale + p.offset.y,
                        b.right * p.scale + p.offset.x, b.bottom * p.scale + p.offset.y);
    }
    Area texelsOf(const organic::Bounds& b) const {
        return texelsOf(b.left, b.top, b.right, b.bottom);
    }
    Area texelsOf(double left, double top, double right, double bottom) const {
        const double k = lattice.perMetre;
        return {int(std::floor(left * k)) - 1, int(std::floor(top * k)) - 1, int(std::ceil(right * k)) + 1,
                int(std::ceil(bottom * k)) + 1};
    }
    /// What casts into the lattice this frame, in order (Lattice::Source): the rock tiles, the rooms, the
    /// buildings, and what those take of the rock, which changes the rock's depth where it is drawn: between
    /// where its front is drawn and as much higher as its deepest part rises (terrainCut.glsl).
    std::vector<Caster> castersOf(const Backdrop& backdrop) const {
        std::vector<Caster> casters;
        int kind = 0;
        for (const auto tiles : {backdrop.behind, backdrop.front}) {
            for (const auto& tile : tiles) {
                casters.push_back(
                    {std::uintptr_t(tile.geometry), std::uintptr_t(tile.light), 0, kind, texelsOf(tile)});
            }
            ++kind;
        }
        for (const auto& p : placements) {
            const Geometry& g = *p.geometry;
            const bool dug = p.source->facade && p.source->facade->excavation;
            casters.push_back(
                {std::uintptr_t(&g), std::uintptr_t(g.buffer.get()), g.count, 2 + dug, texelsOf(p)});
        }
        if (buildingsSet.count) {
            casters.push_back({0, buildingUploads, buildingsSet.count, 4, texelsOf(buildingBounds)});
        }
        if (cut) {
            const auto& f = *cutShown;
            const double top = f.origin.y + walkFrontM;
            casters.push_back(
                {0, cutUploads, std::bit_cast<std::uint32_t>(float(rise)), 5,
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
    /// now: what both hold is copied into the other set, which takes over.
    void moveKept(SDL_GPUCommandBuffer* cmd, const Area& before) {
        auto& l = lattice;
        const Area now{l.ox, l.oy, l.ox + l.w, l.oy + l.h};
        const auto& from = l.sets[l.current];
        l.current = 1 - l.current;
        const auto& to = l.sets[l.current];
        const Area both = before.meet(now).shifted(-before.x0, -before.y0);
        if (both.empty()) {
            return;
        }
        // Both corners are multiples of 16: the blocks of the coarser levels line up.
        const int dx = before.x0 - now.x0, dy = before.y0 - now.y0;
        auto* copy = SDL_BeginGPUCopyPass(cmd);
        copyAreas(copy, from.depth.get(), to.depth.get(), std::span(&both, 1), dx, dy);
        copyAreas(copy, from.soft.get(), to.soft.get(), std::span(&both, 1), dx, dy);
        const Area four = both.blocks(4), sixteen = both.blocks(16);
        copyAreas(copy, from.min4.get(), to.min4.get(), std::span(&four, 1), dx / 4, dy / 4);
        copyAreas(copy, from.min16.get(), to.min16.get(), std::span(&sixteen, 1), dx / 16, dy / 16);
        SDL_EndGPUCopyPass(copy);
    }
    /// A pass of `pipeline` over each of `areas` of `target` (its texels), w x h of them in use, keeping
    /// the rest of it.
    void texelPass(SDL_GPUCommandBuffer* cmd, const Pipeline& pipeline, SDL_GPUTexture* target, int w, int h,
                   std::initializer_list<SDL_GPUTexture*> sources, std::span<const float> uniform,
                   std::span<const Area> areas, RenderStats& stats) {
        if (areas.empty()) {
            return;
        }
        auto* pass = latticePass(cmd, target, w, h, 0, nullptr, false, true);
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
    /// The depth of the rock, of the rooms and castings and of the buildings, whichever lies nearest, into
    /// the kept set within `areas` (texels of the lattice, apart from each other); then the nearest depth of
    /// their blocks.
    void castDepth(SDL_GPUCommandBuffer* cmd, const Backdrop& backdrop, std::span<const Area> areas,
                   RenderStats& stats) {
        auto& l = lattice;
        auto& kept = l.sets[l.current];
        // nothing there yet: the shadow lattice's far depth (shadowMin over no texels at all)
        texelPass(cmd, shadowMin, kept.depth.get(), l.w, l.h, {kept.min4.get()}, std::array<float, 4>{},
                  areas, stats);
        const double zLo = l.zLo();
        const WorldPoint centre{l.x0 + l.w / 2. / l.perMetre, l.y0 + l.h / 2. / l.perMetre};
        // the depth of the rock, the rooms and castings and the buildings: the nearest stays. A room dug into
        // the rock leaves none of the rock where it is drawn, but the rock laid over it (Backdrop::front)
        // stays.
        auto* pass = latticePass(cmd, kept.depth.get(), l.w, l.h, 0, l.depthStencil.get(), false, true);
        const auto cuts = cutBlock(); // the rock buildings take casts none
        Area here; // the area drawn, in texels of the level: what lies elsewhere is left out
        const auto rockTiles = [&](std::span<const TerrainQuad> tiles) {
            SDL_BindGPUGraphicsPipeline(pass, rockDepth.get());
            for (const auto& tile : tiles) {
                if (texelsOf(tile).meet(here).empty()) {
                    continue;
                }
                const std::array<float, 8> place{float(centre.x),
                                                 float(centre.y),
                                                 float(2 * l.perMetre / l.w),
                                                 float(-2 * l.perMetre / l.h),
                                                 float(tile.topLeft.x),
                                                 float(tile.topLeft.y),
                                                 float(tile.bottomRight.x),
                                                 float(tile.bottomRight.y)};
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
        };
        // each within its parity mask, which the second mask pass clears again
        const auto masked = [&](const Placement& p, const Pipeline& within, bool whole) {
            const Geometry& g = *p.geometry;
            if (!g.buffer || g.count <= g.mesh.maskCount || texelsOf(p).meet(here).empty()) {
                return;
            }
            const auto place = placement(g, p.offset, p.scale, centre, l.perMetre, l.w, l.h, zLo);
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
        for (const Area& a : areas) {
            const SDL_Rect scissor = a.rect();
            SDL_SetGPUScissor(pass, &scissor);
            SDL_SetGPUStencilReference(pass, 1);
            here = a.shifted(l.ox, l.oy);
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
            if (buildingsSet.count && !texelsOf(buildingBounds).meet(here).empty()) {
                SDL_BindGPUGraphicsPipeline(pass, buildingDepth.get());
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
    /// Cast the shadows planShadows() planned, for drawRock, paintPart, drawBuildings and paintModels: step 4
    /// of the terrain painter on the lattice, from the depth of the rock painted as its surface, of the rooms
    /// and castings placed this frame and of the buildings set into the rock, whichever lies nearest. What
    /// those cast is kept and cast again only where it changed (Lattice); the models' shadows are laid over
    /// it where the view shows it.
    void castShadows(SDL_GPUCommandBuffer* cmd, const Backdrop& backdrop, const Camera& camera,
                     const Viewport& viewport, RenderStats& stats) {
        auto& l = lattice;
        if (!l.planned || (backdrop.behind.empty() && backdrop.front.empty() && placements.empty() &&
                           !buildingsSet.count && modelsCasting.empty())) {
            return;
        }
        auto& k = l.kept;
        if (reserveLattice(l.w, l.h)) {
            k.valid = false;
        }
        // what the rock, the rooms and the buildings cast anew (texels of the level): all of it, or where the
        // lattice came to lie and where they changed
        const Area whole{l.ox, l.oy, l.ox + l.w, l.oy + l.h};
        auto casters = castersOf(backdrop);
        std::vector<Area> depths, rays;
        if (!k.valid || k.perMetre != l.perMetre || k.ray != l.ray || k.nearest != l.nearest ||
            k.unitsPerMetre != l.unitsPerMetre || k.frontZ != l.frontZ) {
            depths = {whole};
            rays = {l.core};
        } else {
            if (k.whole != whole) {
                moveKept(cmd, k.whole);
                depths = without(whole, k.whole);
            }
            rays = without(l.core, k.core);
            std::vector<Caster> changed;
            std::ranges::set_symmetric_difference(casters, k.casters, std::back_inserter(changed));
            for (const Caster& c : changed) {
                depths.push_back(c.area);
            }
        }
        depths = tidy(std::move(depths), whole);
        for (const Area& a : depths) {
            std::ranges::copy(swept(a), std::back_inserter(rays));
        }
        rays = tidy(std::move(rays), l.core);
        for (auto* areas : {&depths, &rays}) {
            for (auto& a : *areas) {
                a = inLattice(a);
            }
        }
        if (!depths.empty()) {
            castDepth(cmd, backdrop, depths, stats);
        }
        castSun(cmd, rays, stats);
        k = {true,  l.perMetre, l.nearest, l.unitsPerMetre,   l.frontZ,
             l.ray, whole,      l.core,    std::move(casters)};
        l.cast = true;
        castLamps(cmd, camera, viewport, stats);
        shadeModels(cmd, stats);
        shadeCapsules(cmd, stats);
        stats.targetBytes += l.bytes(stencilBytes());
    }
    /// Lay the models' shadows over the sun's and the lamps' where the view shows them (modelShadow.frag):
    /// into `shaded` and `lampShaded`, which the rock and the rooms take instead.
    void shadeModels(SDL_GPUCommandBuffer* cmd, RenderStats& stats) {
        auto& l = lattice;
        if (shadowers.empty()) {
            return;
        }
        auto& kept = l.sets[l.current];
        const Area inUse{0, 0, l.w, l.h};
        const Area seen = inLattice(l.seen.grown(2, 2)).meet(inUse);
        // the sun's: what the rock and the rooms cast, then the models' over it where their shadows can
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
        std::array<float, 24 + capsuleFloats> block{float(1 / l.perMetre), float(lampDepth()),
                                                    float(1 / l.unitsPerMetre), float(rise)};
        const WorldPoint corner{l.x0, l.y0};
        std::ranges::copy(capsuleBlock(corner), block.begin() + 24);
        std::ranges::copy(sun, block.begin() + 4);
        texelPass(cmd, modelShadow, l.shaded.get(), l.w, l.h, {kept.depth.get(), kept.soft.get()}, block,
                  shade, stats);
        // the lamps': where they cast theirs, which hang in the gameplay plane
        if (l.lampsCast) {
            block[4] = float(lamps.size());
            for (size_t i = 0; i < lamps.size(); ++i) {
                block[8 + 4 * i] = float(lamps[i].position.x - corner.x);
                block[9 + 4 * i] = float(lamps[i].position.y - corner.y);
                block[10 + 4 * i] = 0;
                block[11 + 4 * i] = float(carrier(lamps[i]));
            }
            texelPass(cmd, lampModelShadow, l.lampShaded.get(), l.w, l.h,
                      {kept.depth.get(), l.lampSoft.get()}, block, std::span(&l.lampView, 1), stats);
        }
        l.modelsCast = true;
    }
    /// The shadows the rock and the rooms cast at both ends of each capsule of the models
    /// (modelSamples.frag): into `ends`, which model.vert spreads over each model.
    void shadeCapsules(SDL_GPUCommandBuffer* cmd, RenderStats& stats) {
        auto& l = lattice;
        if (capsules.empty()) {
            return;
        }
        auto& kept = l.sets[l.current];
        const double perUnit = l.perMetre / l.unitsPerMetre;
        const Area core = inLattice(l.core);
        std::array<float, 36 + 8 * Lattice::capsules> block{l.ray[0],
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
        // each end where it is drawn, rise x its depth higher, in the lattice's texels, and its depth
        for (size_t c = 0; c < capsules.size(); ++c) {
            for (size_t k = 0; k < 2; ++k) {
                const auto& p = k == 0 ? capsules[c].a : capsules[c].b;
                float* at = &block[36 + 8 * c + 4 * k];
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
        std::array<float, 24> towards{l.ray[3],    float(l.nearest),      float(l.w),
                                      float(l.h),  float(1 / l.perMetre), float(1 / l.unitsPerMetre),
                                      float(rise), float(lamps.size())};
        for (size_t i = 0; i < lamps.size(); ++i) {
            towards[8 + 4 * i] = float((lamps[i].position.x - l.x0) * l.perMetre);
            towards[9 + 4 * i] = float((lamps[i].position.y - l.y0) * l.perMetre);
            towards[10 + 4 * i] = float(lampDepth());
            towards[11 + 4 * i] = lamps[i].reachM;
        }
        texelPass(cmd, lampMarch, l.lampHits.get(), l.w, l.h,
                  {kept.depth.get(), kept.min4.get(), kept.min16.get()}, towards, std::span(&view, 1), stats);
        // along the rows into `lampSoft`, then along the columns back into `lampHits`, which then trade
        // places
        for (const float axis : {0.f, 1.f}) {
            texelPass(cmd, lampSoften, (axis == 0 ? l.lampSoft : l.lampHits).get(), l.w, l.h,
                      {(axis == 0 ? l.lampHits : l.lampSoft).get()},
                      std::array<float, 4>{float(l.w), float(l.h), float(Lattice::soften), axis},
                      std::span(&view, 1), stats);
        }
        std::swap(l.lampHits, l.lampSoft);
        l.lampsCast = true;
    }
    /// The shadows rock and rooms are drawn in (castShadows): the sun's and the lamps', with the models' when
    /// they cast them.
    const Texture& sunShadows() const {
        const auto& l = lattice;
        return l.modelsCast ? l.shaded : l.sets[l.current].soft;
    }
    SDL_GPUTexture* lampShadows() const {
        const auto& l = lattice;
        return !l.lampsCast ? noTexture.get() : (l.modelsCast ? l.lampShaded : l.lampSoft).get();
    }
    /// Draw rock tiles into the active pass, lit by the level's sun in the shadows castShadows cast, and by
    /// the lamps in theirs, as the rooms are.
    void drawRock(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<const TerrainQuad> tiles,
                  const Camera& camera, const Viewport& viewport, RenderStats& stats) {
        SDL_BindGPUGraphicsPipeline(pass, rock.get());
        // the lattice, the lamps and the sky's light, in level metres
        std::array<float, 52> light{};
        std::ranges::copy(latticeBlock({}, 1), light.begin());
        std::ranges::copy(lampBlock({}, 1), light.begin() + 8);
        std::ranges::copy(skyTints, light.begin() + 44);
        SDL_PushGPUFragmentUniformData(cmd, 0, light.data(), sizeof(light));
        const auto cuts = cutBlock(); // what the buildings take is not drawn
        SDL_PushGPUFragmentUniformData(cmd, 2, cuts.data(), sizeof(cuts));
        const TerrainShading* pushed = nullptr;
        TerrainShading lit; // a tile's shading towards the sky's light, when it is not the level's own
        const double ppm = camera.pixelsPerMeter(viewport);
        for (const auto& tile : tiles) {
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
        ceramic.reset(); // read again with the next building drawn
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
        std::array<float, sunFloats> sun{};
        std::ranges::copy(latticeBlock(camera.center, 1), sun.begin());
        std::ranges::copy(light, sun.begin() + 8);
        std::ranges::copy(lampBlock(camera.center, 1), sun.begin() + 12);
        if (level) {
            std::ranges::copy(daylightBlock(camera.center, 1), sun.begin() + 48);
        }
        std::ranges::copy(skyTints, sun.begin() + 56);
        const auto shadow = [this](const Texture& texture, bool cast) {
            return SDL_GPUTextureSamplerBinding{cast ? texture.get() : noTexture.get(), nearestSampler.get()};
        };
        // What the rock and the rooms cast (model.frag looks up none of it but declares it), and on the ends
        // of the models' capsules (model.vert).
        const auto& l = lattice;
        const auto& kept = l.sets[l.current];
        const ModelLightMaps maps{shadow(kept.soft, l.cast),
                                  shadow(kept.depth, l.cast),
                                  shadow(l.lampSoft, l.lampsCast),
                                  {level && daylight ? daylight.get() : noTexture.get(), rockSampler.get()},
                                  shadow(l.ends, l.cast && !capsules.empty())};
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
                   const Instance& source, std::array<float, sunFloats> sun, RenderStats& stats) {
        const double ppm = camera.pixelsPerMeter(viewport);
        const auto projection = placement(g, {}, 1, camera.center, ppm, width, height, lattice.zLo());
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
        const SDL_GPUTextureSamplerBinding cast[] = {shadow(sunShadows()),
                                                     shadow(lattice.sets[lattice.current].depth),
                                                     {lampShadows(), nearestSampler.get()}};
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
        const auto& towards = towardsSky;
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
    impl->chooseSky(look.perspective, look.sky);
    const auto reach = impl->planShadows(rock, camera, viewport, look, view);
    impl->prepare(scene, view, reach, look, stats);
    impl->placeModels(models, view, reach);
    if (impl->modelPass) {
        stats.textureBytes += impl->modelPass->textureBytes();
        stats.meshBytes += impl->modelPass->meshBytes();
    }
    const auto any = [](const auto& triangles) { return triangles && !triangles->empty(); };
    const bool buildings = any(rock.buildings) || any(rock.buildingsBehind);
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
    impl->keepSkin(cmd, rock, camera, viewport, look, view, stats);
    impl->castShadows(cmd, rock, camera, viewport, stats);
    impl->showDaylight(rock.daylight, stats);
    bool first = true;
    const auto light = Impl::levelLight(rock);
    const auto drawBuildings = [&](const Impl::BuildingSet& set) {
        if (set.count) {
            auto* pass = impl->beginPass(cmd, first, true);
            impl->drawBuildings(cmd, pass, set, rock, camera, viewport, look, light,
                                sunlight(look.perspective), stats);
            SDL_EndGPURenderPass(pass);
            first = false;
        }
    };
    drawBuildings(impl->buildingsBehind);
    if (!rock.behind.empty()) {
        auto* pass = impl->beginPass(cmd, first);
        impl->drawRock(cmd, pass, rock.behind, camera, viewport, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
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
                std::array<float, sunFloats> sun{};
                std::ranges::copy(impl->latticeBlock(placement.offset, placement.scale), sun.begin());
                std::ranges::copy(light, sun.begin() + 8);
                std::ranges::copy(impl->lampBlock(placement.offset, placement.scale), sun.begin() + 12);
                std::ranges::copy(impl->daylightBlock(placement.offset, placement.scale), sun.begin() + 48);
                std::ranges::copy(impl->skyTints, sun.begin() + 56);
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
    drawBuildings(impl->buildingsSet);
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
        impl->paintModels(cmd, pass, camera, viewport, impl->towardsSky, look.view, light, true, stats);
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
    impl->chooseSky({}, std::nullopt);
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
