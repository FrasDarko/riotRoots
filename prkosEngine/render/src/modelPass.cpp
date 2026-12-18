#include "modelPass.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>

namespace prkos::paint {
namespace {
// prkos::model::Vertex as it is uploaded (model.vert).
const std::array<SDL_GPUVertexAttribute, 6> attributes{{
    {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(model::Vertex, position)},
    {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(model::Vertex, normal)},
    {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(model::Vertex, tangent)},
    {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(model::Vertex, uv)},
    {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(model::Vertex, joints)},
    {5, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(model::Vertex, weights)},
}};
const SDL_GPUVertexBufferDescription vertexBuffer{0, sizeof(model::Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX,
                                                  0};

// glTF triangles wind counter-clockwise seen from outside. The level's axes (x right, y down, z away) are
// right-handed as the model's are, and the target's y runs up, so a face turned to the viewer winds
// counter-clockwise on the target too.
// How a pipeline uses the stencil: not at all, marking the texels where a model is nearest in the shadow
// lattice (stencil bit 2), or drawing only there.
enum class Marks { None, Set, Within };
Pipeline modelPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                       const SDL_GPUColorTargetDescription& target, SDL_GPUTextureFormat depthStencil,
                       SDL_GPUCullMode cull, SDL_GPUCompareOp compare, bool writeDepth,
                       Marks marks = Marks::None) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.vertex_input_state = {&vertexBuffer, 1, attributes.data(), Uint32(attributes.size())};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.cull_mode = cull;
    info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = depthStencil;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = writeDepth;
    info.depth_stencil_state.compare_op = compare;
    if (marks != Marks::None) {
        auto& ds = info.depth_stencil_state;
        ds.enable_stencil_test = true;
        ds.compare_mask = 2;
        ds.write_mask = marks == Marks::Set ? 2 : 0;
        ds.front_stencil_state = {SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_REPLACE, SDL_GPU_STENCILOP_KEEP,
                                  marks == Marks::Set ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_EQUAL};
        ds.back_stencil_state = ds.front_stencil_state;
    }
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create model pipeline");
    return result;
}
Texture texel(SDL_GPUDevice* device, std::vector<Uint8> rgba, bool srgb) {
    size_t bytes = 0;
    return uploadTexture(device, rgba, 1, 1, srgb, bytes, 0, false);
}
float length3(float x, float y, float z) {
    return std::sqrt(x * x + y * y + z * z);
}
} // namespace

ModelPass::ModelPass(SDL_GPUDevice* dev, const std::filesystem::path& shaders,
                     SDL_GPUTextureFormat depthStencil)
    : device(dev) {
    const auto vertex = loadShader(dev, shaders / "model.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 2);
    const auto fragment = loadShader(dev, shaders / "model.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 9, 2);
    const auto depthFragment =
        loadShader(dev, shaders / "modelDepth.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    // The lattice keeps the nearest depth: both sides of every triangle, so that an open mesh casts too.
    // Where a model is nearest it is marked, and its back faces' depth kept there: the farthest of them.
    SDL_GPUColorTargetDescription lattice{};
    lattice.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
    SDL_GPUColorTargetDescription behind{};
    behind.format = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
    back = modelPipeline(dev, vertex.get(), depthFragment.get(), behind, depthStencil, SDL_GPU_CULLMODE_FRONT,
                         SDL_GPU_COMPAREOP_GREATER, true, Marks::Within);
    depth = modelPipeline(dev, vertex.get(), depthFragment.get(), lattice, depthStencil,
                          SDL_GPU_CULLMODE_NONE, SDL_GPU_COMPAREOP_LESS, true, Marks::Set);
    const auto paint = paintTarget(false);
    for (size_t k = 0; k < colour.size(); ++k) {
        const bool twoSided = k & 1, blended = k & 2;
        colour[k] = modelPipeline(dev, vertex.get(), fragment.get(), paint, depthStencil,
                                  twoSided ? SDL_GPU_CULLMODE_NONE : SDL_GPU_CULLMODE_BACK,
                                  SDL_GPU_COMPAREOP_LESS_OR_EQUAL, !blended);
    }
    SDL_GPUSamplerCreateInfo settings{};
    settings.min_filter = settings.mag_filter = SDL_GPU_FILTER_LINEAR;
    settings.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    settings.max_lod = 32;
    settings.address_mode_u = settings.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    sampler = {SDL_CreateGPUSampler(dev, &settings), {dev}};
    requireGpu(bool(sampler), "Create model sampler");
    white = texel(dev, {255, 255, 255, 255}, true);
    whiteLinear = texel(dev, {255, 255, 255, 255}, false);
    flatNormal = texel(dev, {128, 128, 255, 255}, false);
}

ModelHandle ModelPass::upload(const model::Model& m) {
    const std::string name = "Model '" + m.name + "'";
    const auto refuse = [&](const std::string& what) { throw std::runtime_error(name + ": " + what); };
    if (m.joints.empty() || m.joints.size() > maxModelJoints) {
        refuse("has " + std::to_string(m.joints.size()) + " joints; the renderer draws models with 1 to " +
               std::to_string(maxModelJoints));
    }
    if (m.vertices.empty() || m.indices.empty() || m.indices.size() % 3 != 0) {
        refuse("has no triangles");
    }
    for (const auto index : m.indices) {
        if (index >= m.vertices.size()) {
            refuse("index " + std::to_string(index) + " is beyond its " + std::to_string(m.vertices.size()) +
                   " vertices");
        }
    }
    GpuModel g;
    g.joints = m.joints.size();
    // the box around the vertices each joint moves, then the sphere round its centre (reach)
    constexpr double inf = std::numeric_limits<double>::infinity();
    std::vector<std::array<double, 6>> boxes(g.joints, {inf, inf, inf, -inf, -inf, -inf});
    const auto moved = [](const model::Vertex& v, size_t k) { return v.weights[k] > 0; };
    for (const auto& v : m.vertices) {
        for (size_t k = 0; k < 4; ++k) {
            if (v.joints[k] >= m.joints.size()) {
                refuse("a vertex follows joint " + std::to_string(v.joints[k]) + " of " +
                       std::to_string(m.joints.size()));
            }
            if (moved(v, k)) {
                auto& box = boxes[v.joints[k]];
                for (size_t i = 0; i < 3; ++i) {
                    box[i] = std::min(box[i], double(v.position[i]));
                    box[i + 3] = std::max(box[i + 3], double(v.position[i]));
                }
            }
        }
    }
    g.spheres.resize(g.joints);
    for (size_t j = 0; j < g.joints; ++j) {
        const auto& box = boxes[j];
        g.spheres[j].centre = {(box[0] + box[3]) / 2, (box[1] + box[4]) / 2, (box[2] + box[5]) / 2};
    }
    for (const auto& v : m.vertices) {
        for (size_t k = 0; k < 4; ++k) {
            if (moved(v, k)) {
                auto& [centre, radius] = g.spheres[v.joints[k]];
                radius = std::max(radius, std::hypot(v.position[0] - centre[0], v.position[1] - centre[1],
                                                     v.position[2] - centre[2]));
            }
        }
    }

    // Each image once per way it is sampled: colour (base colour, emission) as sRGB, data linear.
    std::map<std::pair<int, bool>, SDL_GPUTexture*> decoded;
    const auto image = [&](int index, bool srgb, SDL_GPUTexture* fallback) -> SDL_GPUTexture* {
        if (index < 0) {
            return fallback;
        }
        if (size_t(index) >= m.images.size()) {
            refuse("a material uses image " + std::to_string(index) + " of " +
                   std::to_string(m.images.size()));
        }
        const auto key = std::pair{index, srgb};
        if (const auto it = decoded.find(key); it != decoded.end()) {
            return it->second;
        }
        const model::Image& source = m.images[size_t(index)];
        std::vector<Uint8> rgba;
        Uint32 w = 0, h = 0;
        if (!decodePng(source.encoded, rgba, w, h)) {
            refuse("image '" + source.name +
                   "' cannot be decoded (the renderer reads PNG): " + SDL_GetError());
        }
        g.textures.push_back(uploadTexture(device, rgba, w, h, srgb, g.textureBytes));
        return decoded[key] = g.textures.back().get();
    };
    // A part without a material is plain grey (prkos::model::Part).
    g.surfaces.resize(m.materials.size() + 1);
    for (size_t i = 0; i <= m.materials.size(); ++i) {
        model::Material grey;
        grey.baseColour = {.5f, .5f, .5f, 1};
        grey.metallic = 0;
        const model::Material& material = i < m.materials.size() ? m.materials[i] : grey;
        Surface& s = g.surfaces[i];
        s.maps = {image(material.baseColourImage, true, white.get()),
                  image(material.normalImage, false, flatNormal.get()),
                  image(material.metallicRoughnessImage, false, whiteLinear.get()),
                  image(material.occlusionImage, false, whiteLinear.get()),
                  image(material.emissiveImage, true, white.get())};
        const bool masked = material.alphaMode == model::AlphaMode::Mask;
        s.blended = material.alphaMode == model::AlphaMode::Blend;
        s.twoSided = material.doubleSided;
        const auto& c = material.baseColour;
        const auto& e = material.emissive;
        s.constants = {c[0],
                       c[1],
                       c[2],
                       c[3],
                       0,
                       0,
                       0,
                       0,
                       e[0],
                       e[1],
                       e[2],
                       0,
                       material.roughness,
                       material.metallic,
                       material.normalScale,
                       material.occlusionStrength,
                       masked || s.blended ? 1.f : 0.f,
                       masked ? material.alphaCutoff : 0.f,
                       0,
                       0};
    }
    for (const auto& part : m.parts) {
        if (size_t(part.firstIndex) + part.indexCount > m.indices.size() ||
            part.material >= int(m.materials.size())) {
            refuse("part '" + part.name + "' lies beyond its triangles or materials");
        }
        if (part.indexCount > 0) {
            g.parts.push_back(
                {part.firstIndex, part.indexCount,
                 part.material < 0 ? std::uint32_t(m.materials.size()) : std::uint32_t(part.material)});
        }
    }
    if (m.parts.empty()) {
        g.parts.push_back({0, std::uint32_t(m.indices.size()), std::uint32_t(m.materials.size())});
    }
    g.vertices = uploadBuffer(device, std::as_bytes(std::span(m.vertices)), SDL_GPU_BUFFERUSAGE_VERTEX);
    g.indices = uploadBuffer(device, std::as_bytes(std::span(m.indices)), SDL_GPU_BUFFERUSAGE_INDEX);
    g.meshBytes = m.vertices.size() * sizeof(model::Vertex) + m.indices.size() * sizeof(std::uint32_t);
    const ModelHandle handle{nextId++};
    models.emplace(handle.id, std::move(g));
    return handle;
}

void ModelPass::release(ModelHandle handle) {
    models.erase(handle.id);
}

const ModelPass::GpuModel* ModelPass::find(const ModelInstance& instance) const {
    const auto it = models.find(instance.model.id);
    return it == models.end() || instance.palette.size() < it->second.joints ? nullptr : &it->second;
}

std::optional<ModelPass::Reach> ModelPass::reach(const ModelInstance& instance, double rise) const {
    const GpuModel* g = find(instance);
    if (!g) {
        return std::nullopt;
    }
    // A vertex is moved by its joints' matrices, blended by weights that add up to 1: it lies within the box
    // around the images of the spheres round the vertices each joint moves. Along an axis a matrix stretches
    // a sphere by the length of its row there.
    constexpr double inf = std::numeric_limits<double>::infinity();
    std::array<double, 3> lo{inf, inf, inf}, hi{-inf, -inf, -inf};
    const auto palette = instance.palette.first(g->joints);
    for (size_t j = 0; j < g->joints; ++j) {
        const auto& [c, radius] = g->spheres[j];
        if (radius < 0) {
            continue;
        }
        const auto& m = palette[j];
        for (size_t i = 0; i < 3; ++i) {
            const float* row = &m[4 * i];
            const double centre = row[0] * c[0] + row[1] * c[1] + row[2] * c[2] + row[3];
            const double extent = radius * length3(row[0], row[1], row[2]);
            lo[i] = std::min(lo[i], centre - extent);
            hi[i] = std::max(hi[i], centre + extent);
        }
    }
    const auto [x, y] = instance.origin;
    const double d = instance.depthM;
    // drawn rise x its depth higher (model.vert)
    const double nearer = rise * (d + lo[2]), farther = rise * (d + hi[2]);
    return Reach{
        {x + lo[0], x + hi[0], y + lo[1] - std::max(nearer, farther), y + hi[1] - std::min(nearer, farther)},
        d + lo[2],
        d + hi[2]};
}

void ModelPass::place(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const ModelInstance& instance,
                      const GpuModel& g, const ModelFrame& frame) const {
    const std::array<float, 12> placement{float(instance.origin.x - frame.centre.x),
                                          float(instance.origin.y - frame.centre.y),
                                          float(frame.scale[0]),
                                          float(frame.scale[1]),
                                          float(frame.planeZ),
                                          float(frame.unitsPerMetre),
                                          float(frame.zLo),
                                          float(1 / frame.zSpan),
                                          float(frame.rise),
                                          float(instance.depthM),
                                          0,
                                          0};
    SDL_PushGPUVertexUniformData(cmd, 0, placement.data(), sizeof(placement));
    SDL_PushGPUVertexUniformData(cmd, 1, instance.palette.data(),
                                 Uint32(g.joints * sizeof(model::JointMatrix)));
    const SDL_GPUBufferBinding vertices{g.vertices.get(), 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
    const SDL_GPUBufferBinding indices{g.indices.get(), 0};
    SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
}

void ModelPass::drawDepth(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                          std::span<const ModelInstance* const> instances, const ModelFrame& frame,
                          bool backFaces, RenderStats& stats) const {
    SDL_BindGPUGraphicsPipeline(pass, (backFaces ? back : depth).get());
    for (const ModelInstance* instance : instances) {
        const GpuModel* g = find(*instance);
        if (!g) {
            continue;
        }
        place(cmd, pass, *instance, *g, frame);
        for (const Part& part : g->parts) {
            if (!g->surfaces[part.surface].blended) {
                SDL_DrawGPUIndexedPrimitives(pass, part.indexCount, 1, part.firstIndex, 0, 0);
                ++stats.draws;
            }
        }
    }
}

void ModelPass::drawColour(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                           std::span<const ModelInstance* const> instances, const ModelFrame& frame,
                           const std::array<float, 56>& sun, const std::array<float, 4>& lightMode,
                           const ModelLightMaps& light, RenderStats& stats) const {
    SDL_PushGPUFragmentUniformData(cmd, 1, sun.data(), sizeof(sun));
    const SDL_GPUGraphicsPipeline* bound = nullptr;
    for (const bool blendedPass : {false, true}) {
        for (const ModelInstance* instance : instances) {
            const GpuModel* g = find(*instance);
            if (!g) {
                continue;
            }
            bool placed = false;
            for (const Part& part : g->parts) {
                const Surface& s = g->surfaces[part.surface];
                if (s.blended != blendedPass) {
                    continue;
                }
                const auto& pipeline = colour[(s.twoSided ? 1 : 0) + (s.blended ? 2 : 0)];
                if (pipeline.get() != bound) {
                    SDL_BindGPUGraphicsPipeline(pass, pipeline.get());
                    SDL_BindGPUFragmentSamplers(pass, 5, light.data(), Uint32(light.size()));
                    bound = pipeline.get();
                }
                if (!placed) {
                    place(cmd, pass, *instance, *g, frame);
                    placed = true;
                    stats.models += !blendedPass;
                }
                std::array<SDL_GPUTextureSamplerBinding, 5> maps{};
                for (size_t k = 0; k < maps.size(); ++k) {
                    maps[k] = {s.maps[k], sampler.get()};
                }
                SDL_BindGPUFragmentSamplers(pass, 0, maps.data(), Uint32(maps.size()));
                std::array<float, 20> constants = s.constants;
                for (size_t c = 0; c < 4; ++c) {
                    constants[c] *= instance->tint[c];
                    constants[4 + c] = lightMode[c];
                }
                SDL_PushGPUFragmentUniformData(cmd, 0, constants.data(), sizeof(constants));
                SDL_DrawGPUIndexedPrimitives(pass, part.indexCount, 1, part.firstIndex, 0, 0);
                ++stats.draws;
                stats.vertices += part.indexCount;
            }
        }
    }
}

size_t ModelPass::textureBytes() const {
    size_t bytes = 0;
    for (const auto& [id, g] : models) {
        bytes += g.textureBytes;
    }
    return bytes;
}

size_t ModelPass::meshBytes() const {
    size_t bytes = 0;
    for (const auto& [id, g] : models) {
        bytes += g.meshBytes;
    }
    return bytes;
}
} // namespace prkos::paint
