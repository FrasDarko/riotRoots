#include "gpuResources.hpp"
#include "paintLayout.hpp"
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <future>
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
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    auto& blend = target.blend_state;
    // The parity pass has no color writes. Surface passes alpha-composite onto opaque casting steel.
    blend.enable_color_write_mask = mask;
    blend.color_write_mask = 0;
    blend.enable_blend = !mask;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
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
    Catalog catalog;
    SDL_GPUTextureFormat stencilFormat;
    Pipeline mask, paint, solid;
    bool background;
    DrawLayout layout;
    std::vector<Batch> cropped;
    std::uint64_t frameNumber{};
    using Slots = std::bitset<size_t(Material::Count)>;
    Slots available;
    std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> materials;
    std::map<const void*, Geometry> cache;
    struct Placement {
        const Geometry* geometry;
        WorldPoint offset;
        bool rear;
        double scale;
    };
    std::vector<Placement> placements;
    Canvas canvas{nullptr, SDL_DestroyTexture};
    Texture stencil;
    SDL_GPUTexture* colorTarget{}; // Borrowed from canvas, for offscreen native GPU passes only.
    int width{}, height{};
    struct Loaded {
        std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> maps;
        RenderStats timing;
    };
    // Declared last so a worker finishes before catalog data, textures or device can be released.
    std::future<Loaded> loading;
    Impl(SDL_GPUDevice* dev, SDL_Renderer* ren, const std::filesystem::path& folder, bool async,
         DrawLayout order)
        : device(dev), renderer(ren), assets(folder), catalog(loadCatalog(folder / "materials/catalog.json")),
          background(async), layout(order) {
        stencilFormat =
            SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, SDL_GPU_TEXTURETYPE_2D,
                                         SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                ? SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT
                : SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
        const auto vert = loadShader(dev, folder / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto parity = loadShader(dev, folder / "parity.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
        const auto frag = loadShader(dev, folder / "casting.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
        mask = pipeline(dev, vert.get(), parity.get(), stencilFormat, true);
        solid = pipeline(dev, vert.get(), parity.get(), stencilFormat, false);
        paint = pipeline(dev, vert.get(), frag.get(), stencilFormat, false);
    }
    void resize(int w, int h) {
        if (w == width && h == height) {
            return;
        }
        Canvas next{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h),
                    SDL_DestroyTexture};
        requireGpu(bool(next), "Create painterly canvas");
        requireGpu(SDL_SetTextureBlendMode(next.get(), SDL_BLENDMODE_BLEND), "Set canvas composition");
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
    Loaded load(Slots missing) const {
        Loaded result;
        for (size_t i = 0; i < materials.size(); ++i) {
            if (missing.test(i)) {
                result.maps[i] = loadMaps(device, assets / "materials", catalog[i], result.timing);
            }
        }
        return result;
    }
    void publish(Loaded loaded, RenderStats& stats) {
        for (size_t i = 0; i < materials.size(); ++i) {
            if (loaded.maps[i]) {
                materials[i] = std::move(loaded.maps[i]);
                available.set(i);
                stats.mapUploads += 3;
            }
        }
        stats.decodeMs += loaded.timing.decodeMs;
        stats.uploadMs += loaded.timing.uploadMs;
    }
    bool hasReadyMaps() const {
        return loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    void requestMaps(Slots needed, RenderStats& stats) {
        // The worker handles only immutable catalog entries. It cannot publish a superseded level.
        // SDL command buffers are acquired and submitted by the same worker. The compositor stays on main.
        if (hasReadyMaps()) {
            publish(loading.get(), stats);
        }
        auto missing = needed & ~available;
        if (missing.none()) {
            return;
        }
        if (!background) {
            publish(load(missing), stats);
            return;
        }
        if (!loading.valid()) {
            loading = std::async(std::launch::async, [this, missing] {
                // std::async owns this thread. SDL asks foreign threads to release their thread-local
                // state on exit, including when a decode or upload raises an exception.
                struct ThreadCleanup {
                    ~ThreadCleanup() {
                        SDL_CleanupTLS();
                    }
                } cleanup;
                return load(missing);
            });
        }
        stats.pending = true;
    }
    void prepare(std::span<const Instance> scene, const organic::Bounds& view, bool painted,
                 RenderStats& stats) {
        ++frameNumber;
        placements.clear();
        Slots needed;
        // Keep bounds for current immutable identities. Invisible islands need neither UV generation,
        // material requests nor draw calls. Frame stamps avoid per-frame allocation of a membership set.
        for (const auto& object : scene) {
            const void* key = object.world.get();
            if (object.facade) {
                key = object.facade->meshIdentity.get();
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
                    g.identity = object.facade->meshIdentity;
                } else if (object.landingFinishes) {
                    g.identity = object.landingFinishes;
                }
                g.bounds = g.facade ? object.facade->bounds : contourBounds(object.world->contours);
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
            placements.push_back({&g, object.offset, object.rear, object.scale});
            ++stats.visible;
            if (!g.buffer) {
                std::span<const architecture::Entrance> landings;
                if (object.landingFinishes) {
                    landings = *object.landingFinishes;
                }
                auto mesh = object.facade ? prepareFacade(*object.facade, catalog)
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
            if (painted) {
                needed |= g.needed;
            }
        }
        std::erase_if(cache, [&](const auto& item) { return item.second.present != frameNumber; });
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
        requestMaps(needed, stats);
        for (const auto& m : materials) {
            if (m) {
                stats.textureBytes += m->bytes;
            }
        }
    }
    void island(SDL_GPUCommandBuffer* cmd, const Geometry& g, bool rear, bool first, const Camera& camera,
                const Viewport& viewport, const Appearance& look, RenderStats& stats) {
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
        auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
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
        } else {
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
            SDL_EndGPURenderPass(pass);
            return;
        }
        SDL_BindGPUGraphicsPipeline(pass, paint.get());
        Material bound = Material::Count;
        for (const auto& batch : surfaces) {
            // Several visible spans can share one sampler triple and uniform block.
            if (bound != batch.material) {
                bound = batch.material;
                const auto i = size_t(batch.material);
                const auto& m = *materials[i];
                const auto& d = catalog[i];
                const SDL_GPUTextureSamplerBinding bindings[] = {{m.albedo.get(), m.sampler.get()},
                                                                 {m.relief.get(), m.sampler.get()},
                                                                 {m.response.get(), m.sampler.get()}};
                SDL_BindGPUFragmentSamplers(pass, 0, bindings, 3);
                const std::array<float, 12> params{float(d.sizeM.x),
                                                   float(d.sizeM.y),
                                                   float(d.reliefM),
                                                   rear ? .72f : 1.f,
                                                   look.light[0],
                                                   look.light[1],
                                                   look.light[2],
                                                   float(look.view),
                                                   float(i),
                                                   look.relief,
                                                   0,
                                                   0};
                SDL_PushGPUFragmentUniformData(cmd, 0, params.data(), sizeof(params));
            }
            draw(batch.first, batch.count);
        }
        SDL_EndGPURenderPass(pass);
    }
};
PainterlyRenderer::PainterlyRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer,
                                     const std::filesystem::path& assets, bool backgroundLoading,
                                     DrawLayout layout)
    : impl(std::make_unique<Impl>(device, renderer, assets, backgroundLoading, layout)) {}
PainterlyRenderer::~PainterlyRenderer() = default;
bool PainterlyRenderer::hasReadyMaps() const {
    return impl->hasReadyMaps();
}
RenderStats PainterlyRenderer::draw(std::span<const Instance> scene, const Camera& camera,
                                    const Viewport& viewport, const Appearance& look, bool synchronize) {
    RenderStats stats;
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight =
        camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    impl->prepare(scene, {topLeft.x, bottomRight.x, topLeft.y, bottomRight.y}, look.view != View::Silhouette,
                  stats);
    if (!stats.visible) {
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
    bool first = true;
    for (bool rear : {true, false}) {
        for (const auto& placement : impl->placements) {
            if (placement.rear == rear) {
                auto localCamera = camera;
                localCamera.center.x -= placement.offset.x;
                localCamera.center.y -= placement.offset.y;
                localCamera.center.x /= placement.scale;
                localCamera.center.y /= placement.scale;
                localCamera.zoom *= placement.scale;
                impl->island(cmd, *placement.geometry, rear, first, localCamera, viewport, look, stats);
                first = false;
            }
        }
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
    requireGpu(SDL_RenderTexture(impl->renderer, impl->canvas.get(), nullptr, nullptr),
               "Composite painterly canvas");
    stats.frameMs = since(start) - stats.fenceMs;
    return stats;
}
} // namespace riot::paint
