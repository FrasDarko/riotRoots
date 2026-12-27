#include "prkos/render/grass.hpp"
#include "gpuResources.hpp"
#include "prkos/sokrat/grass.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace prkos::paint {
namespace {
using Vec = std::array<float, 4>;
Pipeline pipeline(SDL_GPUDevice* gpu, const std::filesystem::path& path, bool wire, bool overdraw = false) {
    auto vs = loadShader(gpu, path / "grass.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 2, 1);
    auto fs = loadShader(gpu, path / "grass.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 4, 1);
    SDL_GPUVertexBufferDescription layout{0, sizeof(grass::Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute fields[] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
                                       {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16},
                                       {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32}};
    auto target = paintTarget(false);
    if (overdraw) {
        auto& blend = target.blend_state;
        blend.enable_blend = true;
        blend.src_color_blendfactor = blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.src_alpha_blendfactor = blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs.get();
    info.fragment_shader = fs.get();
    info.vertex_input_state = {&layout, 1, fields, 3};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = wire ? SDL_GPU_FILLMODE_LINE : SDL_GPU_FILLMODE_FILL;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = paintDepth(gpu);
    info.depth_stencil_state.enable_depth_test = !overdraw;
    info.depth_stencil_state.enable_depth_write = !overdraw;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    Pipeline out{SDL_CreateGPUGraphicsPipeline(gpu, &info), {gpu}};
    requireGpu(bool(out), "Create Grass Patch pipeline");
    return out;
}
// One sRGB sheet per renderer, independent of style and patch count.
Texture groundCover(SDL_GPUDevice* gpu, const std::filesystem::path& assets, size_t& allocated) {
    constexpr int tile = 1024, side = 2 * tile;
    constexpr const char* names[] = {"soil.png", "humus.png", "litter.png", "turf.png"};
    std::vector<Uint8> bytes(side * side * 4);
    using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Image sheet{SDL_CreateSurfaceFrom(side, side, SDL_PIXELFORMAT_RGBA32, bytes.data(), 4 * side),
                SDL_DestroySurface};
    requireGpu(bool(sheet), "Create ground cover sheet");
    for (int i = 0; i < 4; ++i) {
        auto path = assets / "vegetation/ground" / names[i];
        Image src{SDL_LoadPNG(path.string().c_str()), SDL_DestroySurface};
        requireGpu(bool(src), names[i]);
        SDL_Rect dest{(i % 2) * tile, (i / 2) * tile, tile, tile};
        requireGpu(SDL_SetSurfaceBlendMode(src.get(), SDL_BLENDMODE_NONE) &&
                       SDL_BlitSurfaceScaled(src.get(), nullptr, sheet.get(), &dest, SDL_SCALEMODE_LINEAR),
                   "Pack ground cover");
    }
    return uploadTexture(gpu, bytes, side, side, true, allocated);
}
Texture blades(SDL_GPUDevice* gpu, const grass::Atlas& image) {
    if (image.size() != grass::atlasBytes) {
        throw std::invalid_argument("Incomplete grass atlas");
    }
    SDL_GPUTextureCreateInfo desc{};
    desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    desc.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    desc.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    desc.width = grass::atlasWidth;
    desc.height = grass::atlasHeight;
    desc.layer_count_or_depth = grass::atlasLayers;
    desc.num_levels = grass::atlasLevels;
    Texture out{SDL_CreateGPUTexture(gpu, &desc), {gpu}};
    requireGpu(bool(out), "Create grass atlas");
    SDL_GPUTransferBufferCreateInfo t{};
    t.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    t.size = Uint32(image.size());
    GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> transfer{
        SDL_CreateGPUTransferBuffer(gpu, &t), {gpu}};
    requireGpu(bool(transfer), "Create grass staging");
    auto* mapped = SDL_MapGPUTransferBuffer(gpu, transfer.get(), false);
    requireGpu(mapped, "Map grass staging");
    std::memcpy(mapped, image.data(), image.size());
    SDL_UnmapGPUTransferBuffer(gpu, transfer.get());
    auto* cmd = SDL_AcquireGPUCommandBuffer(gpu);
    requireGpu(cmd, "Record grass mips");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    Uint32 offset = 0;
    for (Uint32 layer = 0; layer < desc.layer_count_or_depth; ++layer) {
        for (Uint32 i = 0; i < desc.num_levels; ++i) {
            auto w = desc.width >> i, h = desc.height >> i;
            SDL_GPUTextureTransferInfo from{transfer.get(), offset, w, h};
            SDL_GPUTextureRegion to{out.get(), i, layer, 0, 0, 0, w, h, 1};
            SDL_UploadToGPUTexture(copy, &from, &to, false);
            offset += 4 * w * h;
        }
    }
    SDL_EndGPUCopyPass(copy);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Upload grass mips");
    return out;
}
struct Range {
    Uint32 start{}, count{};
};
struct Refinement {
    Buffer vertices, indices;
    std::array<Range, 2> rows{};
    size_t bytes{};
    int lod = -1;
};
struct Resident {
    Refinement detail;
    Texture mask;
    Buffer vertices, indices;
    Range base;
    Range strips[3][2]{};
    size_t bytes{};
    std::uint64_t revision{};
};
struct Group {
    size_t cpu{};
    std::weak_ptr<const grass::Atlas> source;
    std::shared_ptr<SDL_GPUTexture> atlas;
    double meanLight = 1; ///< grass::meanLight, for beds with a palette.
    std::map<int, Resident> pages;
};
Vec color(unsigned rgb, double a) {
    auto linear = [](unsigned n) {
        double x = (n & 255) / 255.;
        return float(x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4));
    };
    return {linear(rgb >> 16), linear(rgb >> 8), linear(rgb), float(a)};
}
} // namespace
size_t GrassObject::storage() const {
    size_t bytes = sizeof(GrassObject) + patch.surface.line.capacity() * sizeof(grass::Knot);
    auto& bed = patch.bed;
    bytes += bed.gaps.capacity() * sizeof(grass::Gap) +
             bed.widths.capacity() * sizeof(std::array<double, 2>) +
             bed.strokes.capacity() * sizeof(grass::Stroke);
    for (auto& stroke : bed.strokes)
        bytes += stroke.path.capacity() * sizeof(grass::Point);
    if (bed.region)
        bytes += bed.region->outline.capacity() * sizeof(std::array<double, 2>) +
                 bed.region->landings.capacity() * sizeof(double);
    for (auto* mask : {&patch.mask, &patch.cover})
        for (auto& [key, grid] : mask->pages)
            bytes += sizeof(grid) + sizeof(key) + grid.bits.capacity() * 2 + grid.distance.capacity() * 4;
    auto count = [&](auto& mesh) {
        bytes += mesh.vertices.capacity() * sizeof(grass::Vertex) + mesh.indices.capacity() * 4;
    };
    for (auto& [key, s] : patch.slices) {
        bytes += sizeof(s) + sizeof(key) + s.pixels.capacity();
        count(s.base);
        for (auto& parts : s.strips)
            for (auto& mesh : parts)
                count(mesh);
    }
    return bytes;
}
void GrassMotion::advance(std::span<const GrassContact> feet, double elapsed,
                          std::span<const GrassObject> objects) {
    bool meadow = std::ranges::any_of(objects, [](auto& o) { return o.patch.style.profile.has_value(); });
    // Use the simulation clock, independently of wind and camera captures.
    constexpr double recovery = .60, interval = recovery / (samples - 1);
    if (elapsed >= recovery) {
        trail = {};
        fraction = 0;
        elapsed = 0;
    }
    const double steps = std::max(0., elapsed) / interval;
    const int ticks = int(fraction + steps);
    for (size_t i = 0; i < trail.size(); ++i) {
        auto& row = trail[i];
        const auto now = i < feet.size() ? feet[i] : GrassContact{};
        if (meadow && now.radius > 0) {
            // Resolve one supporting walk in local metres before the painter projects depth.
            // Slot 0 is the unconstrained preview, SIZE_MAX denotes an airborne actor.
            size_t best = SIZE_MAX;
            double error = .45;
            for (size_t j = 0; j < objects.size(); ++j) {
                auto& obj = objects[j];
                auto& patch = obj.patch;
                auto& surface = patch.surface;
                double x = now.x - obj.x;
                if (surface.line.size() < 2 || x < surface.line.front().x || x > surface.line.back().x)
                    continue;
                double arc = surface.arcAt(x), depth = patch.depth(arc);
                if (depth <= 0)
                    continue;
                auto at = surface.project(arc, .5 * depth, depth);
                double distance = std::abs(at.y + obj.y - now.y);
                if (at.valid && distance < error) {
                    best = j + 1;
                    error = distance;
                }
            }
            if (best != SIZE_MAX && best != supports[i])
                row = {};
            if (best != SIZE_MAX)
                supports[i] = best;
            if (row[0].radius > 0 && std::hypot(now.x - row[0].x, now.y - row[0].y) > .65 + 14 * elapsed)
                row = {};
        }
        const auto last = row[0];
        // Never paint a continuous path through a respawn or zone change.
        const bool continuous = last.radius > 0 && now.radius > 0 &&
                                std::hypot(now.x - last.x, now.y - last.y) < .65 + 14 * elapsed;
        for (int tick = 1; tick <= ticks; ++tick) {
            std::move_backward(row.begin() + 1, row.end() - 1, row.end());
            if (continuous) {
                const float t = float((tick - fraction) / steps);
                row[1] = {std::lerp(last.x, now.x, t), std::lerp(last.y, now.y, t),
                          std::lerp(last.radius, now.radius, t), std::lerp(last.velocity, now.velocity, t)};
            } else {
                row[1] = tick == 1 ? last : GrassContact{};
            }
        }
        // Capture brief contacts shorter than one interval on release.
        if (!continuous && ticks == 0 && last.radius > 0) {
            row[1] = last;
        }
        row[0] = now;
    }
    fraction += steps - ticks;
}
struct GrassRenderer::Impl {
    SDL_GPUDevice* gpu;
    SDL_Renderer* renderer;
    Pipeline solid, wire, overdraw;
    Sampler sample;
    size_t groundBytes{};
    Texture ground;
    std::vector<Group> groups;
    GrassStats stats;
    std::map<int, Resident> staged;
    size_t transferred{}, waiting{};
    std::vector<grass::Vertex> vertices;
    std::vector<Uint32> indices;
    size_t copied{}, peak{}, changes{}, rebuilt{}, fallback{}, cpu{}, resident{}, refined{}, cold{};
    bool stream = false;
    double lastX{};
    using Target = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    Target rear{nullptr, SDL_DestroyTexture}, nearLayer{nullptr, SDL_DestroyTexture};
    Texture depth;
    int width{}, height{};
    Impl(SDL_GPUDevice* device, SDL_Renderer* screen, const std::filesystem::path& assets)
        : gpu(device), renderer(screen), solid(pipeline(gpu, assets / "shaders", false)),
          wire(pipeline(gpu, assets / "shaders", true)),
          overdraw(pipeline(gpu, assets / "shaders", false, true)),
          ground(groundCover(gpu, assets, groundBytes)) {
        SDL_GPUSamplerCreateInfo desc{};
        desc.min_filter = desc.mag_filter = SDL_GPU_FILTER_LINEAR;
        desc.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        desc.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        desc.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        desc.max_lod = grass::atlasLevels - 1;
        sample = {SDL_CreateGPUSampler(gpu, &desc), {gpu}};
        requireGpu(bool(sample), "Grass sampler");
    }
    SDL_Texture* resize(int w, int h, bool front, SDL_Texture* layer) {
        if (w != width || h != height) {
            SDL_GPUTextureCreateInfo desc{};
            desc.type = SDL_GPU_TEXTURETYPE_2D;
            desc.format = paintDepth(gpu);
            desc.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
            desc.width = w;
            desc.height = h;
            desc.layer_count_or_depth = desc.num_levels = 1;
            depth = {SDL_CreateGPUTexture(gpu, &desc), {gpu}};
            requireGpu(bool(depth), "Grass depth");
            width = w;
            height = h;
        }
        if (layer) {
            return layer;
        }
        auto& target = front ? nearLayer : rear;
        if (!target || target->w != w || target->h != h) {
            target.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h));
            requireGpu(bool(target), "Grass target");
            requireGpu(SDL_SetTextureBlendMode(target.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED),
                       "Grass blend");
        }
        return target.get();
    }
};
GrassRenderer::GrassRenderer(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(gpu, renderer, assets)) {}
GrassRenderer::~GrassRenderer() = default;
const GrassStats& GrassRenderer::stats() const {
    return impl->stats;
}
void GrassRenderer::cancelStage() {
    impl->staged.clear();
    impl->copied = impl->waiting = 0;
}
void GrassRenderer::upload(std::span<const GrassObject> objects, bool stream) {
    impl->stream = stream;
    impl->changes = impl->rebuilt = impl->peak = impl->cold = 0;
    cancelStage();
    impl->groups.clear();
    impl->groups.resize(objects.size());
    impl->stats = {};
    impl->stats.bytes = impl->groundBytes;
    for (size_t i = 0; i < objects.size(); ++i) {
        update(i, objects[i], true, true);
    }
    impl->peak = std::max(impl->peak, impl->stats.bytes);
    impl->cold = impl->stats.bytes;
}
void GrassRenderer::update(size_t index, const GrassObject& object, bool geometry, bool atlas) {
    auto& p = *impl;
    auto& group = p.groups.at(index);
    if (atlas) {
        if (!object.atlas) {
            throw std::invalid_argument("Missing grass atlas");
        }
        // Patches share immutable CPU pixels. Keep one matching GPU allocation
        // per scene and count its bytes once, including after live edits.
        auto match = std::ranges::find_if(
            p.groups, [&](const Group& candidate) { return candidate.source.lock() == object.atlas; });
        bool create = match == p.groups.end();
        std::shared_ptr<SDL_GPUTexture> next =
            create ? std::shared_ptr<SDL_GPUTexture>(blades(p.gpu, *object.atlas)) : match->atlas;
        if (group.atlas.use_count() == 1) {
            p.stats.bytes -= grass::atlasBytes;
        }
        group.atlas = std::move(next);
        group.source = object.atlas;
        if (object.patch.palette) { // the last two layers of a profile are not blades
            group.meanLight = grass::meanLight(*object.atlas, object.patch.style.profile ? 4 : 6);
        }
        if (create) {
            p.stats.bytes += grass::atlasBytes;
            // Keep the staging block and the device image separate while uploading.
            p.peak = std::max(p.peak, p.stats.bytes + grass::atlasBytes);
            ++p.changes;
        }
    }
    if (!geometry) {
        return;
    }
    stage(index, object, SIZE_MAX, SIZE_MAX);
    p.transferred = 0;
}
bool GrassRenderer::stage(size_t index, const GrassObject& object, size_t pages, size_t budget) {
    auto& p = *impl;
    auto& group = p.groups.at(index);
    auto& vertices = p.vertices;
    auto& indices = p.indices;
    p.transferred = 0;
    p.waiting = 0;
    for (auto& [key, s] : object.patch.slices) {
        auto old = group.pages.find(key);
        if (old != group.pages.end() && old->second.revision == s.revision) {
            continue;
        }
        auto& r = p.staged[key];
        if (r.revision == s.revision) {
            continue;
        }
        if (!pages || !budget || p.waiting) {
            p.waiting += s.pages;
            continue;
        }
        pages -= std::min(pages, size_t(s.pages));
        if (!r.vertices) {
            vertices.clear();
            indices.clear();
            auto add = [&](auto& mesh) {
                Range range{Uint32(indices.size()), Uint32(mesh.indices.size())};
                for (auto i : mesh.indices) {
                    indices.push_back(Uint32(vertices.size()) + i);
                }
                vertices.insert(vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
                return range;
            };
            r.base = add(s.base);
            for (int i = p.stream && object.patch.style.profile ? 2 : 0; i < 3; ++i) {
                for (int j = 0; j < 2; ++j) {
                    r.strips[i][j] = add(s.strips[i][j]);
                }
            }

            r.vertices =
                meshBuffer(p.gpu, vertices.size() * sizeof(grass::Vertex), SDL_GPU_BUFFERUSAGE_VERTEX);
            r.indices = meshBuffer(p.gpu, indices.size() * sizeof(Uint32), SDL_GPU_BUFFERUSAGE_INDEX);
            r.bytes =
                s.pixels.size() + vertices.size() * sizeof(grass::Vertex) + indices.size() * sizeof(Uint32);
            SDL_GPUTextureCreateInfo desc{};
            desc.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
            desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            desc.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            desc.width = s.pitch;
            desc.height = s.rows;
            desc.layer_count_or_depth = desc.num_levels = 1;
            r.mask = {SDL_CreateGPUTexture(p.gpu, &desc), {p.gpu}};
            requireGpu(bool(r.mask), "Grass page texture");
        }
        auto write = [&](auto data, SDL_GPUBuffer* buffer, size_t first) {
            auto bytes = std::as_bytes(std::span(data));
            if (p.copied < first || p.copied >= first + bytes.size()) {
                return;
            }
            size_t offset = p.copied - first;
            size_t quantum = buffer ? 4 : 4 * s.pitch;
            size_t count = std::min(bytes.size() - offset, budget) / quantum * quantum;
            if (!count) {
                return;
            }
            SDL_GPUTransferBufferCreateInfo t{};
            t.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            t.size = Uint32(count);
            GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> transfer{
                SDL_CreateGPUTransferBuffer(p.gpu, &t), {p.gpu}};
            requireGpu(bool(transfer), "Grass upload budget");
            auto* dst = SDL_MapGPUTransferBuffer(p.gpu, transfer.get(), false);
            requireGpu(dst, "Grass transfer");
            std::memcpy(dst, bytes.data() + offset, count);
            SDL_UnmapGPUTransferBuffer(p.gpu, transfer.get());
            auto* cmd = SDL_AcquireGPUCommandBuffer(p.gpu);
            requireGpu(cmd, "Grass upload");
            auto* copy = SDL_BeginGPUCopyPass(cmd);
            if (buffer) {
                SDL_GPUTransferBufferLocation src{transfer.get(), 0};
                SDL_GPUBufferRegion to{buffer, Uint32(offset), Uint32(count)};
                SDL_UploadToGPUBuffer(copy, &src, &to, false);
            } else {
                SDL_GPUTextureTransferInfo src{transfer.get(), 0, Uint32(s.pitch), Uint32(count / quantum)};
                SDL_GPUTextureRegion to{r.mask.get(),
                                        0,
                                        0,
                                        0,
                                        Uint32(offset / quantum),
                                        0,
                                        Uint32(s.pitch),
                                        Uint32(count / quantum),
                                        1};
                SDL_UploadToGPUTexture(copy, &src, &to, false);
            }
            SDL_EndGPUCopyPass(copy);
            requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Commit grass upload");
            p.transferred += count;
            budget -= count;
            p.copied += count;
        };
        write(std::span(vertices), r.vertices.get(), 0);
        write(std::span(indices), r.indices.get(), vertices.size() * sizeof(grass::Vertex));
        write(std::span(s.pixels), nullptr, r.bytes - s.pixels.size());
        if (p.copied < r.bytes) {
            p.waiting += s.pages;
            continue;
        }
        p.copied = 0;
        r.revision = s.revision;
    }
    if (p.waiting) {
        return false;
    }
    size_t pending = 0;
    for (auto& [key, entry] : p.staged)
        pending += entry.bytes;
    p.peak = std::max(p.peak, p.stats.bytes + pending + p.transferred);
    // Publish neighbouring edges together. The old buffers remain live in submitted command buffers.
    std::erase_if(group.pages, [&](auto& entry) {
        if (object.patch.slices.contains(entry.first) && !p.staged.contains(entry.first)) {
            return false;
        }
        p.stats.bytes -= entry.second.bytes + entry.second.detail.bytes;
        return true;
    });
    for (auto& [key, r] : p.staged) {
        p.stats.bytes += r.bytes;
        ++p.rebuilt;
    }
    group.pages.merge(p.staged);
    group.cpu = object.storage();
    return true;
}
void GrassRenderer::prepare(std::span<const GrassObject> objects, const GrassView& view) {
    auto& p = *impl;
    if (!p.stream)
        return;
    const bool forward = view.x >= p.lastX;
    p.lastX = view.x;
    const double half = .5 * view.width / view.scale;
    size_t pages = 2;
    const bool updating = p.transferred > 0;
    constexpr size_t budget = 256u << 10, gpuLimit = 64u << 20;
    p.resident = p.refined = p.cpu = 0;
    for (size_t i = 0; i < objects.size(); ++i) {
        auto& object = objects[i];
        auto& patch = object.patch;
        if (!patch.style.profile)
            continue;
        auto& group = p.groups[i];
        double centre = view.x - object.x;
        int lod = view.forced >= 0
                      ? view.forced
                      : sokrat::grassLod(view.scale * patch.bed.region->height, object.lod, true);
        for (auto& [key, s] : patch.slices) {
            auto& detail = group.pages.at(key).detail;
            p.resident += s.pages;
            const bool wanted = view.enabled && view.strips && lod < 2 &&
                                s.left <= centre + half + (forward ? 8 : 0) &&
                                s.right >= centre - half - (forward ? 0 : 8);
            if (detail.lod >= 0 &&
                ((!wanted && p.stats.bytes > gpuLimit * 3 / 4) || (wanted && detail.lod != lod))) {
                p.stats.bytes -= detail.bytes;
                detail = {};
            }
            if (wanted && detail.lod < 0 && p.staged.empty() && !updating && pages >= size_t(s.pages) &&
                p.stats.bytes < gpuLimit * 9 / 10) {
                size_t size = 0;
                for (auto& mesh : s.strips[lod])
                    size += mesh.vertices.size() * sizeof(grass::Vertex) + mesh.indices.size() * 4;
                if (size + p.transferred <= budget && p.stats.bytes + size <= gpuLimit * 9 / 10) {
                    p.vertices.clear();
                    p.indices.clear();
                    for (int j = 0; j < 2; ++j) {
                        auto& mesh = s.strips[lod][j];
                        detail.rows[j] = {Uint32(p.indices.size()), Uint32(mesh.indices.size())};
                        for (auto idx : mesh.indices)
                            p.indices.push_back(Uint32(p.vertices.size()) + idx);
                        p.vertices.insert(p.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
                    }
                    if (!p.indices.empty()) {
                        detail.vertices = uploadBuffer(p.gpu, std::as_bytes(std::span(p.vertices)),
                                                       SDL_GPU_BUFFERUSAGE_VERTEX);
                        detail.indices = uploadBuffer(p.gpu, std::as_bytes(std::span(p.indices)),
                                                      SDL_GPU_BUFFERUSAGE_INDEX);
                    }
                    detail.bytes = size;
                    detail.lod = lod;
                    p.transferred += size;
                    p.stats.bytes += size;
                    pages -= std::min(pages, size_t(s.pages));
                }
            }
            if (detail.lod >= 0)
                p.refined += s.pages;
        }
        p.cpu += group.cpu;
    }
    p.cpu += p.vertices.capacity() * sizeof(grass::Vertex) + p.indices.capacity() * 4;
    p.peak = std::max(p.peak, p.stats.bytes + p.transferred);
}
SDL_Texture* GrassRenderer::draw(std::span<GrassObject> objects, const GrassView& view, bool front,
                                 SDL_Texture* layer) {
    auto& p = *impl;
    if (!view.enabled) {
        record(nullptr, nullptr, objects, view, front, 1);
        return layer;
    }
    auto* texture = p.resize(view.width, view.height, front, layer);
    auto* cmd = SDL_AcquireGPUCommandBuffer(p.gpu);
    requireGpu(cmd, "Record Grass Patch");
    SDL_GPUColorTargetInfo target{};
    target.texture = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
        SDL_GetTextureProperties(texture), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    target.load_op = layer ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = p.depth.get();
    depth.clear_depth = 1;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, &depth);
    record(cmd, pass, objects, view, front, 1);
    SDL_EndGPURenderPass(pass);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit grass");
    return texture;
}
void GrassRenderer::record(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<GrassObject> objects,
                           const GrassView& view, bool front, float light, const GrassLight& sun) {
    auto& p = *impl;
    if (!front) {
        p.stats = {p.stats.bytes};
        p.stats.uploads = p.transferred;
        p.stats.cpuBytes = p.cpu;
        p.stats.rebuilt = p.rebuilt;
        p.rebuilt = 0;
        p.stats.atlasChanges = p.changes;
        p.changes = 0;
        p.stats.coldBytes = p.cold;
        p.stats.resident = p.resident;
        p.stats.refined = p.refined;
        for (auto& [key, r] : p.staged)
            p.stats.pendingBytes += r.bytes;
        p.peak = std::max(p.peak, p.stats.bytes + p.stats.pendingBytes + p.transferred);
        p.stats.peak = p.peak;
        p.stats.queued = p.waiting;
        p.transferred = 0;
    }
    if (!view.enabled) {
        return;
    }
    SDL_BindGPUGraphicsPipeline(pass, view.overdraw ? p.overdraw.get()
                                      : view.wire   ? p.wire.get()
                                                    : p.solid.get());
    SDL_GPUTextureSamplerBinding ground{p.ground.get(), p.sample.get()};
    SDL_BindGPUFragmentSamplers(pass, 1, &ground, 1);
    SDL_GPUTextureSamplerBinding shadows[] = {
        {sun.sun ? sun.sun : p.ground.get(), sun.nearest ? sun.nearest : p.sample.get()},
        {sun.depth ? sun.depth : p.ground.get(), sun.nearest ? sun.nearest : p.sample.get()}};
    SDL_BindGPUFragmentSamplers(pass, 2, shadows, 2);
    SDL_BindGPUVertexSamplers(pass, 0, shadows, 2);
    struct Placement {
        Vec camera, wind, owner;
        decltype(view.motion.trail) trail;
        Vec response{}, lattice{}, size{}, depth{}, linked{};
    };
    static_assert(sizeof(GrassContact) == sizeof(Vec));
    Placement placement{{float(view.x), float(view.y), 0, 0}, {}, {}, view.motion.trail};
    int actors = GrassMotion::actors;
    while (actors &&
           std::ranges::none_of(placement.trail[actors - 1], [](auto sample) { return sample.radius > 0; })) {
        --actors;
    }
    double hw = .5 * view.width / view.scale, hh = .5 * view.height / view.scale;
    for (size_t i = 0; i < objects.size(); ++i) {
        auto& object = objects[i];
        auto& patch = object.patch;
        auto& group = p.groups[i];
        auto& s = patch.style;
        double x = view.x - object.x, y = view.y - object.y;
        if (patch.slices.empty() || x + hw < patch.slices.begin()->second.left ||
            x - hw > patch.slices.rbegin()->second.right) {
            continue;
        }
        double height = patch.bed.region ? patch.bed.region->height : s.height;
        object.lod = view.forced < 0 ? sokrat::grassLod(view.scale * height, object.lod,
                                                        view.mobile || s.profile.has_value())
                                     : view.forced;
        int lod = view.strips ? object.lod : 3;
        p.stats.lod = lod;
        placement.camera = {float(view.x), float(view.y), float(1 / hw), float(1 / hh)};
        auto* m = s.profile ? &*s.profile : nullptr;
        auto* region = patch.bed.region ? &*patch.bed.region : nullptr;
        bool turf = !m || m->enabled[grass::Short];
        bool carpet = !m || m->enabled[grass::Ground];
        bool material = m && m->enabled[grass::Material];
        placement.wind = {view.wind && (!m || m->enabled[grass::Wind]) ? float(s.windAmplitude) : 0,
                          float(s.wavelength), float(s.frequency * view.seconds),
                          float(view.motion.fraction)};
        placement.owner = {float(object.x), float(object.y), float(patch.surface.halfSpan), float(actors)};
        bool requested = region && region->receive && view.receive;
        bool receive = requested && sun.sun && sun.depth && sun.lattice[3] > 0;
        p.stats.shadowFallback |= requested && !receive;
        placement.response = {float(m != nullptr),
                              region && (!view.interaction || !region->interaction) ? 0.f
                              : m                                                   ? float(m->contact)
                                                                                    : 1.f,
                              receive && view.vertexShadow ? 1.f : 0.f, 0};
        std::copy_n(sun.lattice.begin(), 4, placement.lattice.begin());
        std::copy_n(sun.lattice.begin() + 4, 4, placement.size.begin());
        placement.depth = {sun.front, sun.range, sun.direct, receive ? view.vertexShadow ? 2.f : 1.f : 0.f};
        for (int j = 0; j < actors; ++j) {
            auto id = view.motion.supports[j];
            placement.linked[j] = !m || !id || id == i + 1 ? 1.f : 0.f;
        }
        if (!front)
            for (int j = 0; j < actors; ++j)
                if (placement.linked[j] && view.motion.trail[j][0].radius > 0 && placement.response[1] > 0)
                    ++p.stats.contacts;
        const auto palette = patch.palette.value_or(grass::Palette{});
        Vec profile[] = {color(s.mossColor, s.baseStrength),
                         color(s.rootColor, s.alphaCutoff),
                         color(s.midColor, s.edgeThinning),
                         color(s.tipColor, region ? region->colorVariation : s.tintVariation),
                         {view.distance ? 2.f : float(view.mask), float(view.seams), float(view.depth),
                          view.overdraw ? 2.f : float(view.wire)},
                         {light, float(s.humus), float(s.contactShadow), float(s.detailContrast)},
                         color(s.soilColor, s.turfMix),
                         {turf ? float(s.lowGrowth) : 0.f, float(s.soilExposure), float(s.groundFade),
                          float(s.edgeBreakup)},
                         {float(s.tileSize), float(s.seed % 1021) / 1021.f, float(s.seed % 997) / 997.f,
                          float(patch.surface.line.back().arc)},
                         {float(!patch.meadow.zones.empty()), float(m != nullptr),
                          region && turf ? float(region->shortGrass) : 0.f, float(carpet)},
                         color(m ? m->shadow : 0, material ? 1 : 0),
                         color(m ? m->sun : 0, 0),
                         placement.lattice,
                         placement.size,
                         placement.depth,
                         color(region ? region->tint : 0, region ? region->strength : 0),
                         {region ? float(region->softness) : 0.f, 0, 0, 0},
                         color(palette.root, palette.strength),
                         color(palette.middle, palette.variation),
                         color(palette.tip, palette.tipStart),
                         {float(1 / group.meanLight), 0, 0, 0}};
        SDL_PushGPUVertexUniformData(cmd, 0, &placement, sizeof(placement));
        SDL_PushGPUFragmentUniformData(cmd, 0, profile, sizeof(profile));
        double pad = m ? 3. : 1.;
        int lo = int(patch.surface.arcAt(x - hw - pad) / 8), hi = int(patch.surface.arcAt(x + hw + pad) / 8);
        // The building pass already ended. Its depth was cleared before these draws.
        const sokrat::GrassVisibility visibility{};
        bool nearActor = false;
        for (int j = 0; j < actors; ++j)
            nearActor |= placement.linked[j] > 0;
        if (view.economical && m && !nearActor && view.forced < 0)
            lod = std::max(lod, 2);
        for (auto it = patch.slices.lower_bound(lo); it != patch.slices.end() && it->first <= hi; ++it) {
            auto& slice = it->second;
            if (!visibility.visible({slice.left, slice.right, slice.top, slice.bottom},
                                    {x - hw, x + hw, y - hh, y + hh}, view.scale, front ? 0. : .475)) {
                continue;
            }
            auto& r = group.pages.at(it->first);
            auto& detail = r.detail;
            int selected = lod;
            if (p.stream && m && lod < 2 && detail.lod != lod) {
                selected = 2;
                if (!front)
                    p.stats.fallback += slice.pages;
            }
            if (!front) {
                p.stats.pages += slice.pages;
                p.stats.levels[selected] += slice.pages;
                if (selected >= 2)
                    p.stats.coarse += slice.pages;
            }
            SDL_GPUBufferBinding vb{r.vertices.get(), 0}, ib{r.indices.get(), 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            auto issue = [&](Range range, SDL_GPUTexture* image) {
                if (!range.count) {
                    return;
                }
                SDL_GPUTextureSamplerBinding binding{image, p.sample.get()};
                SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
                SDL_DrawGPUIndexedPrimitives(pass, range.count, 1, range.start, 0, 0);
                ++p.stats.draws;
                p.stats.triangles += range.count / 3;
            };
            if (!front && view.base && (carpet || turf)) {
                issue(r.base, r.mask.get());
                p.stats.baseTriangles += r.base.count / 3;
            }
            if (lod < 3) {
                if (selected == detail.lod) {
                    if (detail.rows[front].count) {
                        SDL_GPUBufferBinding dv{detail.vertices.get(), 0}, di{detail.indices.get(), 0};
                        SDL_BindGPUVertexBuffers(pass, 0, &dv, 1);
                        SDL_BindGPUIndexBuffer(pass, &di, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                        issue(detail.rows[front], group.atlas.get());
                    }
                } else
                    issue(r.strips[selected][front], group.atlas.get());
                auto& mesh = slice.strips[selected][front];
                p.stats.spans += mesh.spans;
                p.stats.omitted += mesh.omitted;
                p.stats.accents += mesh.accents;
            }
        }
    }
}
} // namespace prkos::paint
