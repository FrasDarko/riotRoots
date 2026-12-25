#include "modelPass.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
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
Pipeline modelPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                       const SDL_GPUColorTargetDescription& target, SDL_GPUTextureFormat depth,
                       SDL_GPUCullMode cull, SDL_GPUCompareOp compare, bool writeDepth) {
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
    info.target_info.depth_stencil_format = depth;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = writeDepth;
    info.depth_stencil_state.compare_op = compare;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create model pipeline");
    return result;
}
Texture texel(SDL_GPUDevice* device, std::vector<Uint8> rgba, bool srgb) {
    size_t bytes = 0;
    return uploadTexture(device, rgba, 1, 1, srgb, bytes, false);
}
float length3(float x, float y, float z) {
    return std::sqrt(x * x + y * y + z * z);
}
using Vec3 = std::array<double, 3>;
double dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
// A capsule around `points` (at least two): along the direction they spread most in (the covariance's
// leading eigenvector, by power iteration), as thick as their root mean square distance from that line, and
// as long as they reach along it less that thickness at each end (a sphere when they reach no further).
Capsule fitCapsule(std::span<const Vec3> points) {
    Vec3 mean{};
    for (const auto& p : points) {
        for (size_t i = 0; i < 3; ++i) {
            mean[i] += p[i] / double(points.size());
        }
    }
    std::array<Vec3, 3> spread{};
    for (const auto& p : points) {
        for (size_t i = 0; i < 3; ++i) {
            for (size_t k = 0; k < 3; ++k) {
                spread[i][k] += (p[i] - mean[i]) * (p[k] - mean[k]);
            }
        }
    }
    size_t widest = 0;
    for (size_t i = 1; i < 3; ++i) {
        widest = spread[i][i] > spread[widest][widest] ? i : widest;
    }
    Vec3 axis{};
    axis[widest] = 1;
    for (int k = 0; k < 32; ++k) {
        const Vec3 next{dot(spread[0], axis), dot(spread[1], axis), dot(spread[2], axis)};
        const double n = std::sqrt(dot(next, next));
        if (!(n > 0)) {
            break;
        }
        axis = {next[0] / n, next[1] / n, next[2] / n};
    }
    double lo = INFINITY, hi = -INFINITY, square = 0;
    for (const auto& p : points) {
        const Vec3 d{p[0] - mean[0], p[1] - mean[1], p[2] - mean[2]};
        const double along = dot(d, axis);
        lo = std::min(lo, along);
        hi = std::max(hi, along);
        square += std::max(0.0, dot(d, d) - along * along);
    }
    const double r = std::sqrt(square / double(points.size()));
    const double from = std::min(lo + r, (lo + hi) / 2), to = std::max(hi - r, (lo + hi) / 2);
    const auto at = [&](double s) {
        return Vec3{mean[0] + s * axis[0], mean[1] + s * axis[1], mean[2] + s * axis[2]};
    };
    return {at(from), at(to), r};
}
} // namespace

ModelPass::ModelPass(SDL_GPUDevice* dev, const std::filesystem::path& shaders, SDL_GPUTextureFormat depth)
    : device(dev) {
    const auto vertex = loadShader(dev, shaders / "model.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 1, 4);
    const auto fragment = loadShader(dev, shaders / "model.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 2, 1);
    const auto paint = paintTarget(false);
    for (size_t k = 0; k < colour.size(); ++k) {
        const bool twoSided = k & 1, blended = k & 2;
        colour[k] = modelPipeline(dev, vertex.get(), fragment.get(), paint, depth,
                                  twoSided ? SDL_GPU_CULLMODE_NONE : SDL_GPU_CULLMODE_BACK,
                                  SDL_GPU_COMPAREOP_LESS_OR_EQUAL, !blended);
    }
    const auto opaque =
        loadShader(dev, shaders / "modelOpaque.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 7, 2, 1);
    for (size_t k = 0; k < firstAtDepth.size(); ++k) {
        firstAtDepth[k] =
            modelPipeline(dev, vertex.get(), opaque.get(), paint, depth,
                          k ? SDL_GPU_CULLMODE_NONE : SDL_GPU_CULLMODE_BACK, SDL_GPU_COMPAREOP_LESS, true);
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

ModelHandle ModelPass::upload(const model::Model& m, std::span<const int> shadowJoints) {
    const std::string name = "Model '" + m.name + "'";
    const auto refuse = [&](const std::string& what) { throw std::runtime_error(name + ": " + what); };
    if (m.joints.empty() || m.joints.size() > maxModelJoints) {
        refuse("has " + std::to_string(m.joints.size()) + " joints; the renderer draws models with 1 to " +
               std::to_string(maxModelJoints));
    }
    if (!shadowJoints.empty() &&
        (shadowJoints.size() != m.joints.size() ||
         std::ranges::any_of(shadowJoints, [&](int j) { return j < -1 || j >= int(m.joints.size()); }))) {
        refuse("invalid shadow joint mapping");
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
    // Fit shadows in model space. Grouping by the skin's chosen joints leaves the mesh, its full
    // animated bounds and all palette transforms intact.
    std::vector<std::vector<Vec3>> most(g.joints);
    for (const auto& v : m.vertices) {
        size_t k = 0;
        for (size_t i = 1; i < 4; ++i) {
            k = v.weights[i] > v.weights[k] ? i : k;
        }
        if (moved(v, k)) {
            const int owner = shadowJoints.empty() ? int(v.joints[k]) : shadowJoints[v.joints[k]];
            if (owner >= 0) {
                most[std::size_t(owner)].push_back({v.position[0], v.position[1], v.position[2]});
            }
        }
    }
    double thickest = 0;
    for (size_t j = 0; j < g.joints; ++j) {
        if (most[j].size() >= 4) {
            g.bones.push_back({std::uint32_t(j), fitCapsule(most[j])});
            thickest = std::max(thickest, g.bones.back().capsule.radius);
        }
    }
    // those thinner than a sixth of the thickest (a figure's fingers) are too small to see in its shadow
    std::erase_if(g.bones, [&](const GpuModel::Bone& b) { return b.capsule.radius < thickest / 6; });
    const auto volume = [](const GpuModel::Bone& b) {
        const auto& [a, e, r] = b.capsule;
        return r * r * (std::hypot(e[0] - a[0], e[1] - a[1], e[2] - a[2]) + 4 * r / 3);
    };
    std::ranges::stable_sort(g.bones, [&](const auto& x, const auto& y) { return volume(x) > volume(y); });
    if (g.bones.size() > capsulesPerModel) {
        g.bones.resize(capsulesPerModel);
    }

    surfaces(m, g);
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

ModelHandle ModelPass::uploadMaps(const model::Model& m) {
    if (m.materials.size() != 1) {
        throw std::invalid_argument("Expected one shared material");
    }
    GpuModel g;
    surfaces(m, g);
    const ModelHandle handle{nextId++};
    models.emplace(handle.id, std::move(g));
    return handle;
}
void ModelPass::surfaces(const model::Model& m, GpuModel& g) {
    const auto refuse = [&](const std::string& what) {
        throw std::runtime_error("Model '" + m.name + "': " + what);
    };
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
        if (source.rgba8) {
            if (source.width <= 0 || source.height <= 0 || source.width > 16384 || source.height > 16384 ||
                source.encoded.size() != std::size_t(source.width) * source.height * 4) {
                refuse("Invalid procedural texture " + source.name);
            }
            w = Uint32(source.width);
            h = Uint32(source.height);
        } else if (!decodePng(source.encoded, rgba, w, h)) {
            refuse("image '" + source.name +
                   "' cannot be decoded (the renderer reads PNG): " + SDL_GetError());
        }
        g.textures.push_back(
            uploadTexture(device, source.rgba8 ? source.encoded : rgba, w, h, srgb, g.textureBytes));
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
        s.opaque = material.alphaMode == model::AlphaMode::Opaque;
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
}
void ModelPass::release(ModelHandle handle) {
    models.erase(handle.id);
}

const ModelPass::GpuModel* ModelPass::find(const ModelInstance& instance) const {
    const auto it = models.find(instance.model.id);
    return it == models.end() || !it->second.joints || instance.palette.size() < it->second.joints
               ? nullptr
               : &it->second;
}

std::optional<Bounds> ModelPass::reach(const ModelInstance& instance, double rise) const {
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
    return Bounds{x + lo[0], x + hi[0], y + lo[1] - std::max(nearer, farther),
                  y + hi[1] - std::min(nearer, farther)};
}

void ModelPass::capsules(const ModelInstance& instance, std::vector<Capsule>& out) const {
    const GpuModel* g = find(instance);
    if (!g) {
        return;
    }
    // a matrix moves the capsule's ends and stretches its radius by at most its rows' longest length
    const Vec3 origin{instance.origin.x, instance.origin.y, instance.depthM};
    for (const auto& [joint, c] : g->bones) {
        const auto& m = instance.palette[joint];
        const auto moved = [&](const Vec3& p) {
            Vec3 q{};
            for (size_t i = 0; i < 3; ++i) {
                const float* row = &m[4 * i];
                q[i] = origin[i] + row[0] * p[0] + row[1] * p[1] + row[2] * p[2] + row[3];
            }
            return q;
        };
        double stretch = 0;
        for (size_t i = 0; i < 3; ++i) {
            stretch = std::max(stretch, double(length3(m[4 * i], m[4 * i + 1], m[4 * i + 2])));
        }
        out.push_back({moved(c.a), moved(c.b), c.radius * stretch});
    }
}

void ModelPass::place(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const ModelInstance& instance,
                      const GpuModel& g, const ModelFrame& frame, int caster) const {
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
                                          float(caster),
                                          0};
    SDL_PushGPUVertexUniformData(cmd, 0, placement.data(), sizeof(placement));
    SDL_PushGPUVertexUniformData(cmd, 1, instance.palette.data(),
                                 Uint32(g.joints * sizeof(model::JointMatrix)));
    const SDL_GPUBufferBinding vertices{g.vertices.get(), 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
    const SDL_GPUBufferBinding indices{g.indices.get(), 0};
    SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
}

void ModelPass::drawColour(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                           std::span<const ModelInstance* const> instances, std::span<const int> casters,
                           const ModelFrame& frame, const std::array<float, sunFloats>& sun,
                           std::span<const float> shadows, const std::array<float, 4>& lightMode,
                           const ModelLightMaps& light, RenderStats& stats) const {
    SDL_PushGPUFragmentUniformData(cmd, 1, sun.data(), sizeof(sun));
    SDL_PushGPUVertexUniformData(cmd, 2, sun.data(), sizeof(sun));
    SDL_PushGPUVertexUniformData(cmd, 3, shadows.data(), Uint32(shadows.size_bytes()));
    const SDL_GPUGraphicsPipeline* bound = nullptr;
    for (const bool blendedPass : {false, true}) {
        for (size_t n = 0; n < instances.size(); ++n) {
            const ModelInstance* instance = instances[n];
            const GpuModel* g = find(*instance);
            if (!g) {
                continue;
            }
            const auto overrides = instance->maps ? models.find(instance->maps.id) : models.end();
            const auto* shared = overrides == models.end() ? nullptr : &overrides->second.surfaces.front();
            bool placed = false;
            for (const Part& part : g->parts) {
                const Surface& s = g->surfaces[part.surface];
                if (s.blended != blendedPass) {
                    continue;
                }
                const auto& pipeline = instance->firstAtDepth && s.opaque
                                           ? firstAtDepth[s.twoSided]
                                           : colour[(s.twoSided ? 1 : 0) + (s.blended ? 2 : 0)];
                if (pipeline.get() != bound) {
                    SDL_BindGPUGraphicsPipeline(pass, pipeline.get());
                    const SDL_GPUTextureSamplerBinding levelMaps[] = {light.daylight, light.latticeDepth};
                    SDL_BindGPUFragmentSamplers(pass, 5, levelMaps, 2);
                    auto* tiles = light.lampTiles;
                    SDL_BindGPUFragmentStorageBuffers(pass, 0, &tiles, 1);
                    SDL_BindGPUVertexSamplers(pass, 0, &light.capsuleEnds, 1);
                    bound = pipeline.get();
                }
                if (!placed) {
                    place(cmd, pass, *instance, *g, frame, n < casters.size() ? casters[n] : -1);
                    placed = true;
                    stats.models += !blendedPass;
                }
                std::array<SDL_GPUTextureSamplerBinding, 5> maps{};
                for (size_t k = 0; k < maps.size(); ++k) {
                    maps[k] = {shared && k < 3 ? shared->maps[k] : s.maps[k], sampler.get()};
                }
                SDL_BindGPUFragmentSamplers(pass, 0, maps.data(), Uint32(maps.size()));
                std::array<float, 20> constants = s.constants;
                for (size_t c = 0; c < 4; ++c) {
                    constants[c] *= instance->tint[c];
                    constants[4 + c] = lightMode[c];
                }
                constants[11] = instance->glassGlow;
                if (shared) {
                    constants[18] = instance->transmission;
                    constants[14] *= instance->mapDetail;
                    if (shared->maps[2] != whiteLinear.get()) {
                        constants[19] = 1 + instance->mapDetail;
                        constants[7] = instance->contactShade;
                    }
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
