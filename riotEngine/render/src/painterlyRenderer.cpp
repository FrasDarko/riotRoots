#include "geologyMesh.hpp"
#include "gpuResources.hpp"
#include "paintLayout.hpp"
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <cstdlib>
#include <future>
namespace riot::paint {
namespace {
using Canvas = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
double since(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
struct Geometry {
    std::shared_ptr<const void> identity;
    bool facade{}, geology{}, windCarved{}, walkingFace{}, needsField{};
    float contourFloorM{};
    Mesh mesh;
    PaintPartition partition;
    Buffer buffer;
    Texture boundaries, plates, facets;
    size_t bytes{}, fieldBytes{};
    organic::Bounds bounds{};
    std::uint64_t present{}, lastVisible{};
    std::bitset<size_t(Material::Count)> needed;
};
Pipeline pipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                  SDL_GPUTextureFormat stencil, bool mask, bool useStencil = true) {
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
    ds.enable_stencil_test = useStencil;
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
    std::map<std::string, SurfaceMaps> replacements;
    std::array<std::string, size_t(Material::Sandstone)> revisions{};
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
    Pipeline mask, paint, solid, roomPaint, geologicalPaint, geologicalSolid;
    Sampler fieldSampler;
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
        RockTreatment rock;
        const Instance* source;
    };
    std::vector<Placement> placements;
    Canvas canvas{nullptr, SDL_DestroyTexture};
    Texture stencil;
    SDL_GPUTexture* colorTarget{}; // Borrowed from canvas, for offscreen native GPU passes only.
    int width{}, height{};
    using Faces = std::vector<std::shared_ptr<const legacyTerrain::Mesh>>;
    struct FieldMaps {
        std::shared_ptr<const legacyTerrain::Mesh> owner;
        Texture boundary, plates, facets;
        size_t bytes{};
    };
    struct Loaded {
        std::vector<FieldMaps> fields;
        std::array<std::optional<SurfaceMaps>, size_t(Material::Count)> maps;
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
        const auto vert = loadShader(dev, folder / "shaders" / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto parity = loadShader(dev, folder / "shaders" / "parity.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
        const auto frag = loadShader(dev, folder / "shaders" / "casting.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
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
        // Only explicitly replaced channels need additional GPU resources. Deduplicate across all
        // roles and retire obsolete sets before accepting a new library.
        std::erase_if(replacements, [&](const auto& item) { return !next.textures.contains(item.first); });
        size_t bytes = 0;
        for (const auto& [key, maps] : replacements) {
            bytes += maps.bytes;
        }
        for (const auto& [key, definition] : next.textures) {
            if (replacements.contains(key)) {
                continue;
            }
            try {
                const auto estimate = size_t(definition.pixels[0]) * definition.pixels[1] * 16;
                if (bytes + estimate > 128 * 1024 * 1024) {
                    throw std::runtime_error("128 MiB custom map budget exceeded");
                }
                auto maps = loadMaps(device, materialFolder, definition, uploads);
                bytes += maps.bytes;
                replacements.emplace(key, std::move(maps));
            } catch (const std::exception& e) {
                next.diagnostics.push_back(definition.id + ": " + e.what());
            }
        }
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
        return skins.finish(source.skinNames.empty() ? standard : source.skinNames.at(batch.element), role);
    }
    void ensureRoomPipeline() {
        if (roomPaint) {
            return;
        }
        const auto vertex = loadShader(device, assets / "shaders" / "casting.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto fragment =
            loadShader(device, assets / "shaders" / "room.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
        roomPaint = pipeline(device, vertex.get(), fragment.get(), stencilFormat, false);
    }
    void ensureGeologyPipelines() {
        if (geologicalPaint) {
            return;
        }
        // Industrial-only scenes pay no geological pipeline creation or texture upload costs.
        const auto vertex = loadShader(device, assets / "shaders" / "geology.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        const auto fragment =
            loadShader(device, assets / "shaders" / "geology.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 1);
        const auto flat = loadShader(device, assets / "shaders" / "parity.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
        auto painted = pipeline(device, vertex.get(), fragment.get(), stencilFormat, false, false);
        geologicalSolid = pipeline(device, vertex.get(), flat.get(), stencilFormat, false, false);
        // Owner-local fields end at their padded bounds. Artistic maps may repeat in both axes.
        SDL_GPUSamplerCreateInfo sampling{};
        sampling.min_filter = sampling.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampling.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        sampling.address_mode_u = sampling.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampling.max_lod = 32;
        fieldSampler = {SDL_CreateGPUSampler(device, &sampling), {device}};
        requireGpu(bool(fieldSampler), "Create geological field sampler");
        geologicalPaint = std::move(painted);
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
    Loaded load(Slots missing, const Faces& faces) const {
        Loaded result;
        for (size_t i = 0; i < materials.size(); ++i) {
            if (missing.test(i)) {
                try {
                    result.maps[i] = loadMaps(device, materialFolder, catalog[i], result.timing);
                } catch (const std::invalid_argument& e) {
                    if (catalog[i].opaqueGeology) {
                        throw;
                    }
                    result.maps[i] = neutralMaps(device);
                    result.diagnostics.push_back(catalog[i].id + ": " + e.what() +
                                                 "; displaying neutral steel.");
                }
            }
        }
        for (const auto& face : faces) {
            // A deferred CPU field is resolved once here, including for synchronous capture.
            // Each renderer owns its device textures; both draw layouts share one CPU result.
            const auto& field = face->field->get();
            const auto start = SDL_GetTicksNS();
            size_t bytes = 0;
            auto boundary = uploadRockMap(device, field.boundary, bytes);
            auto plates = uploadRockMap(device, field.relief, bytes);
            auto facets = uploadRockMap(device, field.surface, bytes);
            result.fields.push_back({face, std::move(boundary), std::move(plates), std::move(facets), bytes});
            result.timing.uploadMs += since(start);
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
                stats.mapUploads += materials[i]->response ? 3 : 2;
            }
        }
        for (auto& field : loaded.fields) {
            // Identity pins the exact immutable revision. Discard a completed edit that is
            // no longer present without ever binding its maps to a replacement formation.
            stats.mapUploads += 3;
            const auto it = cache.find(field.owner.get());
            if (it != cache.end() && it->second.buffer) {
                auto& g = it->second;
                g.boundaries = std::move(field.boundary);
                g.plates = std::move(field.plates);
                g.facets = std::move(field.facets);
                g.fieldBytes = field.bytes;
            }
        }
        stats.decodeMs += loaded.timing.decodeMs;
        stats.uploadMs += loaded.timing.uploadMs;
    }
    bool hasReadyMaps() const {
        return loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    void requestMaps(Slots needed, Faces faces, RenderStats& stats) {
        auto missing = needed & ~available;
        if (missing.none() && faces.empty()) {
            return;
        }
        if (!background) {
            publish(load(missing, faces), stats);
            return;
        }
        if (!loading.valid()) {
            loading = std::async(std::launch::async, [this, missing, faces = std::move(faces)] {
                // std::async owns this thread. SDL asks foreign threads to release their thread-local
                // state on exit, including when a decode or upload raises an exception.
                struct ThreadCleanup {
                    ~ThreadCleanup() {
                        SDL_CleanupTLS();
                    }
                } cleanup;
                return load(missing, faces);
            });
        }
        stats.pending = true;
    }
    // Rock and soil each sample two registered map triples. Changing these bindings leaves
    // position, UVs and the immutable vertex buffer intact (including section-local overrides).
    static std::pair<Material, Material> facies(Material source, RockTreatment treatment,
                                                const Geometry& geometry) {
        if (source == Material::Earth) {
            return {source,
                    treatment == RockTreatment::Weathered ? Material::WeatheredRock : Material::Sandstone};
        }
        if (geometry.walkingFace && treatment == RockTreatment::Stratified) {
            // The horizontal bed exposes worn sandstone. The adjoining cut face reveals strata.
            return {Material::Sandstone, Material::WeatheredRock};
        }
        if (geometry.windCarved) {
            // One quiet master covers exposed rock. Weathered bands and cool inclusions
            // occupy different geological regions, while historical pairs retain their registration.
            switch (treatment) {
            case RockTreatment::Stratified:
                return {Material::StratifiedFace, Material::WeatheredRock};
            case RockTreatment::Golden:
                return {Material::ScouredFace, Material::Sandstone};
            case RockTreatment::Weathered:
                return {Material::WeatheredRock, Material::ScouredFace};
            case RockTreatment::Mineral:
                return {Material::ScouredFace, Material::MineralStone};
            }
        }
        if (treatment == RockTreatment::Weathered) {
            return {Material::WeatheredRock, Material::Sandstone};
        }
        return {Material::Sandstone,
                treatment == RockTreatment::Mineral ? Material::MineralStone : Material::WeatheredRock};
    }
    static Slots required(const Geometry& g, RockTreatment treatment) {
        if (!g.geology) {
            return g.needed;
        }
        Slots slots;
        for (auto source : {Material::Sandstone, Material::Earth}) {
            if (g.needed.test(size_t(source))) {
                const auto [a, b] = facies(source, treatment, g);
                slots.set(size_t(a));
                slots.set(size_t(b));
            }
        }
        return slots;
    }
    void prepare(std::span<const Instance> scene, const organic::Bounds& view, const Appearance& look,
                 RenderStats& stats) {
        ++frameNumber;
        placements.clear();
        Slots needed;
        Faces faces;
        if (hasReadyMaps()) {
            publish(loading.get(), stats);
        }
        // Keep bounds for current immutable identities. Invisible islands need neither UV generation,
        // material requests nor draw calls. Frame stamps avoid per-frame allocation of a membership set.
        for (const auto& object : scene) {
            const void* key = object.world.get();
            if (object.geology) {
                key = object.geology.get();
            } else if (object.facade) {
                key = (object.rearEnvelope ? object.facade->rearIdentity : object.facade->meshIdentity).get();
            } else if (object.landingFinishes) {
                key = object.landingFinishes.get();
            }
            if (!key || (!object.geology && !object.facade && object.world->contours.empty()) ||
                (object.geology && object.geology->strips.empty() && object.geology->surface.empty())) {
                continue;
            }
            auto [it, added] = cache.try_emplace(key);
            auto& g = it->second;
            if (added) {
                g.facade = bool(object.facade);
                g.identity = object.world;
                g.geology = bool(object.geology);
                g.needsField = g.geology && bool(object.geology->field);
                g.contourFloorM = g.needsField ? float(object.geology->contourFloorM) : 0.f;
                g.windCarved = g.geology && object.geology->windCarved;
                g.walkingFace = g.windCarved && object.geology->strips.empty();
                if (g.geology) {
                    g.identity = object.geology;
                } else if (g.facade) {
                    g.identity =
                        object.rearEnvelope ? object.facade->rearIdentity : object.facade->meshIdentity;
                } else if (object.landingFinishes) {
                    g.identity = object.landingFinishes;
                }
                g.bounds = g.geology  ? object.geology->bounds
                           : g.facade ? object.facade->bounds
                                      : contourBounds(object.world->contours);
            }
            g.present = frameNumber;
            const auto& b = g.bounds;
            if (b.right * object.scale + object.offset.x < view.left ||
                b.left * object.scale + object.offset.x > view.right ||
                b.bottom * object.scale + object.offset.y < view.top ||
                b.top * object.scale + object.offset.y > view.bottom) {
                continue;
            }
            if (g.geology) {
                ensureGeologyPipelines();
            }
            if (g.needsField && !g.plates && look.view != View::Silhouette && g.lastVisible != frameNumber) {
                faces.push_back(object.geology);
            }
            g.lastVisible = frameNumber;
            const auto treatment = object.localRock.value_or(look.rock);
            if (!object.skinNames.empty() || (object.facade && !object.facade->shell.empty())) {
                ensureRoomPipeline();
            }
            placements.push_back({&g, object.offset, object.rear, object.scale, treatment, &object});
            ++stats.visible;
            if (!g.buffer) {
                std::span<const architecture::Entrance> landings;
                if (object.landingFinishes) {
                    landings = *object.landingFinishes;
                }
                auto mesh = g.geology       ? prepareGeology(*object.geology, catalog)
                            : object.facade ? prepareFacade(*object.facade, catalog, object.rearEnvelope)
                                            : prepareMesh(*object.world, catalog, g.bounds, landings);
                stats.maskMs += mesh.maskMs;
                stats.uvMs += mesh.uvMs;
                if (layout == DrawLayout::Optimized && !g.geology) {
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
                needed |= required(g, treatment);
                if (!object.skinNames.empty() || (object.facade && !object.facade->shell.empty())) {
                    for (const auto& batch : g.mesh.batches) {
                        const auto& style = finish(object, batch);
                        if (style.material) {
                            needed.set(size_t(*style.material));
                        }
                    }
                }
            }
        }
        std::erase_if(cache, [&](const auto& item) { return item.second.present != frameNumber; });
        requestMaps(needed, std::move(faces), stats);
        for (const auto& [key, maps] : replacements) {
            stats.textureBytes += maps.bytes;
        }
        for (const auto& item : cache) {
            stats.meshBytes += item.second.bytes;
            stats.textureBytes += item.second.fieldBytes;
            stats.indexBytes += item.second.partition.bytes();
        }
        // The visible working set is pinned for this frame. Evict the oldest invisible buffer only
        // under pressure. Returning to a warm island within the budget reuses its existing allocation.
        constexpr size_t meshBudget = 64 * 1024 * 1024;
        while (stats.meshBytes + stats.textureBytes > meshBudget) {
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
            stats.textureBytes -= oldest->fieldBytes;
            oldest->fieldBytes = 0;
            oldest->boundaries.reset();
            oldest->plates.reset();
            oldest->facets.reset();
            oldest->mesh = {};
            stats.indexBytes -= oldest->partition.bytes();
            oldest->partition = {};
        }

        for (const auto& m : materials) {
            if (m) {
                stats.textureBytes += m->bytes;
            }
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
                   RockTreatment treatment, const Instance& source, RenderStats& stats) {
        const double ppm = camera.pixelsPerMeter(viewport);
        std::array<float, 8> projection{float(camera.center.x - g.mesh.origin.x),
                                        float(camera.center.y - g.mesh.origin.y),
                                        float(2 * ppm / width),
                                        float(-2 * ppm / height),
                                        look.depthScale,
                                        0,
                                        0,
                                        0};
        SDL_PushGPUVertexUniformData(cmd, 0, projection.data(),
                                     g.geology ? sizeof(projection) : sizeof(float) * 4);
        SDL_GPUBufferBinding vb{g.buffer.get(), 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        if (!g.geology) {
            SDL_BindGPUGraphicsPipeline(pass, mask.get());
            SDL_SetGPUStencilReference(pass, 1);
        }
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
        if ((required(g, treatment) & ~available).any() || look.view == View::Silhouette ||
            (g.needsField && !g.plates)) {
            SDL_BindGPUGraphicsPipeline(pass, g.geology ? geologicalSolid.get() : solid.get());
            if (g.facade || g.geology) {
                for (const auto& batch : surfaces) {
                    draw(batch.first, batch.count);
                }
            } else {
                draw(g.mesh.maskCount, 6);
            }
            return;
        }
        const bool styled = !source.skinNames.empty() || (source.facade && !source.facade->shell.empty());
        SDL_BindGPUGraphicsPipeline(pass, g.geology ? geologicalPaint.get()
                                          : styled  ? roomPaint.get()
                                                    : paint.get());
        Material bound = Material::Count;
        const SkinFinish* boundStyle = nullptr;
        for (const auto& batch : surfaces) {
            // Several visible spans can share one sampler triple and uniform block.
            if (g.windCarved && batch.material == Material::Earth && look.composition < GeologyStage::Soil) {
                continue;
            }
            const auto* style = styled ? &finish(source, batch) : nullptr;
            if (bound != batch.material || boundStyle != style) {
                boundStyle = style;
                bound = batch.material;
                const auto pair = g.geology ? facies(bound, treatment, g) : std::pair{bound, bound};
                const auto requested = style ? style->material.value_or(pair.first) : pair.first;
                const auto i = size_t(available.test(size_t(requested)) ? requested : pair.first);
                auto replacement = style && !style->textureKey.empty() ? replacements.find(style->textureKey)
                                                                       : replacements.end();
                const auto& m = replacement != replacements.end() ? replacement->second : *materials[i];
                const auto& d = catalog[i];
                const SDL_GPUTextureSamplerBinding bindings[] = {{m.albedo.get(), m.sampler.get()},
                                                                 {m.relief.get(), m.sampler.get()},
                                                                 {m.response.get(), m.sampler.get()}};
                SDL_BindGPUFragmentSamplers(pass, 0, bindings, g.geology ? 2 : 3);
                if (g.geology) {
                    const auto& other = *materials[size_t(pair.second)];
                    const SDL_GPUTextureSamplerBinding extra[] = {
                        {other.albedo.get(), other.sampler.get()},
                        {other.relief.get(), other.sampler.get()},
                        {g.boundaries ? g.boundaries.get() : other.relief.get(), fieldSampler.get()},
                        {g.plates ? g.plates.get() : other.relief.get(), fieldSampler.get()},
                        {g.facets ? g.facets.get() : other.relief.get(), fieldSampler.get()}};
                    SDL_BindGPUFragmentSamplers(pass, 2, extra, 5);
                }
                std::array<float, 24> params{float(d.sizeM.x),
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
                                             float(treatment),
                                             float(g.windCarved),
                                             float(look.composition),
                                             g.contourFloorM,
                                             0};
                if (style) {
                    params[8] = float(bound);
                    params[9] *= style->relief;
                    std::copy(style->tint.begin(), style->tint.end(), params.begin() + 12);
                    params[15] = style->wear;
                    params[16] = style->scaleX;
                    params[17] = style->scaleY;
                    params[18] = style->cosine;
                    params[19] = style->sine;
                    params[20] = style->opacity;
                    params[21] = style->transmission;
                    params[22] = style->returnShade;
                    params[23] = style->daylightReach;
                }
                SDL_PushGPUFragmentUniformData(cmd, 0, params.data(),
                                               (g.geology ? 16
                                                : styled  ? 24
                                                          : 12) *
                                                   sizeof(float));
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
    SDL_GPURenderPass* rockPass = nullptr;
    for (bool rear : {true, false}) {
        for (const auto& placement : impl->placements) {
            if (placement.rear == rear) {
                auto localCamera = camera;
                localCamera.center.x -= placement.offset.x;
                localCamera.center.y -= placement.offset.y;
                localCamera.center.x /= placement.scale;
                localCamera.center.y /= placement.scale;
                localCamera.zoom *= placement.scale;
                // Consecutive geological sections share one pass. Industrial castings require
                // independent parity stencil clears and retain their original ordering.
                const bool rock = placement.geometry->geology;
                if (!rock && rockPass) {
                    SDL_EndGPURenderPass(rockPass);
                    rockPass = nullptr;
                }
                auto* pass = rockPass ? rockPass : impl->beginPass(cmd, first);
                impl->paintPart(cmd, pass, *placement.geometry, rear, localCamera, viewport, look,
                                placement.rock, *placement.source, stats);
                if (rock) {
                    rockPass = pass;
                } else {
                    SDL_EndGPURenderPass(pass);
                }
                first = false;
            }
        }
    }
    if (rockPass) {
        SDL_EndGPURenderPass(rockPass);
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
