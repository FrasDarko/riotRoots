#include "prkos/render/field.hpp"
#include "gpuResources.hpp"
#include <algorithm>
#include <stdexcept>

namespace prkos::paint {
namespace {
namespace veg = vegetation;
using Float4 = std::array<float, 4>;
struct Placement {
    Float4 camera, clock, style;
    std::array<Float4, 4> contacts, segments;
    Float4 limits;
};
static_assert(sizeof(Placement) == 192);
enum Material { Soil, Blade, Tuft, Strip, Flower, Moss, Coverage };
struct Prototype {
    Placement pose{};
    Buffer detailed, reduced;
    Uint32 nearCount{}, farCount{};
};
Pipeline makePipeline(SDL_GPUDevice* device, const std::filesystem::path& path, Material material) {
    bool section = material == Strip, flower = material == Flower;
    auto vertex = loadShader(device,
                             path / (section  ? "fieldSection.vert.spv"
                                     : flower ? "fieldFlower.vert.spv"
                                              : "field.vert.spv"),
                             SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    auto fragment = loadShader(device, path / "field.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0);
    using veg::Vertex;
    static_assert(sizeof(veg::BloomBand) == 32 && sizeof(veg::Root) == 32 &&
                  sizeof(veg::SectionVertex) == 44);
    SDL_GPUVertexBufferDescription layouts[] = {
        {0, section ? 44u : 32u, section ? SDL_GPU_VERTEXINPUTRATE_VERTEX : SDL_GPU_VERTEXINPUTRATE_INSTANCE,
         0},
        {1, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}};
    SDL_GPUVertexAttribute fields[] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16},
        {2, section ? 0u : 1u,
         section ? SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3 : SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
         section ? 32u : 0u},
        {3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, start)},
        {4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vertex, colour)},
        {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vertex, normal)},
        {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, uv)}};
    auto target = paintTarget(false);
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex.get();
    info.fragment_shader = fragment.get();
    info.vertex_input_state = {layouts, flower ? 2u : 1u, fields, flower ? 7u : section ? 3u : 2u};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    Pipeline out{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(out), "Create vegetation pipeline");
    return out;
}
// Static ranges are contiguous across cell boundaries. Coalesce before issuing an instanced draw.
template <class Read, class Issue>
void batches(const std::vector<const veg::Patch*>& patches, double front, Read read, Issue issue) {
    veg::Range range;
    for (auto* patch : patches) {
        if (front <= patch->activation) {
            continue;
        }
        auto next = read(*patch);
        if (!next.count) {
            continue;
        }
        if (range.count && range.first + range.count == next.first) {
            range.count += next.count;
        } else {
            if (range.count) {
                issue(range);
            }
            range = next;
        }
    }
    if (range.count) {
        issue(range);
    }
}
} // namespace
struct FieldRenderer::Impl {
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    Pipeline grass, sections, flowers;
    Buffer roots, vertices, indices, bands;
    Texture moss;
    Sampler sampler;
    std::vector<Prototype> models;
    struct Target {
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
        SDL_GPUTexture* gpu{};
    };
    Target ground, rear;
    const veg::Field* source{};
    FieldStats stats;
    Impl(SDL_GPUDevice* gpu, SDL_Renderer* compositor, const std::filesystem::path& assets)
        : device(gpu), renderer(compositor), grass(makePipeline(device, assets / "shaders", Blade)),
          sections(makePipeline(device, assets / "shaders", Strip)),
          flowers(makePipeline(device, assets / "shaders", Flower)) {
        SDL_GPUSamplerCreateInfo sample{};
        sample.min_filter = sample.mag_filter = SDL_GPU_FILTER_LINEAR;
        sample.address_mode_u = sample.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler = {SDL_CreateGPUSampler(device, &sample), {device}};
        requireGpu(bool(sampler), "Create moss sampler");
    }
    void resize(Target& layer, int width, int height) {
        auto& [texture, target] = layer;
        if (texture && texture->w == width && texture->h == height) {
            return;
        }
        texture.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));
        requireGpu(bool(texture), "Create field texture");
        target = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
            SDL_GetTextureProperties(texture.get()), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        requireGpu(target != nullptr, "Borrow field target");
        requireGpu(SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED),
                   "Set field blend");
    }
};
FieldRenderer::FieldRenderer(SDL_GPUDevice* device, SDL_Renderer* renderer,
                             const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(device, renderer, assets)) {}
FieldRenderer::~FieldRenderer() = default;
const FieldStats& FieldRenderer::stats() const {
    return impl->stats;
}
void FieldRenderer::upload(const veg::Library& library, const veg::Field& field) {
    auto& p = *impl;
    if (library.flowers.size() != field.flowerHeights.size()) {
        throw std::invalid_argument("Field library mismatch");
    }
    p.source = nullptr;
    p.rear = {};
    p.stats = {};
    auto buffer = [&](const auto& data, SDL_GPUBufferUsageFlags usage = SDL_GPU_BUFFERUSAGE_VERTEX) {
        if (data.empty()) {
            return Buffer{};
        }
        auto bytes = std::as_bytes(std::span(data));
        p.stats.staticBytes += bytes.size();
        return uploadBuffer(p.device, bytes, usage);
    };
    p.roots = buffer(field.roots);
    p.bands = buffer(field.bands);
    p.vertices = buffer(field.sections);
    p.indices = buffer(field.indices, SDL_GPU_BUFFERUSAGE_INDEX);
    p.moss = uploadPixels(p.device, field.moss.data(), field.atlasSide, field.atlasSide,
                          SDL_GPU_TEXTUREFORMAT_R8_UNORM, 1, p.stats.staticBytes);
    p.models.clear();
    for (const auto& model : library.flowers) {
        auto& m = p.models.emplace_back();
        m.detailed = buffer(model.near);
        m.reduced = buffer(model.far);
        m.nearCount = Uint32(model.near.size());
        m.farCount = Uint32(model.far.size());
        const auto& f = model.form;
        for (int i = 0; i < 4; ++i) {
            auto d = f.axis[i + 1] - f.axis[i];
            m.pose.segments[i] = {float(d.x), float(d.y), float(f.arc[i]), float(f.arc[i + 1] - f.arc[i])};
        }
        m.pose.limits = {float(f.left), float(f.right)};
    }
    p.source = &field;
}
SDL_Texture* FieldRenderer::draw(const veg::Field& field, veg::View& view) {
    return drawSelected(field, view, veg::select(field, view), {});
}
SDL_Texture* FieldRenderer::drawSelected(const veg::Field& field, const veg::View& view,
                                         const veg::Visible& visible, std::span<const std::uint32_t> models,
                                         veg::Plane targetPlane) {
    auto& p = *impl;
    if (p.source != &field) {
        throw std::logic_error("Upload this vegetation field before drawing it");
    }
    p.stats = {visible.visited, visible.sources, 0, 0, p.stats.staticBytes};
    auto& layer = targetPlane == veg::Plane::Back ? p.rear : p.ground;
    p.resize(layer, view.width, view.height);
    auto* cmd = SDL_AcquireGPUCommandBuffer(p.device);
    requireGpu(cmd != nullptr, "Record field");
    SDL_GPUColorTargetInfo target{};
    target.texture = layer.gpu;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
    SDL_GPUTextureSamplerBinding mask{p.moss.get(), p.sampler.get()};
    for (int i = 0; i < 3; ++i) {
        auto plane = veg::Plane(i);
        auto& patches = visible.patches[i];
        if (patches.empty()) {
            continue;
        }
        auto proj = veg::project(view, plane);
        auto frame = view.frame;
        Placement data{};
        data.camera = {float(proj.centre.x), float(proj.centre.y), float(2 * proj.scale / view.width),
                       float(2 * proj.scale / view.height)};
        data.clock = {float(frame.seconds), float(frame.growth), float(frame.wind), float(field.flexibility)};
        // Rows on one walk share its projection and lighting. The moss pass spans both rows.
        data.style = {view.walkSpan > 0 ? 1.f : float(i), 0,
                      view.walkSpan > 0 ? -float(view.walkSpan) : float(view.moss), float(field.atlasSide)};
        for (size_t j = 0; j < view.contacts.size(); ++j) {
            auto c = view.contacts[j];
            if (c.plane == plane) {
                data.contacts[j] = {float(c.position.x), float(c.position.y), float(c.radius),
                                    float(c.strength)};
            }
        }
        auto draw = [&](Material material, veg::Range range, Uint32 count = 0,
                        SDL_GPUBuffer* model = nullptr) {
            bool indexed = material == Soil || material == Strip || material == Moss;
            data.style[1] = float(material);
            SDL_BindGPUGraphicsPipeline(pass, indexed ? p.sections.get()
                                              : model ? p.flowers.get()
                                                      : p.grass.get());
            SDL_BindGPUFragmentSamplers(pass, 0, &mask, 1);
            SDL_PushGPUVertexUniformData(cmd, 0, &data, sizeof(data));
            SDL_GPUBufferBinding vertex[] = {{indexed                ? p.vertices.get()
                                              : material == Coverage ? p.bands.get()
                                                                     : p.roots.get(),
                                              indexed ? 0u : Uint32(range.first * sizeof(veg::Root))},
                                             {model, 0}};
            SDL_BindGPUVertexBuffers(pass, 0, vertex, model ? 2 : 1);
            if (indexed) {
                SDL_GPUBufferBinding index{p.indices.get(), 0};
                SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                SDL_DrawGPUIndexedPrimitives(pass, range.count, 1, range.first, 0, 0);
            } else {
                SDL_DrawGPUPrimitives(pass, count, range.count, 0, 0);
            }
            ++p.stats.draws;
            p.stats.uniformBytes += sizeof(data);
            p.stats.triangles += range.count * (indexed ? 1 : count) / 3;
        };
        if (view.soil) {
            batches(patches, 2., [](auto& q) { return q.soil; }, [&](auto r) { draw(Soil, r); });
        }
        if (!view.soil && view.mossOverlay && view.moss &&
            (view.walkSpan == 0 || plane == veg::Plane::Back)) {
            batches(patches, frame.growth, [](auto& q) { return q.soil; }, [&](auto r) { draw(Moss, r); });
        }
        if (view.flowers && view.coverage[i]) {
            data.limits = {float(1 / proj.scale), float(field.grassHeight)};
            batches(
                patches, frame.growth, [](auto& q) { return q.cover; },
                [&](auto r) { draw(Coverage, r, 6); });
        } else if (view.flowers) {
            for (size_t j = 0; j < p.models.size(); ++j) {
                auto& m = p.models[j];
                data.segments = m.pose.segments;
                data.limits = m.pose.limits;
                data.limits[2] = view.meadow ? float(1 / proj.scale) : 0;
                bool detail = view.detailed[i][j];
                batches(
                    patches, frame.growth, [&](auto& q) { return q.flowers[j]; },
                    [&](auto r) {
                        auto emit = [&](Uint32 end) {
                            if (end > r.first) {
                                draw(Flower, {r.first, end - r.first}, detail ? m.nearCount : m.farCount,
                                     detail ? m.detailed.get() : m.reduced.get());
                            }
                        };
                        const auto last = r.first + r.count;
                        if (!models.empty()) {
                            for (auto it = std::ranges::lower_bound(models, r.first);
                                 it != models.end() && *it < last; ++it) {
                                emit(*it);
                                r.first = *it + 1;
                            }
                        }
                        emit(last);
                    });
            }
        }
        if (!view.grassEnabled) {
            continue;
        }
        auto mode = view.grass == veg::Grass::Automatic ? view.previous[i] : view.grass;
        batches(
            patches, frame.growth,
            [&](auto& q) {
                return mode == veg::Grass::Strip ? q.grass : mode == veg::Grass::Blades ? q.blades : q.tufts;
            },
            [&](auto r) {
                if (mode == veg::Grass::Strip) {
                    draw(Strip, r);
                } else if (mode == veg::Grass::Blades) {
                    draw(Blade, r, 9);
                } else {
                    draw(Tuft, r, 30);
                }
            });
    }
    SDL_EndGPURenderPass(pass);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit vegetation");
    return layer.texture.get();
}
} // namespace prkos::paint
