#include "gpuResources.hpp"
#include "paintLayout.hpp"
#include "riot/procgen/terrain/scene.hpp"
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <cstdlib>
#include <future>
#include <optional>
#include <set>
namespace riot::paint {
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
    size_t bytes{};
    organic::Bounds bounds{};
    std::uint64_t present{}, lastVisible{};
    std::bitset<size_t(Material::Count)> needed;
};
// Surface passes alpha-composite onto what is drawn already: the canvas holds premultiplied colour.
SDL_GPUColorTargetDescription paintTarget(bool mask) {
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    auto& blend = target.blend_state;
    // The parity pass has no color writes.
    blend.enable_color_write_mask = mask;
    blend.color_write_mask = 0;
    blend.enable_blend = !mask;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return target;
}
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
// The passes of the rock's shadow lattice: one value per texel into a target of `format`, no blending.
Pipeline latticePipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                         SDL_GPUTextureFormat format) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    SDL_GPUColorTargetDescription target{};
    target.format = format;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create shadow pipeline");
    return result;
}
/// A render pass into the part of `texture` in use, cleared to `clear`.
SDL_GPURenderPass* latticePass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* texture, int w, int h,
                               float clear) {
    SDL_GPUColorTargetInfo target{};
    target.texture = texture;
    target.clear_color = {clear, 0, 0, 0};
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
    const SDL_GPUViewport viewport{0, 0, float(w), float(h), 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    return pass;
}
Pipeline pipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                  SDL_GPUTextureFormat stencil, bool mask) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    SDL_GPUVertexBufferDescription buffer{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    const SDL_GPUVertexAttribute attrs[] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, x)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, tx)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, capShift)}};
    info.vertex_input_state = {&buffer, 1, attrs, 3};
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
    Pipeline rockDepth, shadowMin, shadowMarch, shadowSoften;
    /// The rock's shadow lattice, cast every frame (castShadows): its depth, the nearest depth of its 4 x 4
    /// and 16 x 16 blocks, the texels in shadow and the softened shadow. The textures have room to spare,
    /// so that panning and zooming seldom replace them; w x h texels are in use.
    struct Lattice {
        Texture depth, min4, min16, hits, soft;
        int capacityW{}, capacityH{}, w{}, h{};
        double x0{}, y0{}, perMetre{}; ///< Its corner in level metres; texels per metre.
        bool cast{};                   ///< Cast in this frame.
        size_t bytes() const {
            const auto area = [](int a, int b) { return size_t(a) * size_t(b); };
            return area(capacityW, capacityH) * 6 + area(capacityW / 4 + 1, capacityH / 4 + 1) * 4 +
                   area(capacityW / 16 + 1, capacityH / 16 + 1) * 4;
        }
    } lattice;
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
          materialFolder(std::getenv("RIOT_MATERIALS_DIR")
                             ? std::filesystem::path(std::getenv("RIOT_MATERIALS_DIR"))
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
            loadShader(dev, folder / "shaders" / "casting.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
        mask = pipeline(dev, vert.get(), parity.get(), stencilFormat, true);
        solid = pipeline(dev, vert.get(), parity.get(), stencilFormat, false);
        paint = pipeline(dev, vert.get(), frag.get(), stencilFormat, false);
        const auto shaders = folder / "shaders";
        const auto tileVertex =
            loadShader(dev, shaders / "terrain.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        rock = rockPipeline(
            dev, tileVertex.get(),
            loadShader(dev, shaders / "terrain.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 6, 2).get(),
            stencilFormat);
        const auto texelVertex =
            loadShader(dev, shaders / "fullscreen.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
        const auto fragment = [&](const char* name, unsigned samplers) {
            return loadShader(dev, shaders / name, SDL_GPU_SHADERSTAGE_FRAGMENT, samplers, 1);
        };
        rockDepth = latticePipeline(dev, tileVertex.get(), fragment("rockDepth.frag.spv", 2).get(),
                                    SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        shadowMin = latticePipeline(dev, texelVertex.get(), fragment("shadowMin.frag.spv", 1).get(),
                                    SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        shadowMarch = latticePipeline(dev, texelVertex.get(), fragment("shadowMarch.frag.spv", 3).get(),
                                      SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        shadowSoften = latticePipeline(dev, texelVertex.get(), fragment("shadowSoften.frag.spv", 1).get(),
                                       SDL_GPU_TEXTUREFORMAT_R8_UNORM);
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
    static bool hasSurface(const TerrainQuad& tile) {
        return tile.geometry && tile.light && tile.material && tile.shading;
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
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
            requireGpu(bool(texture), "Create shadow lattice");
            return texture;
        };
        l.depth = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.min4 = make(l.capacityW / 4 + 1, l.capacityH / 4 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.min16 = make(l.capacityW / 16 + 1, l.capacityH / 16 + 1, SDL_GPU_TEXTUREFORMAT_R32_FLOAT);
        l.hits = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
        l.soft = make(l.capacityW, l.capacityH, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
    }
    /// Cast the shadows of the rock painted as its surface, for drawRock: step 4 of the terrain painter on
    /// a lattice at half the screen's resolution (at most the painter's two texels per unit) that reaches
    /// as far beyond the view as the longest shadow on the side of the light (TerrainLayer::prepare paints
    /// the rock there).
    void castShadows(SDL_GPUCommandBuffer* cmd, const Backdrop& backdrop, const Camera& camera,
                     const Viewport& viewport, const Appearance& look, RenderStats& stats) {
        auto& l = lattice;
        l.cast = false;
        const TerrainQuad* lead = nullptr;
        for (const auto tiles : {backdrop.behind, backdrop.front}) {
            for (const auto& tile : tiles) {
                lead = lead ? lead : hasSurface(tile) ? &tile : nullptr;
            }
        }
        if (!look.shadows || !lead) {
            return;
        }
        const auto ray = lead->shading->shadowRay(), limits = lead->shading->shadowLimits();
        const double upm = lead->unitsPerMetre, ppm = camera.pixelsPerMeter(viewport);
        l.perMetre = std::min(ppm / 2, 2 * upm);
        const double reach = limits[2] / upm;
        const auto a = camera.unproject({0, 0}, viewport);
        const auto b =
            camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
        // fixed in the level, so that the shadows stay where they are as the view pans
        const double ix = std::floor((a.x - (ray[0] < -.05f ? reach : 0)) * l.perMetre) - 1;
        const double iy = std::floor((a.y - (ray[1] < -.05f ? reach : 0)) * l.perMetre) - 1;
        l.w = int(std::ceil((b.x + (ray[0] > .05f ? reach : 0)) * l.perMetre) - ix) + 1;
        l.h = int(std::ceil((b.y + (ray[1] > .05f ? reach : 0)) * l.perMetre) - iy) + 1;
        l.x0 = ix / l.perMetre;
        l.y0 = iy / l.perMetre;
        reserveLattice(l.w, l.h);
        // where the view needs shadows: the rays start there (and one texel more for the softening)
        const int vx = std::max(0, int((a.x - l.x0) * l.perMetre) - 3),
                  vy = std::max(0, int((a.y - l.y0) * l.perMetre) - 3);
        const SDL_Rect view{vx, vy, std::min(l.w - vx, int((b.x - a.x) * l.perMetre) + 7),
                            std::min(l.h - vy, int((b.y - a.y) * l.perMetre) + 7)};

        // the depth of the rock
        auto* pass = latticePass(cmd, l.depth.get(), l.w, l.h, 1e30f);
        SDL_BindGPUGraphicsPipeline(pass, rockDepth.get());
        for (const auto tiles : {backdrop.behind, backdrop.front}) {
            for (const auto& tile : tiles) {
                if (!hasSurface(tile)) {
                    continue;
                }
                const std::array<float, 12> place{float(l.x0 + l.w / 2. / l.perMetre),
                                                  float(l.y0 + l.h / 2. / l.perMetre),
                                                  float(2 * l.perMetre / l.w),
                                                  float(-2 * l.perMetre / l.h),
                                                  float(tile.topLeft.x),
                                                  float(tile.topLeft.y),
                                                  float(tile.bottomRight.x),
                                                  float(tile.bottomRight.y),
                                                  1,
                                                  0,
                                                  0,
                                                  0};
                SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
                const std::array<float, 4> zero{tile.shading->shadowLimits()[1], 0, 0, 0};
                SDL_PushGPUFragmentUniformData(cmd, 0, zero.data(), sizeof(zero));
                const SDL_GPUTextureSamplerBinding maps[] = {{tile.geometry, nearestSampler.get()},
                                                             {tile.light, nearestSampler.get()}};
                SDL_BindGPUFragmentSamplers(pass, 0, maps, 2);
                SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
                ++stats.draws;
            }
        }
        SDL_EndGPURenderPass(pass);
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
        const int w4 = (l.w + 3) / 4, h4 = (l.h + 3) / 4;
        pass1(shadowMin, l.min4.get(), w4, h4, 1e30f, {l.depth.get()},
              std::array<float, 4>{float(l.w), float(l.h), 0, 0}, nullptr);
        pass1(shadowMin, l.min16.get(), (w4 + 3) / 4, (h4 + 3) / 4, 1e30f, {l.min4.get()},
              std::array<float, 4>{float(w4), float(h4), 0, 0}, nullptr);
        // the rays, one texel per step towards the light, and their softened shadow
        const double perUnit = l.perMetre / upm;
        const std::array<float, 8> march{ray[0],     ray[1],    float(ray[2] / perUnit),
                                         ray[3],     limits[0], float(std::ceil(limits[2] * perUnit)),
                                         float(l.w), float(l.h)};
        pass1(shadowMarch, l.hits.get(), l.w, l.h, 0, {l.depth.get(), l.min4.get(), l.min16.get()}, march,
              &view);
        pass1(shadowSoften, l.soft.get(), l.w, l.h, 0, {l.hits.get()},
              std::array<float, 4>{float(l.w), float(l.h), 0, 0}, &view);
        l.cast = true;
        stats.targetBytes += l.bytes();
    }
    /// Draw rock tiles into the active pass: those painted as their surface lit by the level's sun, in the
    /// shadows castShadows cast, and by the lamp (in level metres) as the rooms are.
    void drawRock(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<const TerrainQuad> tiles,
                  const Camera& camera, const Viewport& viewport, const Appearance& look,
                  RenderStats& stats) {
        SDL_BindGPUGraphicsPipeline(pass, rock.get());
        const auto& l = look.lamp;
        const bool lampOn = l.strength > 0 && l.reachM > 0;
        const std::array<float, 16> light{float(l.position.x),
                                          float(l.position.y),
                                          l.heightM,
                                          lampOn ? l.reachM : 0.f,
                                          l.colour[0] * l.strength,
                                          l.colour[1] * l.strength,
                                          l.colour[2] * l.strength,
                                          0,
                                          float(lattice.x0),
                                          float(lattice.y0),
                                          float(lattice.perMetre),
                                          lattice.cast ? 1.f : 0.f,
                                          float(lattice.w),
                                          float(lattice.h),
                                          0,
                                          0};
        SDL_PushGPUFragmentUniformData(cmd, 0, light.data(), sizeof(light));
        static const TerrainShading unlit{}; // Every draw has constants, also one of a picture.
        const TerrainShading* pushed = nullptr;
        const double ppm = camera.pixelsPerMeter(viewport);
        for (const auto& tile : tiles) {
            const bool surface = tile.geometry && tile.light && tile.material && tile.shading;
            if (const TerrainShading* shading = surface  ? tile.shading
                                                : pushed ? pushed
                                                         : &unlit;
                shading != pushed) {
                SDL_PushGPUFragmentUniformData(cmd, 1, shading->block.data(), sizeof(shading->block));
                pushed = shading;
            }
            const std::array<float, 12> place{float(camera.center.x),
                                              float(camera.center.y),
                                              float(2 * ppm / width),
                                              float(-2 * ppm / height),
                                              float(tile.topLeft.x),
                                              float(tile.topLeft.y),
                                              float(tile.bottomRight.x),
                                              float(tile.bottomRight.y),
                                              surface ? 1.f : 0.f,
                                              0,
                                              0,
                                              0};
            SDL_PushGPUVertexUniformData(cmd, 0, place.data(), sizeof(place));
            const auto bound = [this](SDL_GPUTexture* texture) {
                return SDL_GPUTextureSamplerBinding{texture ? texture : noTexture.get(), rockSampler.get()};
            };
            const auto shadow = [this](const Texture& texture) {
                return SDL_GPUTextureSamplerBinding{lattice.cast ? texture.get() : noTexture.get(),
                                                    nearestSampler.get()};
            };
            const SDL_GPUTextureSamplerBinding maps[] = {bound(surface ? nullptr : tile.picture),
                                                         bound(surface ? tile.geometry : nullptr),
                                                         bound(surface ? tile.light : nullptr),
                                                         bound(surface ? tile.material : nullptr),
                                                         shadow(lattice.soft),
                                                         shadow(lattice.depth)};
            SDL_BindGPUFragmentSamplers(pass, 0, maps, 6);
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
            loadShader(device, assets / "shaders" / "room.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 6, 1);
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
    void prepare(std::span<const Instance> scene, const organic::Bounds& view, const Appearance& look,
                 RenderStats& stats) {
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
            if (b.right * object.scale + object.offset.x < view.left ||
                b.left * object.scale + object.offset.x > view.right ||
                b.bottom * object.scale + object.offset.y < view.top ||
                b.top * object.scale + object.offset.y > view.bottom) {
                continue;
            }
            g.lastVisible = frameNumber;
            if (!object.skinNames.empty() || (object.facade && !object.facade->shell.empty())) {
                ensureRoomPipeline(stats);
            }
            placements.push_back({&g, object.offset, object.rear, object.scale, &object});
            ++stats.visible;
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
            if (look.view != View::Silhouette) {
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
    SDL_GPURenderPass* beginPass(SDL_GPUCommandBuffer* cmd, bool first) {
        SDL_GPUColorTargetInfo target{};
        target.texture = colorTarget;
        target.load_op = first ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = stencil.get();
        depth.load_op = SDL_GPU_LOADOP_DONT_CARE;
        depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
        depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        return SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
    }
    /// Record one already visible assembly into the active shared colour target.
    void paintPart(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Geometry& g, bool rear,
                   const Camera& camera, const Viewport& viewport, const Appearance& look,
                   const Instance& source, RenderStats& stats) {
        const double ppm = camera.pixelsPerMeter(viewport);
        std::array<float, 4> projection{float(camera.center.x - g.mesh.origin.x),
                                        float(camera.center.y - g.mesh.origin.y), float(2 * ppm / width),
                                        float(-2 * ppm / height)};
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
                {layerMaps->breakup.get(), layerMaps->sampler.get()}};
            SDL_BindGPUFragmentSamplers(pass, 3, layers, 3);
        }
        // The lamp in the mesh's own frame (the caller placed it in the placement's), its reach zero when
        // off.
        const auto& l = look.lamp;
        const bool lampOn = l.strength > 0 && l.reachM > 0;
        const std::array<float, 7> lamp{float(l.position.x - g.mesh.origin.x),
                                        float(l.position.y - g.mesh.origin.y),
                                        l.heightM,
                                        lampOn ? l.reachM : 0.f,
                                        l.colour[0] * l.strength,
                                        l.colour[1] * l.strength,
                                        l.colour[2] * l.strength};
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
                std::array<float, 48> params{float(d.sizeM.x),
                                             float(d.sizeM.y),
                                             float(d.reliefM),
                                             rear ? .72f : 1.f,
                                             look.light[0],
                                             look.light[1],
                                             look.light[2],
                                             float(look.view),
                                             float(i),
                                             look.relief,
                                             float(m.constantHeight),
                                             0,
                                             lamp[0],
                                             lamp[1],
                                             lamp[2],
                                             lamp[3],
                                             lamp[4],
                                             lamp[5],
                                             lamp[6]};
                if (style) {
                    params[8] = float(bound);
                    params[9] *= style->relief;
                    const auto tone = panelTone(batch.role, source.variation, batch.element);
                    for (size_t c = 0; c < 3; ++c) {
                        params[20 + c] = style->tint[c] * tone[c];
                    }
                    params[23] = style->wear;
                    params[24] = style->scaleX;
                    params[25] = style->scaleY;
                    params[26] = style->cosine;
                    params[27] = style->sine;
                    params[28] = style->opacity;
                    params[29] = style->transmission;
                    params[30] = style->returnShade;
                    params[31] = style->daylightReach;
                    params[34] = style->roughness;
                    // Repeating images start at a point of their own in each room and role. A sprite,
                    // and the fixed caps or profile of a strip, keep their registration.
                    const auto shift = patternShift(batch.role, source.variation);
                    if (d.repeat == Repeat::Both || d.repeat == Repeat::Along) {
                        params[32] = shift[0];
                    }
                    if (d.repeat == Repeat::Both) {
                        params[33] = shift[1];
                    }
                    // A layered base, weathered by the skin's amounts as the view adjusts them. Until its
                    // own image set has loaded, the built-in material shows unweathered.
                    if (style->layered && replacement) {
                        for (size_t k = 0; k < 3; ++k) {
                            params[36 + k] = weathered(style->weathering[k], look.weathering[k]);
                            params[40 + k] = style->stainColour[k];
                        }
                        params[39] = 1;
                        params[43] = .6f;
                        for (size_t k = 0; k < 4; ++k) {
                            params[44 + k] = float(style->layers[k]);
                        }
                    }
                }
                SDL_PushGPUFragmentUniformData(cmd, 0, params.data(), (styled ? 48 : 20) * sizeof(float));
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
float weathered(float skin, float setting) {
    setting = std::clamp(setting, 0.f, 1.f);
    return setting <= .5f ? skin * setting * 2 : skin + (1 - skin) * (setting - .5f) * 2;
}
std::array<float, 3> sunlight(const Perspective& view) {
    const auto light = terrain::scene::lightFromAngle(view.sunDeg);
    return {float(light[0]), float(light[1]), float(light[2])};
}
RenderStats PainterlyRenderer::draw(std::span<const Instance> scene, const Camera& camera,
                                    const Viewport& viewport, const Appearance& look, bool synchronize,
                                    const Backdrop& rock) {
    RenderStats stats;
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight =
        camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    impl->prepare(scene, {topLeft.x, bottomRight.x, topLeft.y, bottomRight.y}, look, stats);
    if (!stats.visible && rock.behind.empty() && rock.front.empty()) {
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
    impl->castShadows(cmd, rock, camera, viewport, look, stats);
    bool first = true;
    if (!rock.behind.empty()) {
        auto* pass = impl->beginPass(cmd, true);
        impl->drawRock(cmd, pass, rock.behind, camera, viewport, look, stats);
        SDL_EndGPURenderPass(pass);
        first = false;
    }
    for (bool rear : {true, false}) {
        for (const auto& placement : impl->placements) {
            if (placement.rear == rear) {
                auto localCamera = camera;
                localCamera.center.x -= placement.offset.x;
                localCamera.center.y -= placement.offset.y;
                localCamera.center.x /= placement.scale;
                localCamera.center.y /= placement.scale;
                localCamera.zoom *= placement.scale;
                auto local = look;
                local.lamp.position = {(look.lamp.position.x - placement.offset.x) / placement.scale,
                                       (look.lamp.position.y - placement.offset.y) / placement.scale};
                local.lamp.heightM /= float(placement.scale);
                local.lamp.reachM /= float(placement.scale);
                // Each casting requires an independent parity stencil clear.
                auto* pass = impl->beginPass(cmd, first);
                impl->paintPart(cmd, pass, *placement.geometry, rear, localCamera, viewport, local,
                                *placement.source, stats);
                SDL_EndGPURenderPass(pass);
                first = false;
            }
        }
    }
    if (!rock.front.empty() || first) {
        auto* pass = impl->beginPass(cmd, first);
        impl->drawRock(cmd, pass, rock.front, camera, viewport, look, stats);
        SDL_EndGPURenderPass(pass);
    }
    // Rendering and the later SDL compositor submit in order on the same device. Only the profiling
    // path waits on a fence; the interactive path neither reads pixels nor blocks for GPU completion.
    if (synchronize) {
        stats.encodeMs = since(start);
        const auto submit = SDL_GetTicksNS();
        auto* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        stats.submitMs = since(submit);
        requireGpu(fence != nullptr, "Submit profiled material pass");
        const auto wait = SDL_GetTicksNS();
        const bool ok = SDL_WaitForGPUFences(impl->device, true, &fence, 1);
        SDL_ReleaseGPUFence(impl->device, fence);
        stats.fenceMs = since(wait);
        requireGpu(ok, "Wait for material pass");
    } else {
        requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit material pass");
    }
    compositeCached();
    stats.frameMs = since(start) - stats.fenceMs;
    return stats;
}
} // namespace riot::paint
