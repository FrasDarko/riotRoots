#include "gpuResources.hpp"
#include "paintLayout.hpp"
#include "riot/procgen/terrain/scene.hpp"
#include <algorithm>
#include <bitset>
#include <cmath>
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
    std::filesystem::path materialFolder;
    Catalog catalog;
    SkinLibrary skins;
    /// An image set a skin brings, on the GPU. It is decoded when a visible room first uses it.
    struct Replacement {
        SurfaceMaps maps;
        Registration registration;
        std::uint64_t used{}; ///< The last frame a visible batch was drawn with it.
    };
    std::map<std::string, Replacement> replacements; ///< By SkinTexture::key.
    std::vector<Replacement*> resident;              ///< By index into skins.textures; null until loaded.
    std::vector<std::uint64_t> wanted;               ///< By index: the last frame a visible batch used it.
    std::set<std::string> failed;                    ///< Keys that could not be loaded, until a reload.
    /// Skins bring image sets painted at up to 400 texels per metre; the view never needs more than this.
    static constexpr double replacementTexelsPerMetre = 256;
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
    Pipeline mask, paint, solid, roomPaint;
    bool background;
    DrawLayout layout;
    std::vector<Batch> cropped;
    std::uint64_t frameNumber{};
    using Slots = std::bitset<size_t(Material::Count)>;
    Slots available;
    std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> materials;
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
                    materials[i] = loadMaps(device, materialFolder, catalog[i], uploads);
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
    void ensureRoomPipeline() {
        if (roomPaint) {
            return;
        }
        const auto vertex =
            loadShader(device, assets / "shaders" / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto fragment =
            loadShader(device, assets / "shaders" / "room.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
        roomPaint = pipeline(device, vertex.get(), fragment.get(), stencilFormat, false);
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
    Loaded load(Slots missing, const std::vector<SkinTexture>& sets) const {
        Loaded result;
        for (size_t i = 0; i < materials.size(); ++i) {
            if (missing.test(i)) {
                try {
                    result.maps[i] = loadMaps(device, materialFolder, catalog[i], result.timing);
                } catch (const std::invalid_argument& e) {
                    result.maps[i] = neutralMaps(device);
                    result.diagnostics.push_back(catalog[i].id + ": " + e.what() +
                                                 "; displaying neutral steel.");
                }
            }
        }
        for (const auto& set : sets) {
            try {
                result.sets.emplace_back(set.key,
                                         Replacement{loadMaps(device, materialFolder, set.registration,
                                                              result.timing, replacementTexelsPerMetre),
                                                     set.registration});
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
        return wanted[i] == frameNumber && !resident[i] && !failed.contains(skins.textures[i].key);
    }
    void requestMaps(Slots needed, RenderStats& stats) {
        auto missing = needed & ~available;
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
            publish(load(missing, queue), stats);
            return;
        }
        loading = std::async(std::launch::async, [this, missing, queue = std::move(queue)] {
            // std::async owns this thread. SDL asks foreign threads to release their thread-local
            // state on exit, including when a decode or upload raises an exception.
            struct ThreadCleanup {
                ~ThreadCleanup() {
                    SDL_CleanupTLS();
                }
            } cleanup;
            return load(missing, queue);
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
            if (object.door) {
                key = &object.door->leaves.at(object.leaf);
            } else if (object.facade) {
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
                if (object.door) {
                    g.identity = object.door;
                    g.bounds = contourBounds(std::span(&object.door->leaves[object.leaf].outline, 1));
                } else if (g.facade) {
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
                ensureRoomPipeline();
            }
            placements.push_back({&g, object.offset, object.rear, object.scale, &object});
            ++stats.visible;
            if (!g.buffer) {
                std::span<const architecture::Entrance> landings;
                if (object.landingFinishes) {
                    landings = *object.landingFinishes;
                }
                auto mesh = object.door     ? prepareDoorLeaf(*object.door, object.leaf, catalog)
                            : object.facade ? prepareFacade(*object.facade, catalog, object.rearEnvelope,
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
                std::array<float, 28> params{float(d.sizeM.x),  float(d.sizeM.y),       float(d.reliefM),
                                             rear ? .72f : 1.f, look.light[0],          look.light[1],
                                             look.light[2],     float(look.view),       float(i),
                                             look.relief,       float(m.constantHeight)};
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
                }
                SDL_PushGPUFragmentUniformData(cmd, 0, params.data(), (styled ? 28 : 12) * sizeof(float));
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
std::array<float, 3> sunlight(const Perspective& view) {
    const auto light = terrain::scene::lightFromAngle(view.sunDeg);
    return {float(light[0]), float(light[1]), float(light[2])};
}
RenderStats PainterlyRenderer::draw(std::span<const Instance> scene, const Camera& camera,
                                    const Viewport& viewport, const Appearance& look, bool synchronize) {
    RenderStats stats;
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight =
        camera.unproject({double(viewport.pixelWidth), double(viewport.pixelHeight)}, viewport);
    impl->prepare(scene, {topLeft.x, bottomRight.x, topLeft.y, bottomRight.y}, look, stats);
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
                // A door leaf shows only inside its doorway: what has slid into the head or the
                // threshold is cut away.
                std::optional<SDL_Rect> clip;
                bool hidden = false;
                if (const auto& door = placement.source->door) {
                    // The room around it is drawn walkFrontM lower than its gameplay outline.
                    const auto a =
                        camera.project({door->aperture.left, door->aperture.top + walkFrontM}, viewport);
                    const auto b =
                        camera.project({door->aperture.right, door->aperture.bottom + walkFrontM}, viewport);
                    const int left = std::max(0, int(std::lround(a.x))),
                              top = std::max(0, int(std::lround(a.y)));
                    const int right = std::min(viewport.pixelWidth, int(std::lround(b.x)));
                    const int bottom = std::min(viewport.pixelHeight, int(std::lround(b.y)));
                    hidden = right <= left || bottom <= top;
                    clip = SDL_Rect{left, top, right - left, bottom - top};
                }
                // Each casting requires an independent parity stencil clear. A hidden leaf still
                // opens its pass, which clears the canvas when it is the first.
                auto* pass = impl->beginPass(cmd, first);
                if (clip && !hidden) {
                    SDL_SetGPUScissor(pass, &*clip);
                }
                if (!hidden) {
                    impl->paintPart(cmd, pass, *placement.geometry, rear, localCamera, viewport, look,
                                    *placement.source, stats);
                }
                SDL_EndGPURenderPass(pass);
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
    compositeCached();
    stats.frameMs = since(start) - stats.fenceMs;
    return stats;
}
} // namespace riot::paint
