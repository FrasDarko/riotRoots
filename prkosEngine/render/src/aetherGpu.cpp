// Aether's passes on SDL3 GPU: resources from planGpu, uploads of what the CPU owns, the passes in the
// plan's order, fence-timed submissions and the read-back into the CPU reference's types.
#include "prkos/render/aetherGpu.hpp"

#include "prkos/aether/beamMouth.hpp"
#include "prkos/aether/flipbook.hpp"
#include "prkos/aether/transfer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <utility>

namespace prkos::render {
namespace aether = prkos::aether;

namespace {
using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

// Bound changes in a contiguous strip of a mask or backdrop before conversion and upload.
template <class T> SDL_Rect changedPixels(const T* image, const T* last, int w, int h) {
    if (!last) {
        return {0, 0, w, h};
    }
    int left = w, top = h, right = 0, bottom = 0;
    for (int j = 0; j < h; ++j) {
        const auto* row = image + std::size_t(j) * std::size_t(w);
        const auto* old = last + std::size_t(j) * std::size_t(w);
        if (std::memcmp(row, old, std::size_t(w) * sizeof(*row)) == 0) {
            continue;
        }
        int i = 0;
        while (i < left && row[i] == old[i]) {
            ++i;
        }
        left = i;
        i = w;
        while (i > right && row[i - 1] == old[i - 1]) {
            --i;
        }
        right = i;
        top = std::min(top, j);
        bottom = j + 1;
    }
    return right > left ? SDL_Rect{left, top, right - left, bottom - top} : SDL_Rect{};
}

// ---- Half floats ------------------------------------------------------------------------------------------

std::uint16_t toHalf(float value) {
    std::uint32_t f;
    std::memcpy(&f, &value, 4);
    const std::uint32_t sign = (f >> 16) & 0x8000u;
    std::int32_t exponent = std::int32_t((f >> 23) & 0xffu) - 127 + 15;
    std::uint32_t mantissa = f & 0x7fffffu;
    if (((f >> 23) & 0xffu) == 0xffu) {
        return std::uint16_t(sign | 0x7c00u | (mantissa ? 0x200u : 0u));
    }
    if (exponent >= 31) {
        return std::uint16_t(sign | 0x7c00u);
    }
    if (exponent <= 0) {
        if (exponent < -10) {
            return std::uint16_t(sign);
        }
        mantissa |= 0x800000u;
        const int shift = 14 - exponent;
        std::uint32_t half = mantissa >> shift;
        if ((mantissa >> (shift - 1)) & 1u) {
            ++half; // round half up
        }
        return std::uint16_t(sign | half);
    }
    std::uint32_t half = sign | (std::uint32_t(exponent) << 10) | (mantissa >> 13);
    if (mantissa & 0x1000u) {
        ++half; // round to nearest (ties away), carrying into the exponent when needed
    }
    return std::uint16_t(half);
}

float fromHalf(std::uint16_t h) {
    const std::uint32_t sign = std::uint32_t(h & 0x8000u) << 16;
    std::uint32_t exponent = (h >> 10) & 0x1fu;
    std::uint32_t mantissa = h & 0x3ffu;
    std::uint32_t f;
    if (exponent == 0) {
        if (mantissa == 0) {
            f = sign;
        } else {
            exponent = 127 - 15 + 1;
            while (!(mantissa & 0x400u)) {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x3ffu;
            f = sign | (exponent << 23) | (mantissa << 13);
        }
    } else if (exponent == 31) {
        f = sign | 0x7f800000u | (mantissa << 13);
    } else {
        f = sign | ((exponent - 15 + 127) << 23) | (mantissa << 13);
    }
    float out;
    std::memcpy(&out, &f, 4);
    return out;
}

// ---- Uniform blocks (std140) and storage records (std430) -------------------------------------------------

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    bool operator==(const Vec4&) const = default;
};
struct IVec4 {
    std::int32_t x = 0, y = 0, z = 0, w = 0;
    bool operator==(const IVec4&) const = default;
};
Vec4 rectOf(const aether::PlaneRect& r) {
    return {float(r.left), float(r.top), float(r.width()), float(r.height())};
}

// One shared radial survey per burst. Indices are stored as floats in the GPU records.
// Reserve zero for unrestricted draws and pushes.
struct BoundaryRows {
    std::map<const aether::BlastBoundary*, std::size_t> offsets;
    std::vector<Vec4> rows;

    float add(const std::shared_ptr<const aether::BlastBoundary>& boundary) {
        if (!boundary)
            return 0;
        if (rows.empty())
            rows.emplace_back();
        auto [row, added] = offsets.emplace(boundary.get(), rows.size());
        if (added) {
            const auto& d = boundary->distances;
            static_assert(std::tuple_size_v<decltype(boundary->distances)> % 4 == 0);
            rows.push_back({float(boundary->origin.x), float(boundary->origin.y), float(d.size()), 0});
            for (std::size_t j = 0; j < d.size(); j += 4) {
                rows.push_back({d[j], d[j + 1], d[j + 2], d[j + 3]});
            }
        }
        return float(row->second);
    }
};

struct MediumPushBlock {
    Vec4 kind, place, speed;
};
constexpr int maxMediumPushes = 32;
struct MediumBlock {
    IVec4 mode, counts;
    Vec4 grid, velocityGrid, shift, wallArea, wind, limits;
    Vec4 waves[4];
    MediumPushBlock pushes[maxMediumPushes];
};
static_assert(sizeof(MediumBlock) == 16 * (12 + 3 * maxMediumPushes));

struct SplatRecord {
    Vec4 place, shape, emission, cover;
    bool operator==(const SplatRecord&) const = default;
};
static_assert(sizeof(SplatRecord) == 64);
struct SpriteRecord {
    Vec4 placement, turn, colour, cellA, cellB, flags;
};
static_assert(sizeof(SpriteRecord) == 96);

struct GridBlock {
    Vec4 area, cell;
};
struct HousingBlock {
    Vec4 place, shape, power;
    IVec4 cell;
    bool operator==(const HousingBlock&) const = default;
};
constexpr int maxHousings = 16;
struct InputsBlock {
    Vec4 grid;
    IVec4 size;
    Vec4 densityArea, maskArea, medium;
    std::array<HousingBlock, maxHousings> housings{};
    bool operator==(const InputsBlock&) const = default;
};
struct RhrcBlock {
    IVec4 shape, place;
    Vec4 scale;
};
struct FilmDisc {
    Vec4 place, power;
};
struct FilmBox {
    Vec4 bounds, axis;
};
struct FilmMouth {
    Vec4 place, aim, power, behind;
};
struct LookBlock {
    Vec4 visible, densityArea, transferArea, lightMaskArea, frontMaskArea, skyArea, sunArea, sunlight, view,
        ambient, scatter, atmosphere;
    IVec4 grids;
    std::array<FilmDisc, 4> discs{};
    std::array<FilmBox, maxShadowBoxes> boxes{};
    IVec4 counts{};
    std::array<FilmMouth, maxHousings> mouths{};
};
static_assert(sizeof(LookBlock) == 16 * (13 + 2 * 4 + 2 * 8 + 1 + 4 * maxHousings));
struct LayerBlock {
    IVec4 mode;
    Vec4 look, groupMap;
};
struct TargetBlock {
    Vec4 area;
    IVec4 base;
};

constexpr double pi = 3.141592653589793;

struct DiscBlock {
    Vec4 place, power, cone;
    bool operator==(const DiscBlock&) const = default;
};
struct LightsBlock {
    IVec4 size;
    std::array<DiscBlock, 4> discs{};
    bool operator==(const LightsBlock&) const = default;
};

// Keep the full transfer for extended emitters, off-grid centres and luminous particles. Never
// truncate the list: the approximation only applies to scenes it can represent in their entirety.
bool directLights(const aether::GridMap& map, const aether::FrameProducts& products, LightsBlock& u) {
    if (products.sources.empty() || products.sources.size() > u.discs.size() ||
        std::ranges::any_of(products.splats, [](const auto& f) { return f.emission.peak() > 0; })) {
        return false;
    }
    u.size = {map.size.width, map.size.height, int(products.sources.size()), 0};
    const double cell = map.cellWidth();
    for (std::size_t k = 0; k < products.sources.size(); ++k) {
        const auto& src = products.sources[k];
        const WorldPoint at = map.toCells(src.position);
        if (src.shape != aether::SourceShape::Disc || at.x < 0 || at.y < 0 || at.x >= map.size.width ||
            at.y >= map.size.height) {
            return false;
        }
        DiscBlock& d = u.discs[k];
        const double radius = std::max(src.radius / cell, 0.);
        const double core = std::max(radius, .75);
        const double skip =
            src.directional ? std::max(src.housingM / cell, core + 2.5) : (src.opaque ? radius + .71 : 0.);
        d.place = {float(at.x), float(at.y), float(core), float(skip)};
        const aether::Rgb power = src.colour * float(std::max(src.intensity, 0.) / (2 * pi * cell));
        d.power = {power.r, power.g, power.b, 0};
        if (src.directional) {
            d.cone = {float(std::cos(src.directionRad)), float(std::sin(src.directionRad)),
                      float(std::cos(std::clamp(src.apertureRad * .5, 0., pi))), float(core)};
        }
    }
    return true;
}

// In homogeneous fog the optical depth is proportional to distance. The film can light each
// pixel directly, without tracing a long ray through an enlarged transfer texture.
bool canShadeFilm(const AetherGpuOptions& options, const aether::FrameProducts& products,
                  const aether::Obstacles& obstacles, const aether::Medium* medium) {
    if (!options.shadowBoxes || options.shadowBoxes->size() > maxShadowBoxes ||
        (!obstacles.light.empty() && options.shadowBoxes->empty()) || !obstacles.shapes.empty() ||
        (medium && (medium->hasSmoke() || medium->settings().atmosphereGradient != 0)) ||
        !products.splats.empty() || (options.extraSmoke && options.extraSmoke->hasSmoke())) {
        return false;
    }
    return std::ranges::none_of(products.sources, [](const auto& s) { return s.opaque || s.directional; });
}

FilmMouth filmMouth(const aether::BeamMouth& m) {
    return {{float(m.position.x), float(m.position.y), float(m.fromM), float(m.toM)},
            {float(m.direction.x), float(m.direction.y), float(m.halfRad), float(m.softRad)},
            {m.power.r, m.power.g, m.power.b, float(m.lensM)},
            {float(m.behind.x), float(m.behind.y), float(m.lossPerM), float(m.farSoftRad)}};
}

void filmShadows(LookBlock& u, const aether::FrameProducts& products, std::span<const AetherShadowBox> boxes,
                 float pixel, float extinction) {
    u.grids.z = int(products.sources.size());
    u.grids.w = int(boxes.size());
    u.ambient.w = pixel;
    u.scatter.w = extinction;
    for (std::size_t k = 0; k < products.sources.size(); ++k) {
        const auto& src = products.sources[k];
        const auto power = src.colour * float(std::max(src.intensity, 0.) / (2 * pi));
        u.discs[k] = {{float(src.position.x), float(src.position.y), float(std::max(0., src.radius)), 0},
                      {power.r, power.g, power.b, 0}};
    }
    for (std::size_t k = 0; k < boxes.size(); ++k) {
        const auto& b = boxes[k];
        u.boxes[k] = {{float(b.centre.x), float(b.centre.y), float(b.halfSize.x), float(b.halfSize.y)},
                      {float(b.axis.x), float(b.axis.y), 0, 0}};
    }
}

/// The number of points pointsOver (reference.cpp) spreads a source's light over, and the box's lattice.
struct SpreadPoints {
    int n = 1, nx = 1, ny = 1;
};
SpreadPoints spreadPoints(aether::SourceShape shape, double radius, WorldPoint halfSize, WorldPoint from,
                          WorldPoint to, double cellM) {
    const double step = cellM / 2;
    SpreadPoints s;
    switch (shape) {
    case aether::SourceShape::Disc:
        s.n = std::clamp(int(std::ceil(pi * radius * radius / (step * step))), 1, 4096);
        break;
    case aether::SourceShape::Box:
        s.nx = std::clamp(int(std::ceil(2 * halfSize.x / step)), 1, 256);
        s.ny = std::clamp(int(std::ceil(2 * halfSize.y / step)), 1, 256);
        s.n = s.nx * s.ny;
        break;
    case aether::SourceShape::Segment:
        s.n = std::clamp(int(std::ceil(std::hypot(to.x - from.x, to.y - from.y) / step)) + 1, 1, 4096);
        break;
    }
    return s;
}

// ---- GPU objects ------------------------------------------------------------------------------------------

template <auto release> struct Release {
    SDL_GPUDevice* device{};
    template <class T> void operator()(T* object) const {
        if (object) {
            release(device, object);
        }
    }
};
template <class T, auto release> using Owned = std::unique_ptr<T, Release<release>>;
using Texture = Owned<SDL_GPUTexture, SDL_ReleaseGPUTexture>;
using Buffer = Owned<SDL_GPUBuffer, SDL_ReleaseGPUBuffer>;
using TransferBuffer = Owned<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer>;
using Shader = Owned<SDL_GPUShader, SDL_ReleaseGPUShader>;
using Graphics = Owned<SDL_GPUGraphicsPipeline, SDL_ReleaseGPUGraphicsPipeline>;
using Compute = Owned<SDL_GPUComputePipeline, SDL_ReleaseGPUComputePipeline>;
using Fence = Owned<SDL_GPUFence, SDL_ReleaseGPUFence>;
using Sampler = Owned<SDL_GPUSampler, SDL_ReleaseGPUSampler>;

SDL_GPUTextureFormat sdlFormat(aether::GpuFormat f) {
    switch (f) {
    case aether::GpuFormat::Rgba16F:
        return SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    case aether::GpuFormat::Rg16F:
        return SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
    case aether::GpuFormat::R16F:
        return SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
    case aether::GpuFormat::R8:
        return SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    case aether::GpuFormat::Buffer:
        break;
    }
    return SDL_GPU_TEXTUREFORMAT_INVALID;
}
int texelBytes(SDL_GPUTextureFormat f) {
    switch (f) {
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT:
        return 8;
    case SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT:
        return 4;
    case SDL_GPU_TEXTUREFORMAT_R16_FLOAT:
        return 2;
    case SDL_GPU_TEXTUREFORMAT_R8_UNORM:
        return 1;
    default:
        return 0;
    }
}

/// What each texture of the plan is used for, by its name.
SDL_GPUTextureUsageFlags usageOf(const std::string& name) {
    const SDL_GPUTextureUsageFlags sampled = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    const SDL_GPUTextureUsageFlags target = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    const SDL_GPUTextureUsageFlags write = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    const SDL_GPUTextureUsageFlags both = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_SIMULTANEOUS_READ_WRITE;
    if (name == "emission") {
        return sampled | target | both;
    }
    if (name == "light") {
        return sampled | both;
    }
    if (name == "transmittance" || name == "coverage") {
        return sampled | write;
    }
    if (name == "push" || name == "velocity" || name == "density") {
        return sampled; // the medium's history: its own GPU step (mediumStep.comp) is not run here
    }
    return sampled | target; // instant density, occlusion, film, soft, sharp, composite, bloom and blooms
}

struct Plain {
    SDL_GPUTexture* texture = nullptr;
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    aether::GridSize size{};
};

std::string readFileError(const std::filesystem::path& file, std::vector<std::uint8_t>& bytes) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return "cannot read " + file.string();
    }
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return bytes.empty() ? "empty shader " + file.string() : std::string();
}
} // namespace

// ---- State ------------------------------------------------------------------------------------------------

struct AetherGpu::State {
    SDL_GPUDevice* device = nullptr;
    std::filesystem::path folder;
    std::string error;

    Compute inputs, local, leaves, up, down, resolve, medium;
    Compute display, bloomBox, temporal;
    struct History {
        Texture previous, next;
        aether::GridMap map{};
        std::size_t lights{};
        bool valid = false, blended = false;
    } history;
    Fence pending;
    Texture backdrop, horizontal, vertical;
    aether::GridSize backdropSize{}, blurSize{};
    std::shared_ptr<const aether::Grid<aether::Rgb>> lastBackdrop;
    Graphics splat, film, sprite, composite, spriteOverlay, compositeOverlay;
    Sampler linear, nearest;
    Texture zeroR8, zeroRgba;

    // The plan's resources: one GPU object per resource that owns memory; aliases point at their root.
    std::uint64_t planKey = 0;
    aether::GpuPlan gpu{};
    std::vector<Texture> textures; ///< By resource index (empty for buffers and aliases).
    std::vector<SDL_GPUTextureUsageFlags> textureUsage; ///< Includes the uses of all aliases.
    std::vector<Buffer> buffers;                        ///< By resource index.
    std::map<std::string, int> byName;
    std::uint64_t resident = 0;
    // Extra targets when the plan has no transfer but the fog needs the splats' instant density.
    Texture ambientEmission, ambientInstant, ambientOcclusion;
    aether::GridSize ambientSize{};

    // Per frame, kept and grown.
    struct Mask {
        Texture texture;
        aether::GridSize size{};
        std::vector<float> previous;
    } lightMask, frontMask, skyMask, sunMask;
    // One live frame. Compare the actual shader inputs, never the addresses of borrowed spans.
    // Density history bypasses reuse. The film and the sprites are always current.
    bool masksValid = false, lightingValid = false;
    InputsBlock lastInputs{};
    LightsBlock lastLights{};
    std::vector<SplatRecord> lastSplats;
    Texture densityTexture;
    aether::GridSize densitySize{};
    Buffer splats, sprites;
    std::uint32_t splatBytes = 0, spriteBytes = 0;
    TransferBuffer upload, download;
    std::uint32_t uploadBytes = 0, downloadBytes = 0;

    // The medium step's own images: the medium's fields as uploaded, and this step's.
    struct MediumImages {
        Texture lastPush, lastDensity, push, flow, density, spare;
        aether::GridSize lastPushSize{}, lastDensitySize{}, velocity{}, densitySize{};
        Mask walls;
        Buffer splats;
        std::uint32_t splatBytes = 0;
        TransferBuffer upload, download;
        std::uint32_t uploadBytes = 0, downloadBytes = 0;
    } mediumImages;

    struct Atlas {
        Texture texture;
        aether::GridSize size{};
        std::uint64_t usedFrame = 0;
    };
    std::map<std::uint64_t, Atlas> atlases;
    std::uint64_t frames = 0;

    SDL_GPUTexture* texture(const std::string& name) const {
        const auto it = byName.find(name);
        if (it == byName.end()) {
            return nullptr;
        }
        int r = it->second;
        while (gpu.resources[std::size_t(r)].aliasOf >= 0) {
            r = gpu.resources[std::size_t(r)].aliasOf;
        }
        return textures[std::size_t(r)].get();
    }
    SDL_GPUBuffer* buffer(const std::string& name) const {
        const auto it = byName.find(name);
        if (it == byName.end()) {
            return nullptr;
        }
        int r = it->second;
        while (gpu.resources[std::size_t(r)].aliasOf >= 0) {
            r = gpu.resources[std::size_t(r)].aliasOf;
        }
        return buffers[std::size_t(r)].get();
    }
    aether::GridSize sizeOf(const std::string& name) const {
        const auto it = byName.find(name);
        return it == byName.end() ? aether::GridSize{} : gpu.resources[std::size_t(it->second)].size;
    }

    Texture makeTexture(SDL_GPUTextureFormat format, aether::GridSize size, SDL_GPUTextureUsageFlags usage) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = usage;
        info.width = Uint32(std::max(size.width, 1));
        info.height = Uint32(std::max(size.height, 1));
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        SDL_GPUTexture* t = SDL_CreateGPUTexture(device, &info);
        if (!t) {
            throw std::runtime_error(std::string("create an Aether texture: ") + SDL_GetError());
        }
        return Texture(t, {device});
    }
    Buffer makeBuffer(std::uint32_t bytes, SDL_GPUBufferUsageFlags usage) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = usage;
        info.size = std::max<std::uint32_t>(bytes, 64);
        SDL_GPUBuffer* b = SDL_CreateGPUBuffer(device, &info);
        if (!b) {
            throw std::runtime_error(std::string("create an Aether buffer: ") + SDL_GetError());
        }
        return Buffer(b, {device});
    }

    Shader shader(const std::string& file, SDL_GPUShaderStage stage, Uint32 samplers, Uint32 storageBuffers,
                  Uint32 uniforms) {
        std::vector<std::uint8_t> code;
        const std::string why = readFileError(folder / (file + ".spv"), code);
        if (!why.empty()) {
            throw std::runtime_error(why);
        }
        SDL_GPUShaderCreateInfo info{};
        info.code_size = code.size();
        info.code = code.data();
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = stage;
        info.num_samplers = samplers;
        info.num_storage_buffers = storageBuffers;
        info.num_uniform_buffers = uniforms;
        SDL_GPUShader* s = SDL_CreateGPUShader(device, &info);
        if (!s) {
            throw std::runtime_error("compile " + file + ": " + SDL_GetError());
        }
        return Shader(s, {device});
    }
    Compute compute(const std::string& file, Uint32 samplers, Uint32 readBuffers, Uint32 writeTextures,
                    Uint32 writeBuffers, Uint32 threadsX, Uint32 threadsY) {
        std::vector<std::uint8_t> code;
        const std::string why = readFileError(folder / (file + ".spv"), code);
        if (!why.empty()) {
            throw std::runtime_error(why);
        }
        SDL_GPUComputePipelineCreateInfo info{};
        info.code_size = code.size();
        info.code = code.data();
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.num_samplers = samplers;
        info.num_readonly_storage_buffers = readBuffers;
        info.num_readwrite_storage_textures = writeTextures;
        info.num_readwrite_storage_buffers = writeBuffers;
        info.num_uniform_buffers = 1;
        info.threadcount_x = threadsX;
        info.threadcount_y = threadsY;
        info.threadcount_z = 1;
        SDL_GPUComputePipeline* p = SDL_CreateGPUComputePipeline(device, &info);
        if (!p) {
            throw std::runtime_error("make the pipeline of " + file + ": " + SDL_GetError());
        }
        return Compute(p, {device});
    }
    Graphics graphics(const Shader& vertex, const Shader& fragment,
                      std::span<const SDL_GPUColorTargetDescription> targets,
                      SDL_GPUPrimitiveType primitive) {
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex.get();
        info.fragment_shader = fragment.get();
        info.primitive_type = primitive;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.target_info.color_target_descriptions = targets.data();
        info.target_info.num_color_targets = Uint32(targets.size());
        SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device, &info);
        if (!p) {
            throw std::runtime_error(std::string("make an Aether graphics pipeline: ") + SDL_GetError());
        }
        return Graphics(p, {device});
    }

    void makePipelines() {
        inputs = compute("transferInputs.comp", 4, 0, 3, 0, 8, 8);
        local = compute("localLight.comp", 1, 0, 1, 0, 8, 8);
        leaves = compute("rhrcLeaves.comp", 2, 0, 0, 1, 64, 1);
        up = compute("rhrcUp.comp", 0, 0, 0, 1, 64, 1);
        down = compute("rhrcDown.comp", 0, 2, 0, 1, 64, 1);
        resolve = compute("rhrcResolve.comp", 0, 1, 1, 0, 8, 8);
        temporal = compute("temporal.comp", 3, 0, 1, 0, 8, 8);
        medium = compute("mediumStep.comp", 3, 1, 3, 0, 8, 8);

        const auto blend = [](SDL_GPUTextureFormat format, SDL_GPUBlendFactor src, SDL_GPUBlendFactor dst) {
            SDL_GPUColorTargetDescription d{};
            d.format = format;
            d.blend_state.enable_blend = true;
            d.blend_state.src_color_blendfactor = src;
            d.blend_state.dst_color_blendfactor = dst;
            d.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
            d.blend_state.src_alpha_blendfactor = src;
            d.blend_state.dst_alpha_blendfactor = dst;
            d.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            return d;
        };
        const SDL_GPUTextureFormat rgba = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        const SDL_GPUTextureFormat r16 = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
        {
            const Shader v = shader("splat.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 1);
            const Shader f = shader("splat.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 1);
            const std::array targets{
                blend(rgba, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE),
                blend(r16, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE),
                blend(r16, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR)};
            splat = graphics(v, f, targets, SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP);
        }
        const Shader full = shader("aetherFullscreen.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
        {
            const Shader f = shader("fogFilm.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 8, 0, 1);
            SDL_GPUColorTargetDescription d{};
            d.format = rgba;
            film = graphics(full, f, std::span(&d, 1), SDL_GPU_PRIMITIVETYPE_TRIANGLELIST);
        }
        const std::array over{blend(rgba, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA),
                              blend(rgba, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA)};
        {
            const Shader v = shader("sprite.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 1);
            const Shader f = shader("sprite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1, 1);
            sprite = graphics(v, f, over, SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP);
            const Shader overlay = shader("spriteOverlay.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1, 1);
            spriteOverlay =
                graphics(v, overlay, std::span(over).first<1>(), SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP);
        }
        {
            const Shader f = shader("composite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 0, 1);
            composite = graphics(full, f, over, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST);
            const Shader overlay = shader("compositeOverlay.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0, 1);
            compositeOverlay =
                graphics(full, overlay, std::span(over).first<1>(), SDL_GPU_PRIMITIVETYPE_TRIANGLELIST);
        }

        SDL_GPUSamplerCreateInfo s{};
        s.min_filter = SDL_GPU_FILTER_LINEAR;
        s.mag_filter = SDL_GPU_FILTER_LINEAR;
        s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        s.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        linear = Sampler(SDL_CreateGPUSampler(device, &s), {device});
        s.min_filter = SDL_GPU_FILTER_NEAREST;
        s.mag_filter = SDL_GPU_FILTER_NEAREST;
        nearest = Sampler(SDL_CreateGPUSampler(device, &s), {device});
        if (!linear || !nearest) {
            throw std::runtime_error(std::string("make the samplers: ") + SDL_GetError());
        }
        zeroR8 = makeTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, {1, 1},
                             SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        zeroRgba =
            makeTexture(rgba, {1, 1}, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        // Both start as zero: clear them once.
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
        for (SDL_GPUTexture* t : {zeroR8.get(), zeroRgba.get()}) {
            SDL_GPUColorTargetInfo c{};
            c.texture = t;
            c.load_op = SDL_GPU_LOADOP_CLEAR;
            c.store_op = SDL_GPU_STOREOP_STORE;
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &c, 1, nullptr));
        }
        SDL_SubmitGPUCommandBuffer(cmd);
    }

    /// Make the plan's resources when its sizes changed.
    void prepare(const aether::GpuPlan& plan) {
        std::uint64_t key = 1469598103934665603ull;
        const auto mix = [&](std::uint64_t v) { key = (key ^ v) * 1099511628211ull; };
        for (const aether::GpuResource& r : plan.resources) {
            mix(std::hash<std::string>{}(r.name));
            mix(std::uint64_t(r.size.width) << 32 | std::uint64_t(r.size.height));
            mix(r.bytes);
            mix(std::uint64_t(r.aliasOf + 1));
        }
        if (key == planKey && !textures.empty()) {
            gpu = plan;
            return;
        }
        history.valid = lightingValid = false;
        // Zooming can resize one lattice every frame. Keep the matching targets, including the
        // full-size film and sprite layers, when only the density or light grid changed.
        const auto previous = std::move(gpu.resources);
        const auto oldNames = std::move(byName);
        auto oldTextures = std::move(textures);
        auto oldBuffers = std::move(buffers);
        const auto oldUsage = std::move(textureUsage);
        planKey = 0;
        byName.clear();
        resident = 0;
        gpu = plan;
        textures.resize(plan.resources.size());
        buffers.resize(plan.resources.size());
        // The usage of a texture with aliases is what all of them need.
        textureUsage.assign(plan.resources.size(), 0);
        for (std::size_t i = 0; i < plan.resources.size(); ++i) {
            const aether::GpuResource& r = plan.resources[i];
            byName.emplace(r.name, int(i));
            int root = int(i);
            while (plan.resources[std::size_t(root)].aliasOf >= 0) {
                root = plan.resources[std::size_t(root)].aliasOf;
            }
            if (r.format != aether::GpuFormat::Buffer) {
                textureUsage[std::size_t(root)] |= usageOf(r.name);
            }
        }
        for (std::size_t i = 0; i < plan.resources.size(); ++i) {
            const aether::GpuResource& r = plan.resources[i];
            if (r.borrowed || r.aliasOf >= 0 || r.firstPass < 0) {
                continue;
            }
            if (const auto it = oldNames.find(r.name); it != oldNames.end()) {
                const auto j = std::size_t(it->second);
                const auto& old = previous[j];
                if (old.format == r.format && old.size == r.size && old.bytes == r.bytes &&
                    oldUsage[j] == textureUsage[i]) {
                    textures[i] = std::move(oldTextures[j]);
                    buffers[i] = std::move(oldBuffers[j]);
                }
            }
            if (r.format == aether::GpuFormat::Buffer) {
                if (!buffers[i]) {
                    buffers[i] = makeBuffer(std::uint32_t(std::min<std::uint64_t>(r.bytes, 0xffffffffu)),
                                            SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ |
                                                SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE);
                }
                resident += r.bytes;
            } else if (r.size.cells() > 0) {
                if (!textures[i]) {
                    textures[i] = makeTexture(sdlFormat(r.format), r.size, textureUsage[i]);
                }
                resident += r.size.cells() * std::uint64_t(texelBytes(sdlFormat(r.format)));
            }
        }
        planKey = key;
    }

    struct TextureUpload {
        SDL_GPUTexture* texture;
        std::uint32_t offset;
        aether::GridSize size;
        int x = 0, y = 0;
    };

    /// A new texture needs the zero border used by CoverageMask::sample. Later writes touch only
    /// the interior. Compare before quantization to keep the lighting cache conservative.
    bool uploadMask(const aether::CoverageMask& mask, Mask& into, std::vector<std::uint8_t>& staging,
                    std::vector<TextureUpload>& uploads, bool reuse = false, bool remember = false) {
        if (mask.empty()) {
            into.previous.clear();
            return false;
        }
        const auto [w, h] = mask.map.size;
        const aether::GridSize padded{w + 2, h + 2};
        const bool current = reuse && into.size == padded && into.previous.size() == mask.values.size();
        // One rectangle per horizontal strip bounds command count even for scattered changes.
        constexpr int maxRegions = 12;
        std::array<SDL_Rect, maxRegions> regions{};
        int count = 0;
        std::size_t changed = 0;
        if (current) {
            const int rows = std::max(16, (h + maxRegions - 1) / maxRegions);
            for (int y = 0; y < h; y += rows) {
                const auto first = std::size_t(y) * std::size_t(w);
                auto rect = changedPixels(mask.values.data() + first, into.previous.data() + first, w,
                                          std::min(rows, h - y));
                if (rect.w) {
                    rect.y += y;
                    regions[std::size_t(count++)] = rect;
                    changed += std::size_t(rect.w) * std::size_t(rect.h);
                }
            }
            if (!count) {
                return false;
            }
        }
        // A broad change (typically a zoom) is cheaper as one contiguous transfer.
        const bool full = !current || changed * 2 >= mask.map.size.cells();
        if (full) {
            regions[0] = {0, 0, w, h};
            count = 1;
            if (remember) {
                into.previous.assign(mask.values.begin(), mask.values.end());
            }
        }
        if (!into.texture || into.size != padded) {
            into.texture = makeTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, padded, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            into.size = padded;
        }
        for (const auto& rect : std::span(regions).first(std::size_t(count))) {
            const auto size = full ? padded : aether::GridSize{rect.w, rect.h};
            const auto offset = std::uint32_t((staging.size() + 3) & ~std::size_t(3));
            staging.resize(offset + size.cells(), 0);
            auto* target = staging.data() + offset + (full ? padded.width + 1 : 0);
            for (int j = 0; j < rect.h; ++j) {
                const auto first = std::size_t(rect.y + j) * std::size_t(w) + std::size_t(rect.x);
                const auto* row = mask.values.data() + first;
                if (!full && remember) {
                    std::copy_n(row, rect.w, into.previous.data() + first);
                }
                for (int i = 0; i < rect.w; ++i) {
                    const float v = std::min(1.f, std::max(0.f, row[i]));
                    // Keep one fractional bit for half-up rounding, so the loop can vectorize.
                    target[i] = std::uint8_t((int(v * 510.f) + 1) >> 1);
                }
                target += size.width;
            }
            uploads.push_back(
                {into.texture.get(), offset, size, full ? 0 : rect.x + 1, full ? 0 : rect.y + 1});
        }
        return true;
    }
};

namespace {
aether::PlaneRect paddedArea(const aether::CoverageMask& mask) {
    const double cw = mask.map.cellWidth(), ch = mask.map.cellHeight();
    return {mask.map.area.left - cw, mask.map.area.top - ch, mask.map.area.right + cw,
            mask.map.area.bottom + ch};
}
} // namespace

AetherGpu::AetherGpu(SDL_GPUDevice* device, std::filesystem::path shaderFolder)
    : state(std::make_unique<State>()) {
    state->device = device;
    state->folder = std::move(shaderFolder);
    if (!device) {
        state->error = "no GPU device";
        return;
    }
    if (!SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE)) {
        state->error = "this GPU cannot write 8-bit coverage from a compute shader (R8 storage images)";
        return;
    }
    try {
        state->makePipelines();
    } catch (const std::exception& e) {
        state->error = e.what();
    }
}

AetherGpu::~AetherGpu() {
    if (state && state->device) {
        SDL_WaitForGPUIdle(state->device);
    }
}

bool AetherGpu::ready() const {
    return state->error.empty();
}
const std::string& AetherGpu::error() const {
    return state->error;
}

std::string AetherGpu::deviceName() const {
    if (!state->device) {
        return "none";
    }
    const SDL_PropertiesID p = SDL_GetGPUDeviceProperties(state->device);
    std::string name = SDL_GetGPUDeviceDriver(state->device);
    name += " | ";
    name += SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown adapter");
    name += " | ";
    name += SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown driver");
    const char* info = SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, nullptr);
    if (info && *info) {
        name += std::string(" ") + info;
    }
    return name;
}

void AetherGpu::releaseTargets() {
    SDL_WaitForGPUIdle(state->device);
    state->pending.reset();
    state->lightingValid = state->masksValid = false;
    state->history = {};
    state->lastSplats = {};
    state->lastBackdrop.reset();
    state->backdrop.reset();
    state->horizontal.reset();
    state->vertical.reset();
    state->backdropSize = state->blurSize = {};
    state->lightMask.previous = {};
    state->frontMask.previous = {};
    state->skyMask.previous = {};
    state->sunMask.previous = {};
    state->textures.clear();
    state->buffers.clear();
    state->byName.clear();
    state->planKey = 0;
    state->resident = 0;
}

AetherGpuFrame AetherGpu::render(const aether::TargetPlan& plan, const aether::FrameProducts& products,
                                 const aether::Obstacles& obstacles, const aether::Medium* medium,
                                 const aether::ReferenceSettings& settings, const AetherGpuOptions& options) {
    AetherGpuFrame out;
    out.reference.map = plan.composite.map;
    if (!ready()) {
        out.error = state->error;
        return out;
    }
    if (!plan.composite.map.valid()) {
        out.error = "the plan has no output";
        return out;
    }
    State& s = *state;
    SDL_GPUDevice* device = s.device;
    ++s.frames;
    try {
        // Playback overlaps the following CPU simulation with this submission. Limit the queue
        // to one unfinished render and keep any wait out of the next frame's upload measurement.
        if (s.pending) {
            auto* previous = s.pending.get();
            if (!SDL_WaitForGPUFences(device, true, &previous, 1)) {
                throw std::runtime_error(std::string("wait for Aether's display: ") + SDL_GetError());
            }
            s.pending.reset();
        }
        const Clock::time_point recordStart = Clock::now();
        const bool diagnostics = options.keepViews || options.timePasses;
        LightsBlock lights{};
        const bool supportsLocal = options.shadows != aether::ShadowMethod::Rhrc && !diagnostics &&
                                   plan.transferOn && settings.fog == aether::FogMode::Transfer &&
                                   plan.light.map.valid() && directLights(plan.light.map, products, lights);
        out.shadows = aether::selectShadows(options.shadows, supportsLocal, diagnostics);
        out.fallback = options.shadows != aether::ShadowMethod::Automatic && out.shadows != options.shadows;
        const bool local = out.shadows == aether::ShadowMethod::Local;
        const auto& display = options.display;
        const bool direct =
            display.target && display.overlay && display.directOverlay && !options.readBack && !diagnostics;
        out.plan = aether::planGpu(plan, 0, out.shadows, direct);
        s.prepare(out.plan);
        out.residentBytes = s.resident;
        if (!obstacles.shapes.empty()) {
            out.notes.push_back("obstacle shapes are not drawn on the GPU: give them as masks (" +
                                std::to_string(obstacles.shapes.size()) + " left out)");
        }
        out.notes.push_back(
            "medium and particles simulated on the CPU: the density history is uploaded; "
            "the medium's GPU step runs on its own (stepMedium), particleStep.comp not at all");

        const aether::GridMap& outMap = plan.composite.map;
        const aether::GridSize outSize = outMap.size;
        const bool transferPlanned = plan.transferOn && plan.light.map.valid() && s.texture("light");
        const bool hasEmission = !products.sources.empty() ||
                                 std::ranges::any_of(products.splats, [](const aether::FieldSplat& f) {
                                     return f.emission.peak() > 0;
                                 });
        out.pixelShadows = local && transferPlanned && canShadeFilm(options, products, obstacles, medium);
        const bool runTransfer = !out.pixelShadows && settings.fog == aether::FogMode::Transfer &&
                                 transferPlanned && (diagnostics || hasEmission);
        const bool reuse = options.reuseLighting && !diagnostics;
        auto& history = s.history;
        const bool oldHistory = history.valid && !options.cameraCut;
        history.valid = false;
        const bool oldLight = reuse && s.lightingValid;
        const bool oldMasks = reuse && s.masksValid;
        // Any partial or failed upload invalidates the previous contents.
        s.masksValid = s.lightingValid = false;
        const bool fog = settings.fog != aether::FogMode::None;
        out.reference.transferRan = runTransfer || out.pixelShadows;
        if (out.pixelShadows) {
            out.notes.push_back("local lighting: per-pixel box shadows in uniform fog");
        } else if (local) {
            out.notes.push_back("local lighting: direct disc shadows during playback");
        }

        // The grid the splats are drawn on: the transfer's, or (no transfer planned) the density's.
        aether::GridMap splatMap = out.pixelShadows ? aether::GridMap{} : plan.light.map;
        SDL_GPUTexture *emission = s.texture("emission"), *instant = s.texture("instant density"),
                       *occlusion = s.texture("occlusion");
        if (fog && !transferPlanned) {
            splatMap = plan.density.map;
            if (!(s.ambientSize == splatMap.size) || !s.ambientEmission) {
                const SDL_GPUTextureUsageFlags u =
                    SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
                s.ambientEmission = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, splatMap.size, u);
                s.ambientInstant = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16_FLOAT, splatMap.size, u);
                s.ambientOcclusion = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16_FLOAT, splatMap.size, u);
                s.ambientSize = splatMap.size;
            }
            emission = s.ambientEmission.get();
            instant = s.ambientInstant.get();
            occlusion = s.ambientOcclusion.get();
            out.notes.push_back("no transfer in the plan: the splats' density is drawn on the density grid");
        }
        const double splatCell = splatMap.valid() ? splatMap.cellWidth() : 1;

        // ---- What is uploaded: masks, the medium's density, the splats, the sprites, new atlases.
        std::vector<std::uint8_t> staging;
        std::vector<State::TextureUpload> textureUploads;
        const auto lightMask = out.pixelShadows ? aether::CoverageMask{} : obstacles.light;
        const bool maskChanged =
            s.uploadMask(lightMask, s.lightMask, staging, textureUploads, oldMasks, reuse);
        s.uploadMask(obstacles.front, s.frontMask, staging, textureUploads, oldMasks, reuse);
        s.uploadMask(obstacles.sky, s.skyMask, staging, textureUploads, oldMasks, reuse);
        s.uploadMask(obstacles.sun, s.sunMask, staging, textureUploads, oldMasks, reuse);
        for (const auto& region : textureUploads) {
            out.maskUploadBytes += region.size.cells();
        }
        const bool hasLightMask = !lightMask.empty(), hasFrontMask = !obstacles.front.empty();
        const aether::PlaneRect lightMaskArea =
            hasLightMask ? paddedArea(obstacles.light) : aether::PlaneRect{};
        const aether::PlaneRect frontMaskArea =
            hasFrontMask ? paddedArea(obstacles.front) : aether::PlaneRect{};

        bool hasDensity = false;
        aether::PlaneRect densityArea{};
        const auto* extra = options.extraSmoke;
        const bool combine = medium && extra && extra->hasSmoke() &&
                             extra->density().size == medium->density().size &&
                             extra->densityGrid().map.area == medium->densityGrid().map.area;
        if (medium && (medium->hasSmoke() || combine) && medium->density().size.cells() > 0 && fog) {
            const aether::GridSize size = medium->density().size;
            if (!s.densityTexture || !(s.densitySize == size)) {
                s.densityTexture =
                    s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16_FLOAT, size, SDL_GPU_TEXTUREUSAGE_SAMPLER);
                s.densitySize = size;
            }
            const std::uint32_t offset = std::uint32_t((staging.size() + 1) & ~std::size_t(1));
            staging.resize(offset + size.cells() * 2);
            auto* h = reinterpret_cast<std::uint16_t*>(staging.data() + offset);
            for (std::size_t k = 0; k < medium->density().cells.size(); ++k) {
                h[k] = toHalf(std::min(
                    std::max((medium->density().cells[k] + (combine ? extra->density().cells[k] : 0.f)) *
                                 options.smokeScale,
                             0.f),
                    options.smokeCeiling));
            }
            textureUploads.push_back({s.densityTexture.get(), offset, size});
            hasDensity = true;
            densityArea = medium->densityGrid().map.area;
        }

        // Splats: particles' (light, instant density, occlusion) and non-directional sources'.
        std::vector<SplatRecord> splats;
        std::vector<const aether::LightSource*> housings;
        if (fog && splatMap.valid()) {
            for (const aether::FieldSplat& f : products.splats) {
                const double r = std::max<double>(f.radius, splatCell / 2);
                const SpreadPoints n = spreadPoints(aether::SourceShape::Disc, r, {}, {}, {}, splatCell);
                const bool light = runTransfer && f.emission.peak() > 0;
                if (!light && !(f.density > 0) && !(f.occlusion > 0)) {
                    continue;
                }
                SplatRecord rec;
                rec.place = {float(f.centre.x), float(f.centre.y), float(r), 0};
                rec.shape = {0, 0, float(light ? n.n : 0), 0};
                rec.emission = {light ? f.emission.r : 0.f, light ? f.emission.g : 0.f,
                                light ? f.emission.b : 0.f, std::max(f.density, 0.f)};
                rec.cover = {std::clamp(f.occlusion, 0.f, 1.f), float(r), 0, 0};
                splats.push_back(rec);
            }
            if (runTransfer) {
                for (const aether::LightSource& src : products.sources) {
                    if (src.directional) {
                        housings.push_back(&src);
                        continue;
                    }
                    const aether::Rgb power = src.colour * float(std::max(src.intensity, 0.));
                    const SpreadPoints n =
                        spreadPoints(src.shape, src.radius, src.halfSize, src.position, src.to, splatCell);
                    SplatRecord rec;
                    const float kind = src.shape == aether::SourceShape::Box       ? 1.f
                                       : src.shape == aether::SourceShape::Segment ? 2.f
                                                                                   : 0.f;
                    rec.place = {float(src.position.x), float(src.position.y), float(src.radius), kind};
                    if (src.shape == aether::SourceShape::Box) {
                        rec.shape = {float(src.halfSize.x), float(src.halfSize.y), float(n.n),
                                     src.opaque ? 1.f : 0.f};
                    } else {
                        rec.shape = {float(src.to.x), float(src.to.y), float(n.n), src.opaque ? 1.f : 0.f};
                    }
                    rec.emission = {power.r, power.g, power.b, 0};
                    rec.cover = {0, 0, float(n.nx), float(n.ny)};
                    splats.push_back(rec);
                }
            }
        }
        if (housings.size() > std::size_t(maxHousings)) {
            out.notes.push_back(
                std::to_string(housings.size() - maxHousings) +
                " directional sources beyond the first 16 got no housing and no light on the GPU");
            housings.resize(maxHousings);
        }

        const aether::MediumSettings mediumSettings = medium ? medium->settings() : aether::MediumSettings{};
        const float atmosphere = medium ? float(mediumSettings.atmosphere) : 0.f;
        const float gradient = medium ? float(mediumSettings.atmosphereGradient) : 0.f;
        const float referenceY = medium ? float(mediumSettings.atmosphereReferenceY) : 0.f;
        InputsBlock inputs{};
        if (runTransfer) {
            const auto& tmap = plan.light.map;
            const auto tsize = tmap.size;
            InputsBlock& u = inputs;
            u.grid = {float(tmap.area.left), float(tmap.area.top), float(tmap.cellWidth()),
                      settings.thinKeep};
            u.size = {tsize.width, tsize.height, int(housings.size()), hasLightMask ? 1 : 0};
            u.densityArea = hasDensity ? rectOf(densityArea) : Vec4{0, 0, 0, 0};
            u.maskArea = hasLightMask ? rectOf(lightMaskArea) : Vec4{0, 0, 1, 1};
            u.medium = {atmosphere, gradient, referenceY, settings.look.sigmaPlane};
            const double cell = tmap.cellWidth();
            for (std::size_t k = 0; k < housings.size(); ++k) {
                const aether::LightSource& src = *housings[k];
                const auto [core, inner, outer, slit] = aether::housingOf(src, cell);
                const double half = std::clamp(src.apertureRad, 0., 2 * pi) / 2;
                // The core's cells, as emitDirectional counts them.
                int cells = 0;
                const WorldPoint lo = tmap.toCells({src.position.x - core, src.position.y - core});
                const WorldPoint hi = tmap.toCells({src.position.x + core, src.position.y + core});
                for (int j = std::max(0, int(std::floor(lo.y)));
                     j <= std::min(tsize.height - 1, int(std::floor(hi.y))); ++j) {
                    for (int i = std::max(0, int(std::floor(lo.x)));
                         i <= std::min(tsize.width - 1, int(std::floor(hi.x))); ++i) {
                        const WorldPoint c = tmap.cellCentre(i, j);
                        cells += std::hypot(c.x - src.position.x, c.y - src.position.y) <= core ? 1 : 0;
                    }
                }
                const WorldPoint at = tmap.toCells(src.position);
                const aether::Rgb power = src.colour * float(std::max(src.intensity, 0.));
                HousingBlock& h = u.housings[k];
                h.place = {float(src.position.x), float(src.position.y), float(inner), float(outer)};
                h.shape = {float(src.directionRad), float(half), float(core), float(cells)};
                h.power = {power.r, power.g, power.b, float(slit)};
                h.cell = cells > 0 ? IVec4{-1, -1, 0, 0}
                                   : IVec4{int(std::floor(at.x)), int(std::floor(at.y)), 0, 0};
            }
        }
        const bool cacheLight = reuse && runTransfer && !hasDensity;
        out.lightingReused = cacheLight && oldLight && !maskChanged && inputs == s.lastInputs &&
                             splats == s.lastSplats && lights == s.lastLights;
        if (cacheLight && !out.lightingReused) {
            s.lastInputs = inputs;
            s.lastLights = lights;
            s.lastSplats = splats;
        }
        if (out.lightingReused) {
            splats.clear();
        }

        // Sprites and ribbon segments, in the order of composition, with their draws.
        struct Item {
            aether::Layer layer;
            int order;
            aether::ResolutionGroup group;
            bool ribbon;
            std::size_t index;
        };
        std::vector<Item> items;
        items.reserve(products.sprites.size() + products.ribbons.size());
        for (std::size_t k = 0; k < products.sprites.size(); ++k) {
            const aether::SpriteInstance& sp = products.sprites[k];
            if (!sp.frame.visible || !(sp.size.x > 0) || !(sp.size.y > 0)) {
                continue;
            }
            // Enclose every rotation around the anchor. Only cull the sprite: an emitter outside
            // the picture can still illuminate it from the margin of the transfer grid.
            if (!sp.screen) {
                const double x = sp.size.x * std::max(std::abs(sp.anchor.x), std::abs(1. - sp.anchor.x));
                const double y = sp.size.y * std::max(std::abs(sp.anchor.y), std::abs(1. - sp.anchor.y));
                if (!outMap.area.expanded(x + y).contains(sp.position.x, sp.position.y)) {
                    continue;
                }
            }
            items.push_back({sp.layer, sp.order, sp.group, false, k});
        }
        for (std::size_t k = 0; k < products.ribbons.size(); ++k) {
            const aether::Ribbon& r = products.ribbons[k];
            if (r.points.size() >= 2 && r.widthM > 0) {
                items.push_back({r.layer, r.order, r.group, true, k});
            }
        }
        std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
            return a.layer != b.layer ? int(a.layer) < int(b.layer) : a.order < b.order;
        });
        const aether::GridMap softMap = plan.soft.map.valid() ? plan.soft.map : outMap;
        const aether::GridMap sharpMap = plan.sharp.map.valid() ? plan.sharp.map : outMap;
        const bool sharpDirect = sharpMap.size == outMap.size && sharpMap.area.left == outMap.area.left &&
                                 sharpMap.area.top == outMap.area.top &&
                                 sharpMap.area.right == outMap.area.right &&
                                 sharpMap.area.bottom == outMap.area.bottom;
        std::vector<SpriteRecord> sprites;
        sprites.reserve(items.size());
        BoundaryRows boundaries;
        struct Draw {
            std::uint32_t first = 0, count = 0;
            SDL_GPUTexture* atlas = nullptr;
            SDL_GPUSampler* sampler = nullptr;
        };
        struct Group {
            aether::Layer layer;
            std::vector<Draw> soft, sharp;
        };
        std::vector<Group> groups;
        std::vector<std::pair<std::uint64_t, AetherPicture>> newAtlases;
        const auto atlasOf = [&](const aether::SpriteInstance& sp, Vec4& a, Vec4& b) -> SDL_GPUTexture* {
            if (sp.texture < 0 || !sp.effect || !options.pictures ||
                std::size_t(sp.texture) >= sp.effect->textures.size()) {
                return nullptr;
            }
            AetherPicture pic = options.pictures(*sp.effect, sp.texture);
            if (pic.width <= 0 || pic.height <= 0 ||
                pic.texels.size() < std::size_t(pic.width) * std::size_t(pic.height)) {
                return nullptr;
            }
            const aether::TextureDef& def = sp.effect->textures[std::size_t(sp.texture)];
            const aether::FrameRect ra = aether::frameRect(def, sp.frame.a, {pic.width, pic.height});
            const aether::FrameRect rb = aether::frameRect(def, sp.frame.b, {pic.width, pic.height});
            a = {ra.u0, ra.v0, ra.u1, ra.v1};
            b = {rb.u0, rb.v0, rb.u1, rb.v1};
            auto it = s.atlases.find(pic.key);
            if (it == s.atlases.end()) {
                State::Atlas atlas;
                atlas.texture = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,
                                              {pic.width, pic.height}, SDL_GPU_TEXTUREUSAGE_SAMPLER);
                atlas.size = {pic.width, pic.height};
                it = s.atlases.emplace(pic.key, std::move(atlas)).first;
                newAtlases.emplace_back(pic.key, std::move(pic));
            }
            it->second.usedFrame = s.frames;
            return it->second.texture.get();
        };
        for (std::size_t begin = 0; begin < items.size();) {
            std::size_t end = begin;
            while (end < items.size() && items[end].layer == items[begin].layer &&
                   items[end].order == items[begin].order) {
                ++end;
            }
            Group group{items[begin].layer, {}, {}};
            const float cut = hasFrontMask && items[begin].layer != aether::Layer::Front ? 1.f : 0.f;
            for (const aether::ResolutionGroup kind :
                 {aether::ResolutionGroup::Soft, aether::ResolutionGroup::Sharp}) {
                std::vector<Draw>& draws = kind == aether::ResolutionGroup::Soft ? group.soft : group.sharp;
                for (std::size_t k = begin; k < end; ++k) {
                    if (items[k].group != kind) {
                        continue;
                    }
                    SDL_GPUTexture* atlas = nullptr;
                    SDL_GPUSampler* sampler = s.linear.get();
                    const std::uint32_t first = std::uint32_t(sprites.size());
                    if (items[k].ribbon) {
                        const aether::Ribbon& r = products.ribbons[items[k].index];
                        const double soft =
                            (kind == aether::ResolutionGroup::Soft ? softMap : sharpMap).cellWidth();
                        aether::Rgba colour = r.colour;
                        if (r.blend == aether::Blend::Additive) {
                            colour.a = 0;
                        }
                        const auto way = [&](std::size_t p) {
                            const double x = r.points[p + 1].x - r.points[p].x,
                                         y = r.points[p + 1].y - r.points[p].y, len = std::hypot(x, y);
                            return len > 0 ? WorldPoint{x / len, y / len} : WorldPoint{};
                        };
                        // Two segments part along the line that halves the angle between them, so that a bend
                        // is neither covered twice nor left open: the normal of that line, along the ribbon.
                        // (straight back: each ends square)
                        const auto parting = [&](std::size_t p, std::size_t own) {
                            const WorldPoint before = way(p - 1), after = way(p);
                            const double x = before.x + after.x, y = before.y + after.y,
                                         len = std::hypot(x, y);
                            return len > 1e-3 ? WorldPoint{x / len, y / len} : way(own);
                        };
                        for (std::size_t p = 0; p + 1 < r.points.size(); ++p) {
                            SpriteRecord rec;
                            rec.placement = {float(r.points[p].x), float(r.points[p].y),
                                             float(r.points[p + 1].x), float(r.points[p + 1].y)};
                            const float fa = p < r.fade.size() ? r.fade[p] : 1.f;
                            const float fb = p + 1 < r.fade.size() ? r.fade[p + 1] : 1.f;
                            rec.turn = {float(r.widthM / 2), float(soft), fa, fb};
                            rec.colour = {colour.r, colour.g, colour.b, colour.a};
                            rec.cellA = {p == 0 ? 1.f : 0.f, p + 2 == r.points.size() ? 1.f : 0.f, r.softness,
                                         0};
                            const WorldPoint na = p == 0 ? WorldPoint{} : parting(p, p),
                                             nb = p + 2 == r.points.size() ? WorldPoint{} : parting(p + 1, p);
                            rec.cellB = {float(na.x), float(na.y), float(nb.x), float(nb.y)};
                            rec.flags = {2, 1, cut, 0};
                            sprites.push_back(rec);
                        }
                    } else {
                        const aether::SpriteInstance& sp = products.sprites[items[k].index];
                        WorldPoint position = sp.position, size = sp.size;
                        if (sp.screen) {
                            position = outMap.toPlane(position);
                            size = {sp.size.x * outMap.cellWidth(), sp.size.y * outMap.cellHeight()};
                        }
                        SpriteRecord rec;
                        rec.placement = {float(position.x), float(position.y), float(size.x), float(size.y)};
                        const float blendB =
                            sp.frame.b == sp.frame.a ? 0.f : std::clamp(sp.frame.blend, 0.f, 1.f);
                        rec.turn = {sp.rotationRad, float(sp.anchor.x), float(sp.anchor.y), blendB};
                        aether::Rgba colour = sp.colour;
                        if (sp.blend == aether::Blend::Additive) {
                            colour.a = 0;
                        }
                        rec.colour = {colour.r, colour.g, colour.b, colour.a};
                        atlas = atlasOf(sp, rec.cellA, rec.cellB);
                        if (atlas && sp.effect->textures[std::size_t(sp.texture)].sharp) {
                            sampler = s.nearest.get();
                        }
                        rec.flags = {atlas ? 1.f : 0.f, sp.bloomScale, cut, boundaries.add(sp.boundary)};
                        sprites.push_back(rec);
                    }
                    const std::uint32_t count = std::uint32_t(sprites.size()) - first;
                    if (count == 0) {
                        continue;
                    }
                    if (!draws.empty() && draws.back().atlas == atlas && draws.back().sampler == sampler &&
                        draws.back().first + draws.back().count == first) {
                        draws.back().count += count;
                    } else {
                        draws.push_back({first, count, atlas, sampler});
                    }
                }
            }
            if (!group.soft.empty() || !group.sharp.empty()) {
                groups.push_back(std::move(group));
            }
            begin = end;
        }
        // Atlases not used for a while go (a changed picture gets a new key).
        for (auto it = s.atlases.begin(); it != s.atlases.end();) {
            it = s.frames - it->second.usedFrame > 120 ? s.atlases.erase(it) : std::next(it);
        }

        // Staging: masks and density first (already in `staging`), then atlases, then the two lists.
        std::vector<std::pair<SDL_GPUTexture*, std::pair<std::uint32_t, aether::GridSize>>> atlasUploads;
        for (const auto& [key, pic] : newAtlases) {
            const std::uint32_t offset = std::uint32_t((staging.size() + 7) & ~std::size_t(7));
            staging.resize(offset + std::size_t(pic.width) * std::size_t(pic.height) * 8);
            auto* h = reinterpret_cast<std::uint16_t*>(staging.data() + offset);
            for (std::size_t k = 0; k < std::size_t(pic.width) * std::size_t(pic.height); ++k) {
                const aether::Rgba& c = pic.texels[k];
                h[4 * k] = toHalf(c.r);
                h[4 * k + 1] = toHalf(c.g);
                h[4 * k + 2] = toHalf(c.b);
                h[4 * k + 3] = toHalf(c.a);
            }
            atlasUploads.push_back({s.atlases.at(key).texture.get(), {offset, {pic.width, pic.height}}});
        }
        SDL_Rect dirty{};
        std::uint32_t backdropOffset = 0;
        const bool updateBackdrop =
            display.target && !display.overlay && display.backdrop && display.backdrop != s.lastBackdrop;
        if (updateBackdrop) {
            const auto& image = *display.backdrop;
            if (image.size != outSize || image.cells.size() != outSize.cells()) {
                throw std::runtime_error("the display backdrop must match the composite grid");
            }
            const auto* old =
                s.lastBackdrop && s.lastBackdrop->size == outSize ? s.lastBackdrop->cells.data() : nullptr;
            dirty = changedPixels(image.cells.data(), old, outSize.width, outSize.height);
            s.lastBackdrop.reset(); // only remember the upload once its fence has signalled
            if (s.backdropSize != outSize) {
                s.backdrop = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, outSize,
                                           SDL_GPU_TEXTUREUSAGE_SAMPLER);
                s.backdropSize = outSize;
            }
            if (dirty.w) {
                backdropOffset = std::uint32_t((staging.size() + 7) & ~std::size_t(7));
                staging.resize(backdropOffset + std::size_t(dirty.w) * std::size_t(dirty.h) * 8);
                auto* h = reinterpret_cast<std::uint16_t*>(staging.data() + backdropOffset);
                for (int j = dirty.y; j < dirty.y + dirty.h; ++j) {
                    for (int i = dirty.x; i < dirty.x + dirty.w; ++i) {
                        const auto& c = image.at(i, j);
                        *h++ = toHalf(c.r);
                        *h++ = toHalf(c.g);
                        *h++ = toHalf(c.b);
                        *h++ = toHalf(1.f);
                    }
                }
            }
        }
        const auto appendBytes = [&](const void* data, std::size_t bytes) {
            const std::uint32_t offset = std::uint32_t((staging.size() + 15) & ~std::size_t(15));
            staging.resize(offset + bytes);
            if (bytes) {
                std::memcpy(staging.data() + offset, data, bytes);
            }
            return offset;
        };
        const std::uint32_t splatsAt = appendBytes(splats.data(), splats.size() * sizeof(SplatRecord));
        // Append one radial distance table per burst to the same storage buffer.
        // The shader addresses rows of four floats after the six-row sprite records.
        if (!boundaries.rows.empty()) {
            for (auto& sprite : sprites) {
                if (sprite.flags.w > 0) {
                    sprite.flags.w += float(sprites.size() * sizeof(SpriteRecord) / sizeof(Vec4));
                }
            }
        }
        const std::uint32_t spritesAt = appendBytes(sprites.data(), sprites.size() * sizeof(SpriteRecord));
        appendBytes(boundaries.rows.data(), boundaries.rows.size() * sizeof(Vec4));
        const std::uint32_t splatBytes = std::uint32_t(splats.size() * sizeof(SplatRecord));
        const std::uint32_t spriteBytes = std::uint32_t(staging.size() - spritesAt);
        if (!s.splats || s.splatBytes < splatBytes) {
            s.splatBytes = std::max<std::uint32_t>(splatBytes * 2, 4096);
            s.splats = s.makeBuffer(s.splatBytes, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
        }
        if (!s.sprites || s.spriteBytes < spriteBytes) {
            s.spriteBytes = std::max<std::uint32_t>(spriteBytes * 2, 4096);
            s.sprites = s.makeBuffer(s.spriteBytes, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
        }
        if (!s.upload || s.uploadBytes < staging.size()) {
            s.uploadBytes = std::uint32_t(std::max<std::size_t>(staging.size() * 2, 1 << 16));
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            info.size = s.uploadBytes;
            s.upload = TransferBuffer(SDL_CreateGPUTransferBuffer(device, &info), {device});
            if (!s.upload) {
                throw std::runtime_error(std::string("make the upload buffer: ") + SDL_GetError());
            }
        }
        if (!staging.empty()) {
            void* mapped = SDL_MapGPUTransferBuffer(device, s.upload.get(), true);
            if (!mapped) {
                throw std::runtime_error(std::string("map the upload buffer: ") + SDL_GetError());
            }
            std::memcpy(mapped, staging.data(), staging.size());
            SDL_UnmapGPUTransferBuffer(device, s.upload.get());
        }
        const auto recordUploads = [&](SDL_GPUCommandBuffer* cmd) {
            if (staging.empty()) {
                return;
            }
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            const auto textureUpload = [&](SDL_GPUTexture* t, std::uint32_t offset, aether::GridSize size,
                                           int x = 0, int y = 0) {
                SDL_GPUTextureTransferInfo from{};
                from.transfer_buffer = s.upload.get();
                from.offset = offset;
                from.pixels_per_row = Uint32(size.width);
                from.rows_per_layer = Uint32(size.height);
                SDL_GPUTextureRegion to{};
                to.texture = t;
                to.x = Uint32(x);
                to.y = Uint32(y);
                to.w = Uint32(size.width);
                to.h = Uint32(size.height);
                to.d = 1;
                SDL_UploadToGPUTexture(copy, &from, &to, false);
            };
            for (const auto& region : textureUploads) {
                textureUpload(region.texture, region.offset, region.size, region.x, region.y);
            }
            for (const auto& [t, at] : atlasUploads) {
                textureUpload(t, at.first, at.second);
            }
            if (dirty.w) {
                textureUpload(s.backdrop.get(), backdropOffset, {dirty.w, dirty.h}, dirty.x, dirty.y);
            }
            const auto bufferUpload = [&](SDL_GPUBuffer* b, std::uint32_t offset, std::uint32_t bytes) {
                if (!bytes) {
                    return;
                }
                SDL_GPUTransferBufferLocation from{};
                from.transfer_buffer = s.upload.get();
                from.offset = offset;
                SDL_GPUBufferRegion to{};
                to.buffer = b;
                to.size = bytes;
                SDL_UploadToGPUBuffer(copy, &from, &to, false);
            };
            bufferUpload(s.splats.get(), splatsAt, splatBytes);
            bufferUpload(s.sprites.get(), spritesAt, spriteBytes);
            SDL_EndGPUCopyPass(copy);
        };

        // ---- The passes, as steps that record into a command buffer.
        struct Step {
            std::string name;
            std::function<void(SDL_GPUCommandBuffer*)> record;
            int dispatches = 0;
        };
        std::vector<Step> steps;
        SDL_GPUTexture* lightMaskTex = hasLightMask ? s.lightMask.texture.get() : s.zeroR8.get();
        SDL_GPUTexture* frontMaskTex = hasFrontMask ? s.frontMask.texture.get() : s.zeroR8.get();
        SDL_GPUTexture* densityTex = hasDensity ? s.densityTexture.get() : s.zeroR8.get();
        SDL_GPUSampler* lin = s.linear.get();
        const auto bind = [&](SDL_GPUTexture* t, SDL_GPUSampler* smp = nullptr) {
            SDL_GPUTextureSamplerBinding b{};
            b.texture = t;
            b.sampler = smp ? smp : lin;
            return b;
        };

        if (fog && splatMap.valid() && !out.lightingReused) {
            const aether::GridMap map = splatMap;
            steps.push_back(
                {"splats",
                 [&, map](SDL_GPUCommandBuffer* cmd) {
                     std::array<SDL_GPUColorTargetInfo, 3> targets{};
                     SDL_GPUTexture* list[3] = {emission, instant, occlusion};
                     for (int k = 0; k < 3; ++k) {
                         targets[std::size_t(k)].texture = list[k];
                         targets[std::size_t(k)].load_op = SDL_GPU_LOADOP_CLEAR;
                         targets[std::size_t(k)].store_op = SDL_GPU_STOREOP_STORE;
                     }
                     SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, targets.data(), 3, nullptr);
                     if (!splats.empty()) {
                         const GridBlock grid{rectOf(map.area), {float(map.cellWidth()), 0, 0, 0}};
                         SDL_PushGPUVertexUniformData(cmd, 0, &grid, sizeof grid);
                         SDL_PushGPUFragmentUniformData(cmd, 0, &grid, sizeof grid);
                         SDL_BindGPUGraphicsPipeline(pass, s.splat.get());
                         SDL_GPUBuffer* b = s.splats.get();
                         SDL_BindGPUVertexStorageBuffers(pass, 0, &b, 1);
                         SDL_BindGPUFragmentStorageBuffers(pass, 0, &b, 1);
                         SDL_DrawGPUPrimitives(pass, 4, Uint32(splats.size()), 0, 0);
                     }
                     SDL_EndGPURenderPass(pass);
                 },
                 splats.empty() ? 0 : 1});
        }

        SDL_GPUTexture* lightTex = runTransfer ? s.texture("light") : nullptr;
        if (runTransfer && !out.lightingReused) {
            const aether::GridMap tmap = plan.light.map;
            const aether::GridSize tsize = tmap.size;
            SDL_GPUTexture* transmittance = s.texture("transmittance");
            SDL_GPUTexture* coverage = s.texture("coverage");
            steps.push_back(
                {"inputs",
                 [&, tsize, transmittance, coverage](SDL_GPUCommandBuffer* cmd) {
                     const InputsBlock& u = inputs;
                     const std::array<SDL_GPUStorageTextureReadWriteBinding, 3> rw{
                         SDL_GPUStorageTextureReadWriteBinding{emission, 0, 0, false, 0, 0, 0},
                         SDL_GPUStorageTextureReadWriteBinding{transmittance, 0, 0, false, 0, 0, 0},
                         SDL_GPUStorageTextureReadWriteBinding{coverage, 0, 0, false, 0, 0, 0}};
                     SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, rw.data(), 3, nullptr, 0);
                     SDL_BindGPUComputePipeline(pass, s.inputs.get());
                     const std::array samplers{bind(densityTex), bind(instant), bind(occlusion),
                                               bind(lightMaskTex)};
                     SDL_BindGPUComputeSamplers(pass, 0, samplers.data(), 4);
                     SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof u);
                     SDL_DispatchGPUCompute(pass, Uint32((tsize.width + 7) / 8),
                                            Uint32((tsize.height + 7) / 8), 1);
                     SDL_EndGPUComputePass(pass);
                 },
                 1});

            if (local) {
                steps.push_back(
                    {"local lights",
                     [&, tsize, transmittance](SDL_GPUCommandBuffer* cmd) {
                         const SDL_GPUStorageTextureReadWriteBinding rw{lightTex, 0, 0, false, 0, 0, 0};
                         SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, &rw, 1, nullptr, 0);
                         SDL_BindGPUComputePipeline(pass, s.local.get());
                         const auto sampler = bind(transmittance);
                         SDL_BindGPUComputeSamplers(pass, 0, &sampler, 1);
                         SDL_PushGPUComputeUniformData(cmd, 0, &lights, sizeof lights);
                         SDL_DispatchGPUCompute(pass, Uint32((tsize.width + 7) / 8),
                                                Uint32((tsize.height + 7) / 8), 1);
                         SDL_EndGPUComputePass(pass);
                     },
                     1});
            }
        }
        if (runTransfer && !out.lightingReused && !local) {
            const aether::GridMap tmap = plan.light.map;
            const aether::GridSize tsize = tmap.size;
            SDL_GPUTexture* transmittance = s.texture("transmittance");
            SDL_GPUBuffer* upBuf = s.buffer("transfer up levels");
            SDL_GPUBuffer* downA = s.buffer("transfer down A");
            SDL_GPUBuffer* downB = s.buffer("transfer down B");
            bool lightWritten = false;
            for (int o = 0; o < 2; ++o) {
                const int main = o == 0 ? tsize.width : tsize.height;
                const int cross = o == 0 ? tsize.height : tsize.width;
                const auto axisPlan = aether::transferMemory(main, cross);
                const int n = axisPlan.mainLength, rows = axisPlan.crossLength;
                if (n == 1 || cross <= 0) {
                    continue;
                }
                const std::string axis = o == 0 ? " x" : " y";
                const auto records = [main, rows](int m) { return aether::transferLevel(main, rows, m); };
                const int flag = o == 0 ? 0 : 1;
                steps.push_back(
                    {"leaves" + axis,
                     [&, rows, main, cross, flag, upBuf, transmittance, records](SDL_GPUCommandBuffer* cmd) {
                         const auto leaves = records(1).upRecords;
                         const RhrcBlock u{{int(leaves), rows, main, cross}, {flag, 0, 0, 0}, {}};
                         const SDL_GPUStorageBufferReadWriteBinding rw{upBuf, false, 0, 0, 0};
                         SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, nullptr, 0, &rw, 1);
                         SDL_BindGPUComputePipeline(pass, s.leaves.get());
                         const std::array samplers{bind(emission), bind(transmittance)};
                         SDL_BindGPUComputeSamplers(pass, 0, samplers.data(), 2);
                         SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof(IVec4) * 2);
                         SDL_DispatchGPUCompute(pass, Uint32((leaves + 63) / 64), 1, 1);
                         SDL_EndGPUComputePass(pass);
                     },
                     1});
                // Compact levels are contiguous. Walk the offsets forward when writing, then
                // backward when reading, without allocating an offset table for each axis.
                steps.push_back(
                    {"up" + axis,
                     [&, n, rows, upBuf, records](SDL_GPUCommandBuffer* cmd) {
                         std::uint64_t offset = 0;
                         for (int m = 1; 2 * m < n; m *= 2) {
                             const auto parent = records(2 * m);
                             const auto next = offset + records(m).upRecords;
                             const RhrcBlock u{{int(parent.upRecords), rows, m, parent.blocks},
                                               {int(offset), int(next), 0, 0},
                                               {}};
                             offset = next;
                             const SDL_GPUStorageBufferReadWriteBinding rw{upBuf, false, 0, 0, 0};
                             SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, nullptr, 0, &rw, 1);
                             SDL_BindGPUComputePipeline(pass, s.up.get());
                             SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof(IVec4) * 2);
                             SDL_DispatchGPUCompute(pass, Uint32((parent.upRecords + 63) / 64), 1, 1);
                             SDL_EndGPUComputePass(pass);
                         }
                     },
                     axisPlan.levels - 1});
                steps.push_back(
                    {"down" + axis,
                     [&, n, rows, axisPlan, upBuf, downA, downB, records](SDL_GPUCommandBuffer* cmd) {
                         auto offset = axisPlan.upRecords;
                         int level = axisPlan.levels - 1;
                         for (int m = n / 2; m >= 1; m /= 2, --level) {
                             // Levels 1, 4, 16 ... go to A, 2, 8, 32 ... to B; the parent is in the other
                             // one.
                             SDL_GPUBuffer* child = level % 2 == 0 ? downA : downB;
                             SDL_GPUBuffer* parent = level % 2 == 0 ? downB : downA;
                             const bool top = 2 * m == n;
                             const auto size = records(m);
                             offset -= size.upRecords;
                             const RhrcBlock u{
                                 {n, rows, m, top ? 1 : 0}, {int(offset), int(size.downRecords), 0, 0}, {}};
                             const SDL_GPUStorageBufferReadWriteBinding rw{child, false, 0, 0, 0};
                             SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, nullptr, 0, &rw, 1);
                             SDL_BindGPUComputePipeline(pass, s.down.get());
                             SDL_GPUBuffer* reads[2] = {upBuf, parent};
                             SDL_BindGPUComputeStorageBuffers(pass, 0, reads, 2);
                             SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof(IVec4) * 2);
                             SDL_DispatchGPUCompute(pass, Uint32((size.downRecords + 63) / 64), 1, 1);
                             SDL_EndGPUComputePass(pass);
                         }
                     },
                     axisPlan.levels});
                const int add = lightWritten ? 1 : 0;
                lightWritten = true;
                steps.push_back(
                    {"resolve" + axis,
                     [&, n, rows, flag, add, downA, tsize, tmap](SDL_GPUCommandBuffer* cmd) {
                         const RhrcBlock u{{n, rows, tsize.width, tsize.height},
                                           {flag, add, 0, 0},
                                           {float(1 / tmap.cellWidth()), 0, 0, 0}};
                         const SDL_GPUStorageTextureReadWriteBinding rw{lightTex, 0, 0, false, 0, 0, 0};
                         SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, &rw, 1, nullptr, 0);
                         SDL_BindGPUComputePipeline(pass, s.resolve.get());
                         SDL_GPUBuffer* reads[1] = {downA};
                         SDL_BindGPUComputeStorageBuffers(pass, 0, reads, 1);
                         SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof u);
                         SDL_DispatchGPUCompute(pass, Uint32((tsize.width + 7) / 8),
                                                Uint32((tsize.height + 7) / 8), 1);
                         SDL_EndGPUComputePass(pass);
                     },
                     1});
            }
            if (!lightWritten) {
                lightTex = nullptr; // no orientation exchanges anything: no light (as on the CPU)
                out.notes.push_back("the transfer grid is a single line: no light is exchanged");
            }
        }

        // Preserve the raw transfer for the cache. Only the film uses the filtered light.
        SDL_GPUTexture* filmLight = lightTex;
        const bool stabilize =
            options.temporal && !diagnostics && !local && lightTex &&
            !std::ranges::any_of(products.sources, [](const auto& source) { return source.id >> 63; }) &&
            !std::ranges::any_of(products.splats,
                                 [](const auto& splat) { return splat.emission.peak() > 0; });
        bool wroteHistory = false;
        if (stabilize) {
            const auto size = splatMap.size;
            const auto& prior = history.map;
            const bool sameSize = prior.size == size;
            if (!sameSize || !history.previous || !history.next) {
                const auto usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
                history.previous = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, size, usage);
                history.next = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, size, usage);
            }
            // Once motion stops, return to the exact result. A further cache hit needs no pass.
            if (!out.lightingReused || !oldHistory || history.blended) {
                IVec4 shift{};
                if (oldHistory && !out.lightingReused && sameSize &&
                    history.lights == products.sources.size() &&
                    std::abs(prior.cellWidth() / splatMap.cellWidth() - 1) < 1e-6 &&
                    std::abs(prior.cellHeight() / splatMap.cellHeight() - 1) < 1e-6) {
                    const auto delta = prior.toCells({splatMap.area.left, splatMap.area.top});
                    if (std::abs(delta.x) < size.width * .25 && std::abs(delta.y) < size.height * .25 &&
                        std::abs(delta.x - std::round(delta.x)) < .001 &&
                        std::abs(delta.y - std::round(delta.y)) < .001) {
                        shift = {int(std::round(delta.x)), int(std::round(delta.y)), 1, 0};
                        out.temporalApplied = true;
                    }
                }
                wroteHistory = true;
                filmLight = history.next.get();
                steps.push_back(
                    {"temporal",
                     [&, size, shift](SDL_GPUCommandBuffer* cmd) {
                         const SDL_GPUStorageTextureReadWriteBinding rw{filmLight, 0, 0, false, 0, 0, 0};
                         SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, &rw, 1, nullptr, 0);
                         SDL_BindGPUComputePipeline(pass, s.temporal.get());
                         const std::array samplers{
                             bind(lightTex), bind(s.texture("coverage")),
                             bind(out.temporalApplied ? history.previous.get() : s.zeroRgba.get())};
                         SDL_BindGPUComputeSamplers(pass, 0, samplers.data(), 3);
                         SDL_PushGPUComputeUniformData(cmd, 0, &shift, sizeof shift);
                         SDL_DispatchGPUCompute(pass, Uint32((size.width + 7) / 8),
                                                Uint32((size.height + 7) / 8), 1);
                         SDL_EndGPUComputePass(pass);
                     },
                     1});
            }
            out.residentBytes += 16 * size.cells();
        } else if (history.previous && (!options.temporal || !lightTex || local)) {
            history = {};
        } else if (history.previous) {
            out.residentBytes += 16 * history.map.size.cells();
        }

        SDL_GPUTexture* filmTex = s.texture("film");
        if (fog && filmTex) {
            steps.push_back(
                {"film",
                 [&](SDL_GPUCommandBuffer* cmd) {
                     LookBlock u{};
                     u.visible = rectOf(outMap.area);
                     u.densityArea = hasDensity ? rectOf(densityArea) : Vec4{0, 0, 0, 0};
                     u.transferArea = splatMap.valid() ? rectOf(splatMap.area) : Vec4{0, 0, 0, 0};
                     u.lightMaskArea = hasLightMask ? rectOf(lightMaskArea) : Vec4{0, 0, 0, 0};
                     u.frontMaskArea = hasFrontMask ? rectOf(frontMaskArea) : Vec4{0, 0, 0, 0};
                     u.skyArea = obstacles.sky.empty() ? Vec4{} : rectOf(paddedArea(obstacles.sky));
                     u.sunArea = obstacles.sun.empty() ? Vec4{} : rectOf(paddedArea(obstacles.sun));
                     u.sunlight = {obstacles.sunlight.r, obstacles.sunlight.g, obstacles.sunlight.b, 0};
                     const aether::FogLook& look = settings.look;
                     u.view = {look.sigmaView, look.depthM, look.scatterGain, settings.edges.sharpness};
                     u.ambient = {look.ambient.r, look.ambient.g, look.ambient.b, 0};
                     u.scatter = {look.scatterColour.r, look.scatterColour.g, look.scatterColour.b, 0};
                     u.atmosphere = {atmosphere, gradient, referenceY, lightTex ? 1.f : 0.f};
                     const aether::GridSize ts = splatMap.valid() ? splatMap.size : aether::GridSize{1, 1};
                     u.grids = {ts.width, ts.height, 0, 0};
                     if (out.pixelShadows) {
                         filmShadows(u, products, *options.shadowBoxes, float(outMap.cellWidth()),
                                     look.sigmaPlane * std::max(atmosphere, 0.f));
                     }
                     if (lightTex && !out.pixelShadows) {
                         const auto mouths = aether::beamMouths(products.sources, plan.light.map,
                                                                look.sigmaPlane * std::max(atmosphere, 0.f));
                         u.counts.x = int(std::min(mouths.size(), u.mouths.size()));
                         for (std::size_t k = 0; k < std::size_t(u.counts.x); ++k) {
                             u.mouths[k] = filmMouth(mouths[k]);
                         }
                     }
                     SDL_GPUColorTargetInfo target{};
                     target.texture = filmTex;
                     target.load_op = SDL_GPU_LOADOP_CLEAR;
                     target.store_op = SDL_GPU_STOREOP_STORE;
                     SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
                     SDL_BindGPUGraphicsPipeline(pass, s.film.get());
                     SDL_GPUTexture* coverageTex = lightTex ? s.texture("coverage") : s.zeroR8.get();
                     const std::array samplers{
                         bind(densityTex),
                         bind(splatMap.valid() ? instant : s.zeroR8.get()),
                         bind(filmLight ? filmLight : s.zeroRgba.get()),
                         bind(coverageTex),
                         bind(lightMaskTex),
                         bind(frontMaskTex),
                         bind(obstacles.sky.empty() ? s.zeroR8.get() : s.skyMask.texture.get()),
                         bind(obstacles.sun.empty() ? s.zeroR8.get() : s.sunMask.texture.get())};
                     SDL_BindGPUFragmentSamplers(pass, 0, samplers.data(), 8);
                     SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
                     SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                     SDL_EndGPURenderPass(pass);
                 },
                 1});
        }

        SDL_GPUTexture* compositeTex = direct ? display.target : s.texture("composite");
        SDL_GPUTexture* bloomTex = s.texture("bloom");
        SDL_GPUTexture* softTex = s.texture("soft");
        SDL_GPUTexture* softBloomTex = s.texture("soft bloom");
        SDL_GPUTexture* sharpTex = sharpDirect ? nullptr : s.texture("sharp");
        SDL_GPUTexture* sharpBloomTex = sharpDirect ? nullptr : s.texture("sharp bloom");
        int layerDraws = 0;
        bool splitFilm = false;
        for (const Group& g : groups) {
            layerDraws += int(g.soft.size() + g.sharp.size());
            layerDraws += int(!g.soft.empty()) + int(!g.sharp.empty() && !sharpDirect);
            splitFilm |= g.layer == aether::Layer::Inside;
        }
        layerDraws += fog && filmTex ? (splitFilm ? 2 : 1) : 0;
        steps.push_back(
            {"layers",
             [&](SDL_GPUCommandBuffer* cmd) {
                 const auto frontMap = [&](const aether::GridMap& target) {
                     if (!hasFrontMask) {
                         return Vec4{0, 0, 0, 0};
                     }
                     // target uv -> plane -> front mask uv
                     return Vec4{float(target.area.width() / frontMaskArea.width()),
                                 float(target.area.height() / frontMaskArea.height()),
                                 float((target.area.left - frontMaskArea.left) / frontMaskArea.width()),
                                 float((target.area.top - frontMaskArea.top) / frontMaskArea.height())};
                 };
                 const auto drawSprites = [&](SDL_GPURenderPass* pass, const std::vector<Draw>& draws,
                                              const aether::GridMap& target) {
                     SDL_BindGPUGraphicsPipeline(pass, (direct ? s.spriteOverlay : s.sprite).get());
                     SDL_GPUBuffer* b = s.sprites.get();
                     SDL_BindGPUVertexStorageBuffers(pass, 0, &b, 1);
                     SDL_BindGPUFragmentStorageBuffers(pass, 0, &b, 1);
                     const Vec4 fm = frontMap(target);
                     SDL_PushGPUFragmentUniformData(cmd, 0, &fm, sizeof fm);
                     for (const Draw& d : draws) {
                         const TargetBlock t{rectOf(target.area), {int(d.first), 0, 0, 0}};
                         SDL_PushGPUVertexUniformData(cmd, 0, &t, sizeof t);
                         const std::array samplers{bind(d.atlas ? d.atlas : s.zeroRgba.get(), d.sampler),
                                                   bind(frontMaskTex)};
                         SDL_BindGPUFragmentSamplers(pass, 0, samplers.data(), 2);
                         SDL_DrawGPUPrimitives(pass, 4, d.count, 0, 0);
                     }
                 };
                 SDL_GPUTexture* layerTarget = compositeTex;
                 const auto beginOutput = [&](bool clear) {
                     std::array<SDL_GPUColorTargetInfo, 2> t{};
                     t[0].texture = layerTarget;
                     t[1].texture = bloomTex;
                     for (SDL_GPUColorTargetInfo& c : t) {
                         c.load_op = clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
                         c.store_op = SDL_GPU_STOREOP_STORE;
                     }
                     return SDL_BeginGPURenderPass(cmd, t.data(), direct ? 1 : 2, nullptr);
                 };
                 const auto compositeOnto = [&](SDL_GPURenderPass* pass, int mode, SDL_GPUTexture* a,
                                                SDL_GPUTexture* b, const aether::GridMap& from) {
                     LayerBlock u{};
                     u.mode = {mode, 0, 0, 0};
                     u.look = {settings.look.bloomScale, 0, 0, 0};
                     u.groupMap = {float(outMap.area.width() / from.area.width()),
                                   float(outMap.area.height() / from.area.height()),
                                   float((outMap.area.left - from.area.left) / from.area.width()),
                                   float((outMap.area.top - from.area.top) / from.area.height())};
                     SDL_BindGPUGraphicsPipeline(pass, (direct ? s.compositeOverlay : s.composite).get());
                     const auto film = bind(fog && filmTex ? filmTex : s.zeroRgba.get());
                     const std::array samplers{bind(a ? a : s.zeroRgba.get()),
                                               direct ? film : bind(b ? b : s.zeroRgba.get()), film};
                     SDL_BindGPUFragmentSamplers(pass, 0, samplers.data(), direct ? 2 : 3);
                     SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
                     SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                 };
                 SDL_GPURenderPass* output = beginOutput(true);
                 int filmHalves = 0; // 1 after the back half, 2 after the front half
                 const auto filmUpTo = [&](aether::Layer layer) {
                     // The back half goes on before Inside elements, the front half before Front ones.
                     const int wanted = layer == aether::Layer::Behind   ? 0
                                        : layer == aether::Layer::Inside ? 1
                                                                         : 2;
                     if (filmHalves == 0 && wanted == 2) {
                         if (fog && filmTex) {
                             compositeOnto(output, 3, nullptr, nullptr, outMap);
                         }
                         filmHalves = 2;
                     }
                     while (filmHalves < wanted) {
                         ++filmHalves;
                         if (fog && filmTex) {
                             compositeOnto(output, filmHalves, nullptr, nullptr, outMap);
                         }
                     }
                 };
                 // The complete film belongs to the rear image. Switch only after its second half.
                 // Also clear the foreground if all front sprites were culled this frame.
                 const auto startFront = [&] {
                     filmUpTo(aether::Layer::Front);
                     if (display.overlay && display.foreground && layerTarget == compositeTex) {
                         SDL_EndGPURenderPass(output);
                         layerTarget = display.foreground;
                         output = beginOutput(true);
                     }
                 };
                 for (const Group& g : groups) {
                     if (g.layer == aether::Layer::Front) {
                         startFront();
                     } else {
                         filmUpTo(g.layer);
                     }
                     for (int part = 0; part < 2; ++part) {
                         const std::vector<Draw>& draws = part == 0 ? g.soft : g.sharp;
                         if (draws.empty()) {
                             continue;
                         }
                         if (part == 1 && sharpDirect) {
                             drawSprites(output, draws, outMap);
                             continue;
                         }
                         SDL_GPUTexture* colour = part == 0 ? softTex : sharpTex;
                         SDL_GPUTexture* bloom = part == 0 ? softBloomTex : sharpBloomTex;
                         const aether::GridMap& map = part == 0 ? softMap : sharpMap;
                         SDL_EndGPURenderPass(output);
                         std::array<SDL_GPUColorTargetInfo, 2> t{};
                         t[0].texture = colour;
                         t[1].texture = bloom;
                         for (SDL_GPUColorTargetInfo& c : t) {
                             c.load_op = SDL_GPU_LOADOP_CLEAR;
                             c.store_op = SDL_GPU_STOREOP_STORE;
                         }
                         SDL_GPURenderPass* group =
                             SDL_BeginGPURenderPass(cmd, t.data(), direct ? 1 : 2, nullptr);
                         drawSprites(group, draws, map);
                         SDL_EndGPURenderPass(group);
                         output = beginOutput(false);
                         compositeOnto(output, 0, colour, bloom, map);
                     }
                 }
                 startFront();
                 SDL_EndGPURenderPass(output);
             },
             layerDraws});

        // Both shaders scale bloom independently of colour. Skip a black bloom image.
        const bool hasBloom = (fog && settings.look.bloomScale != 0) ||
                              std::ranges::any_of(sprites, [](const auto& r) { return r.flags.y != 0; });
        if (display.target && display.overlay && !direct) {
            steps.push_back({"overlay",
                             [&](SDL_GPUCommandBuffer* cmd) {
                                 SDL_GPUBlitInfo copy{};
                                 copy.source = {compositeTex,          0, 0, 0, 0, Uint32(outSize.width),
                                                Uint32(outSize.height)};
                                 copy.destination = copy.source;
                                 copy.destination.texture = display.target;
                                 copy.load_op = SDL_GPU_LOADOP_DONT_CARE;
                                 copy.filter = SDL_GPU_FILTER_NEAREST;
                                 SDL_BlitGPUTexture(cmd, &copy);
                             },
                             1});
        } else if (display.target && !display.overlay) {
            // Only clients asking for a display texture need these pipelines and scratch images.
            if (!s.display) {
                s.display = s.compute("display.comp", 3, 0, 1, 0, 8, 8);
            }
            const bool blur = hasBloom && display.bloomStrength > 0 && display.bloomBoxRadius > 0;
            // Three boxes share a tile with two radii of overlap on each side. Larger radii
            // would leave less than half the tile for output, so use one box per dispatch.
            const int pairs = !blur ? 0 : (display.bloomBoxRadius <= 16 ? 1 : 3);
            if (blur) {
                if (!s.bloomBox) {
                    s.bloomBox = s.compute("bloomBox.comp", 1, 0, 1, 0, 128, 1);
                }
                if (s.blurSize != outSize) {
                    const auto usage =
                        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
                    s.blurSize = {};
                    s.horizontal = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, outSize, usage);
                    s.vertical = s.makeTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, outSize, usage);
                    s.blurSize = outSize;
                }
            }
            steps.push_back(
                {"display",
                 [&, pairs](SDL_GPUCommandBuffer* cmd) {
                     const auto filter = [&](SDL_GPUComputePipeline* pipeline, SDL_GPUTexture* target,
                                             const auto& samplers, const auto& block, int groupsX,
                                             int groupsY) {
                         const SDL_GPUStorageTextureReadWriteBinding rw{target, 0, 0, false, 0, 0, 0};
                         SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, &rw, 1, nullptr, 0);
                         SDL_BindGPUComputePipeline(pass, pipeline);
                         SDL_BindGPUComputeSamplers(pass, 0, samplers.data(), Uint32(samplers.size()));
                         SDL_PushGPUComputeUniformData(cmd, 0, &block, sizeof block);
                         SDL_DispatchGPUCompute(pass, Uint32(groupsX), Uint32(groupsY), 1);
                         SDL_EndGPUComputePass(pass);
                     };
                     SDL_GPUTexture* halo = bloomTex;
                     if (pairs) {
                         const int radius = display.bloomBoxRadius;
                         const int tile = pairs == 1 ? 128 - 4 * radius : 128;
                         for (int i = 0; i < pairs; ++i) {
                             filter(s.bloomBox.get(), s.horizontal.get(), std::array{bind(halo)},
                                    IVec4{1, 0, radius, tile}, (outSize.width + tile - 1) / tile,
                                    outSize.height);
                             filter(s.bloomBox.get(), s.vertical.get(), std::array{bind(s.horizontal.get())},
                                    IVec4{0, 1, radius, tile}, (outSize.height + tile - 1) / tile,
                                    outSize.width);
                             halo = s.vertical.get();
                         }
                     }
                     const auto& c = display.background;
                     const std::array params{Vec4{c.r, c.g, c.b, 0},
                                             Vec4{display.exposure, hasBloom ? display.bloomStrength : 0.f,
                                                  float(display.reinhard), display.backdrop ? 1.f : 0.f}};
                     filter(s.display.get(), display.target,
                            std::array{bind(compositeTex), bind(halo),
                                       bind(display.backdrop ? s.backdrop.get() : s.zeroRgba.get())},
                            params, (outSize.width + 7) / 8, (outSize.height + 7) / 8);
                 },
                 1 + 2 * pairs});
        }
        out.residentBytes += 8 * s.backdropSize.cells() + 16 * s.blurSize.cells();

        // Read-back: the output, and the views when asked.
        struct Readback {
            SDL_GPUTexture* texture;
            SDL_GPUTextureFormat format;
            aether::GridSize size;
            std::uint32_t offset = 0;
        };
        std::vector<Readback> readbacks;
        std::uint32_t downloadTotal = 0;
        const auto want = [&](SDL_GPUTexture* t, SDL_GPUTextureFormat f, aether::GridSize size) {
            if (!t || size.cells() == 0) {
                readbacks.push_back({nullptr, f, size, 0});
                return;
            }
            readbacks.push_back({t, f, size, downloadTotal});
            downloadTotal += std::uint32_t(size.cells() * std::uint64_t(texelBytes(f)));
            downloadTotal = (downloadTotal + 15) & ~15u;
        };
        const SDL_GPUTextureFormat rgba = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        const SDL_GPUTextureFormat r16 = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
        if (options.readBack) {
            want(compositeTex, rgba, outSize);
            want(hasBloom ? bloomTex : nullptr, rgba, outSize);
        }
        const bool views = options.keepViews && splatMap.valid() && fog;
        if (views) {
            want(emission, rgba, splatMap.size);
            want(runTransfer ? s.texture("transmittance") : nullptr, r16, splatMap.size);
            want(runTransfer ? s.texture("coverage") : nullptr, SDL_GPU_TEXTUREFORMAT_R8_UNORM,
                 splatMap.size);
            want(instant, r16, splatMap.size);
            want(lightTex, rgba, splatMap.size);
            want(filmTex, rgba, outSize);
        }
        if (downloadTotal > 0 && (!s.download || s.downloadBytes < downloadTotal)) {
            s.downloadBytes = downloadTotal;
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
            info.size = downloadTotal;
            s.download = TransferBuffer(SDL_CreateGPUTransferBuffer(device, &info), {device});
            if (!s.download) {
                throw std::runtime_error(std::string("make the download buffer: ") + SDL_GetError());
            }
        }
        const auto recordDownloads = [&](SDL_GPUCommandBuffer* cmd) {
            if (downloadTotal == 0) {
                return;
            }
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            for (const Readback& r : readbacks) {
                if (!r.texture) {
                    continue;
                }
                SDL_GPUTextureRegion from{};
                from.texture = r.texture;
                from.w = Uint32(r.size.width);
                from.h = Uint32(r.size.height);
                from.d = 1;
                SDL_GPUTextureTransferInfo to{};
                to.transfer_buffer = s.download.get();
                to.offset = r.offset;
                to.pixels_per_row = Uint32(r.size.width);
                to.rows_per_layer = Uint32(r.size.height);
                SDL_DownloadFromGPUTexture(copy, &from, &to);
            }
            SDL_EndGPUCopyPass(copy);
        };
        if (views && options.timePasses) {
            out.notes.push_back("views are read after the whole frame: a resource the plan aliases shows its "
                                "last user's content");
        }
        out.uploadMs = msSince(recordStart);

        const auto submitAndWait = [&](SDL_GPUCommandBuffer* cmd) {
            const Clock::time_point t0 = Clock::now();
            SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
            if (!fence) {
                throw std::runtime_error(std::string("submit Aether's passes: ") + SDL_GetError());
            }
            SDL_WaitForGPUFences(device, true, &fence, 1);
            SDL_ReleaseGPUFence(device, fence);
            return msSince(t0);
        };
        {
            // The whole frame in one submission.
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            if (!cmd) {
                throw std::runtime_error(std::string("acquire a command buffer: ") + SDL_GetError());
            }
            recordUploads(cmd);
            for (const Step& step : steps) {
                step.record(cmd);
            }
            if (!options.timePasses) {
                recordDownloads(cmd);
            }
            const bool deferred = display.target && display.deferWait && !options.readBack && !diagnostics;
            if (deferred && display.overlay) {
                // The game samples this layer later on the same queue and owns presentation.
                // Upload mappings cycle, so no CPU access depends on the preceding submission.
                if (!SDL_SubmitGPUCommandBuffer(cmd)) {
                    throw std::runtime_error(std::string("submit Aether's overlay: ") + SDL_GetError());
                }
            } else if (deferred) {
                s.pending = Fence(SDL_SubmitGPUCommandBufferAndAcquireFence(cmd), {device});
                if (!s.pending) {
                    throw std::runtime_error(std::string("submit Aether's display: ") + SDL_GetError());
                }
            } else {
                out.frameMs = submitAndWait(cmd);
            }
        }
        if (options.timePasses) {
            // Every pass on its own, in the same order: the uploads first again (the lists may be cycled).
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            recordUploads(cmd);
            out.passes.push_back({"uploads", submitAndWait(cmd), 0});
            for (const Step& step : steps) {
                cmd = SDL_AcquireGPUCommandBuffer(device);
                step.record(cmd);
                out.passes.push_back({step.name, submitAndWait(cmd), step.dispatches});
            }
            if (downloadTotal > 0) {
                cmd = SDL_AcquireGPUCommandBuffer(device);
                recordDownloads(cmd);
                out.readBackMs = submitAndWait(cmd);
            }
        }
        for (const aether::GpuPass& p : out.plan.passes) {
            if (p.name == "velocity" || p.name == "density") {
                out.notes.push_back("pass '" + p.name +
                                    "' not in the frame: the CPU medium's density is uploaded (stepMedium "
                                    "runs it on its own)");
            }
        }

        // Convert what was read.
        if (downloadTotal > 0) {
            const Clock::time_point t0 = Clock::now();
            const auto* bytes =
                static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device, s.download.get(), false));
            if (!bytes) {
                throw std::runtime_error(std::string("map the download buffer: ") + SDL_GetError());
            }
            const auto halves = [&](const Readback& r) {
                return reinterpret_cast<const std::uint16_t*>(bytes + r.offset);
            };
            std::size_t next = 0;
            if (options.readBack) {
                const Readback& colour = readbacks[next++];
                const Readback& bloom = readbacks[next++];
                // Decode every binary16 pattern once. A single preview needs up to seven of these
                // conversions per pixel, often for the same few colours.
                static const auto decoded = [] {
                    std::vector<float> table(65536);
                    for (std::size_t k = 0; k < table.size(); ++k) {
                        table[k] = fromHalf(std::uint16_t(k));
                    }
                    return table;
                }();
                out.reference.output.reset(outSize);
                const std::uint16_t* c = halves(colour);
                const std::uint16_t* b = bloom.texture ? halves(bloom) : nullptr;
                for (std::size_t k = 0; k < outSize.cells(); ++k) {
                    aether::Paint& p = out.reference.output.cells[k];
                    p.colour = {decoded[c[4 * k]], decoded[c[4 * k + 1]], decoded[c[4 * k + 2]],
                                decoded[c[4 * k + 3]]};
                    if (b) {
                        p.bloom = {decoded[b[4 * k]], decoded[b[4 * k + 1]], decoded[b[4 * k + 2]]};
                    }
                }
            }
            if (views) {
                aether::TransferInputs& t = out.reference.transfer;
                t.map = splatMap;
                t.image = aether::TransferImage(splatMap.size);
                t.coverage.reset(splatMap.size, 0.f);
                t.instant.reset(splatMap.size, 0.f);
                const Readback& e = readbacks[next++];
                const Readback& tr = readbacks[next++];
                const Readback& cv = readbacks[next++];
                const Readback& in = readbacks[next++];
                const Readback& li = readbacks[next++];
                const Readback& fi = readbacks[next++];
                const std::size_t cells = splatMap.size.cells();
                if (e.texture) {
                    const std::uint16_t* h = halves(e);
                    for (std::size_t k = 0; k < cells; ++k) {
                        t.image.emission.cells[k] = {fromHalf(h[4 * k]), fromHalf(h[4 * k + 1]),
                                                     fromHalf(h[4 * k + 2])};
                    }
                }
                if (tr.texture) {
                    const std::uint16_t* h = halves(tr);
                    for (std::size_t k = 0; k < cells; ++k) {
                        t.image.transmittance.cells[k] = fromHalf(h[k]);
                    }
                }
                if (cv.texture) {
                    for (std::size_t k = 0; k < cells; ++k) {
                        t.coverage.cells[k] = float(bytes[cv.offset + k]) / 255.f;
                    }
                }
                if (in.texture) {
                    const std::uint16_t* h = halves(in);
                    for (std::size_t k = 0; k < cells; ++k) {
                        t.instant.cells[k] = fromHalf(h[k]);
                    }
                }
                if (li.texture) {
                    out.reference.light.reset(splatMap.size);
                    const std::uint16_t* h = halves(li);
                    for (std::size_t k = 0; k < cells; ++k) {
                        out.reference.light.cells[k] = {fromHalf(h[4 * k]), fromHalf(h[4 * k + 1]),
                                                        fromHalf(h[4 * k + 2])};
                    }
                }
                if (fi.texture) {
                    out.reference.film.reset(outSize);
                    const std::uint16_t* h = halves(fi);
                    for (std::size_t k = 0; k < outSize.cells(); ++k) {
                        const aether::Rgba c{fromHalf(h[4 * k]), fromHalf(h[4 * k + 1]),
                                             fromHalf(h[4 * k + 2]), fromHalf(h[4 * k + 3])};
                        out.reference.film.cells[k] = aether::asPaint(c, settings.look.bloomScale);
                    }
                }
            }
            SDL_UnmapGPUTransferBuffer(device, s.download.get());
            out.readBackMs += msSince(t0);
        }
        if (updateBackdrop) {
            s.lastBackdrop = display.backdrop;
        }
        s.masksValid = reuse;
        s.lightingValid = cacheLight;
        if (wroteHistory) {
            std::swap(history.previous, history.next);
            history.map = splatMap;
            history.lights = products.sources.size();
            history.blended = out.temporalApplied;
        }
        history.valid = stabilize;
        out.ok = true;
    } catch (const std::exception& e) {
        out.error = e.what();
        out.ok = false;
    }
    return out;
}

AetherMediumStep AetherGpu::stepMedium(const aether::Medium& from, const AetherMediumInputs& in,
                                       const AetherGpuOptions& options) {
    AetherMediumStep out;
    if (!ready()) {
        out.error = state->error;
        return out;
    }
    const aether::Grid<float>& lastDensity = from.density();
    const aether::Grid<math::Vec2>& lastPush = from.pushes();
    if (lastDensity.size.cells() == 0 || lastPush.size.cells() == 0 || !(in.dt > 0)) {
        out.error = "the medium has no grids yet (place it first) or the step is empty";
        return out;
    }
    State& s = *state;
    SDL_GPUDevice* device = s.device;
    for (const SDL_GPUTextureFormat f :
         {SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, SDL_GPU_TEXTUREFORMAT_R16_FLOAT}) {
        if (!SDL_GPUTextureSupportsFormat(device, f, SDL_GPU_TEXTURETYPE_2D,
                                          SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE)) {
            out.error = "this GPU cannot write half-float images from a compute shader (rg16f, r16f)";
            return out;
        }
    }
    try {
        const Clock::time_point recordStart = Clock::now();
        const int scale = std::clamp(in.scale, 1, 8);
        const aether::GridMap& dmap = from.densityGrid().map;
        const aether::GridMap& vmap = from.velocityGrid().map;
        out.densitySize = {lastDensity.size.width * scale, lastDensity.size.height * scale};
        out.velocitySize = {lastPush.size.width * scale, lastPush.size.height * scale};
        const double densityCell = dmap.cellWidth() / scale, velocityCell = vmap.cellWidth() / scale;
        State::MediumImages& m = s.mediumImages;

        // Images: made again when a size changes.
        const SDL_GPUTextureFormat rg = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT,
                                   r16 = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
        if (!m.lastPush || !(m.lastPushSize == lastPush.size)) {
            m.lastPush = s.makeTexture(rg, lastPush.size, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            m.lastPushSize = lastPush.size;
        }
        if (!m.lastDensity || !(m.lastDensitySize == lastDensity.size)) {
            m.lastDensity = s.makeTexture(r16, lastDensity.size, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            m.lastDensitySize = lastDensity.size;
        }
        if (!m.push || !(m.velocity == out.velocitySize)) {
            m.push = s.makeTexture(rg, out.velocitySize, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE);
            m.flow = s.makeTexture(rg, out.velocitySize,
                                   SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_SAMPLER);
            m.velocity = out.velocitySize;
        }
        if (!m.density || !(m.densitySize == out.densitySize)) {
            m.density = s.makeTexture(r16, out.densitySize, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE);
            m.densitySize = out.densitySize;
        }
        if (!m.spare) {
            // The density pass samples the flow, so the flow's storage slot holds this instead.
            m.spare = s.makeTexture(rg, {1, 1}, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE);
        }

        // Uploads: the medium's pushes and density, the walls, the smoke sources.
        std::vector<std::uint8_t> staging;
        std::vector<State::TextureUpload> textureUploads;
        {
            const std::uint32_t offset = std::uint32_t(staging.size());
            staging.resize(staging.size() + lastPush.size.cells() * 4);
            auto* h = reinterpret_cast<std::uint16_t*>(staging.data() + offset);
            for (std::size_t k = 0; k < lastPush.cells.size(); ++k) {
                h[2 * k] = toHalf(float(lastPush.cells[k].x));
                h[2 * k + 1] = toHalf(float(lastPush.cells[k].y));
            }
            textureUploads.push_back({m.lastPush.get(), offset, lastPush.size});
        }
        {
            const std::uint32_t offset = std::uint32_t(staging.size());
            staging.resize(staging.size() + lastDensity.size.cells() * 2);
            auto* h = reinterpret_cast<std::uint16_t*>(staging.data() + offset);
            for (std::size_t k = 0; k < lastDensity.cells.size(); ++k) {
                h[k] = toHalf(std::max(lastDensity.cells[k], 0.f));
            }
            textureUploads.push_back({m.lastDensity.get(), offset, lastDensity.size});
        }
        const bool hasWalls = in.walls && !in.walls->empty();
        if (hasWalls) {
            s.uploadMask(*in.walls, m.walls, staging, textureUploads);
        }
        staging.resize((staging.size() + 15) & ~std::size_t(15));
        const std::uint32_t splatsAt = std::uint32_t(staging.size());
        BoundaryRows boundaries;
        boundaries.rows.resize(2 * in.sources.size());
        for (std::size_t k = 0; k < in.sources.size(); ++k) {
            const auto& d = in.sources[k];
            boundaries.rows[2 * k] = {float(d.centre.x), float(d.centre.y), float(d.radius),
                                      float(d.perSecond)};
            boundaries.rows[2 * k + 1].x = boundaries.add(d.boundary);
        }
        std::array<float, maxMediumPushes> pushBounds{};
        for (std::size_t k = 0; k < std::min(in.pushes.size(), pushBounds.size()); ++k)
            pushBounds[k] = boundaries.add(in.pushes[k].boundary);
        const std::uint32_t splatBytes = std::uint32_t(boundaries.rows.size() * sizeof(Vec4));
        staging.resize(staging.size() + splatBytes);
        if (splatBytes) {
            std::memcpy(staging.data() + splatsAt, boundaries.rows.data(), splatBytes);
        }
        if (!m.splats || m.splatBytes < splatBytes) {
            m.splatBytes = std::max<std::uint32_t>(splatBytes * 2, 4096);
            m.splats = s.makeBuffer(m.splatBytes, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ);
        }
        if (!m.upload || m.uploadBytes < staging.size()) {
            m.uploadBytes = std::uint32_t(std::max<std::size_t>(staging.size() * 2, 1 << 16));
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            info.size = m.uploadBytes;
            m.upload = TransferBuffer(SDL_CreateGPUTransferBuffer(device, &info), {device});
            if (!m.upload) {
                throw std::runtime_error(std::string("make the medium's upload buffer: ") + SDL_GetError());
            }
        }
        {
            void* mapped = SDL_MapGPUTransferBuffer(device, m.upload.get(), true);
            if (!mapped) {
                throw std::runtime_error(std::string("map the medium's upload buffer: ") + SDL_GetError());
            }
            std::memcpy(mapped, staging.data(), staging.size());
            SDL_UnmapGPUTransferBuffer(device, m.upload.get());
        }

        // The uniform block of both passes.
        MediumBlock u{};
        const aether::MediumSettings& cfg = from.settings();
        int pushes = int(in.pushes.size());
        if (pushes > maxMediumPushes) {
            out.notes.push_back(std::to_string(pushes - maxMediumPushes) + " pushes beyond the first " +
                                std::to_string(maxMediumPushes) + " left out");
            pushes = maxMediumPushes;
        }
        for (int k = 0; k < pushes; ++k) {
            const aether::MediumPush& p = in.pushes[std::size_t(k)];
            u.pushes[k].kind = {float(int(p.kind)), float(p.amount), float(p.radius), float(p.directionRad)};
            u.pushes[k].place = {float(p.centre.x), float(p.centre.y), float(p.ringRadius), float(p.width)};
            u.pushes[k].speed = {float(p.speed), pushBounds[std::size_t(k)], 0, 0};
        }
        u.counts = {int(in.sources.size()), hasWalls ? 1 : 0, 0, 0};
        u.velocityGrid = {float(vmap.area.left), float(vmap.area.top), float(velocityCell), 0};
        u.shift = {0, 0, 0, 0}; // the CPU medium has been placed for this frame already
        u.wallArea = hasWalls ? rectOf(paddedArea(*in.walls)) : Vec4{0, 0, 1, 1};
        u.wind = {float(cfg.wind.x), float(cfg.wind.y), float(cfg.pushFade), float(cfg.decay)};
        u.limits = {float(cfg.maxDensity), 0, 0, 0};
        const std::array<aether::Medium::SwirlWave, 4> waves = from.swirlWaves();
        for (std::size_t k = 0; k < 4; ++k) {
            // The phase now, in double and reduced, so that a long time loses nothing in float.
            const double phase = std::fmod(waves[k].omega * in.time + waves[k].phase, 2 * pi);
            u.waves[k] = {float(waves[k].kx), float(waves[k].ky), float(waves[k].amplitude), float(phase)};
        }
        SDL_GPUSampler* lin = s.linear.get();
        const auto bind = [&](SDL_GPUTexture* t) {
            SDL_GPUTextureSamplerBinding b{};
            b.texture = t;
            b.sampler = lin;
            return b;
        };
        SDL_GPUTexture* walls = hasWalls ? m.walls.texture.get() : s.zeroR8.get();
        SDL_GPUBuffer* splatBuffer = m.splats.get();

        const auto recordUploads = [&](SDL_GPUCommandBuffer* cmd) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            for (const auto& region : textureUploads) {
                SDL_GPUTextureTransferInfo src{};
                src.transfer_buffer = m.upload.get();
                src.offset = region.offset;
                src.pixels_per_row = Uint32(region.size.width);
                src.rows_per_layer = Uint32(region.size.height);
                SDL_GPUTextureRegion dst{};
                dst.texture = region.texture;
                dst.x = Uint32(region.x);
                dst.y = Uint32(region.y);
                dst.w = Uint32(region.size.width);
                dst.h = Uint32(region.size.height);
                dst.d = 1;
                SDL_UploadToGPUTexture(copy, &src, &dst, false);
            }
            if (splatBytes) {
                SDL_GPUTransferBufferLocation src{};
                src.transfer_buffer = m.upload.get();
                src.offset = splatsAt;
                SDL_GPUBufferRegion dst{};
                dst.buffer = splatBuffer;
                dst.size = splatBytes;
                SDL_UploadToGPUBuffer(copy, &src, &dst, false);
            }
            SDL_EndGPUCopyPass(copy);
        };
        const auto dispatch = [&](SDL_GPUCommandBuffer* cmd, int mode) {
            MediumBlock b = u;
            const aether::GridSize size = mode == 0 ? out.velocitySize : out.densitySize;
            const aether::GridMap& map = mode == 0 ? vmap : dmap;
            const double cell = mode == 0 ? velocityCell : densityCell;
            b.mode = {mode, size.width, size.height, pushes};
            b.grid = {float(map.area.left), float(map.area.top), float(cell), float(in.dt)};
            const std::array<SDL_GPUStorageTextureReadWriteBinding, 3> rw{
                SDL_GPUStorageTextureReadWriteBinding{m.push.get(), 0, 0, false, 0, 0, 0},
                SDL_GPUStorageTextureReadWriteBinding{mode == 0 ? m.flow.get() : m.spare.get(), 0, 0, false,
                                                      0, 0, 0},
                SDL_GPUStorageTextureReadWriteBinding{m.density.get(), 0, 0, false, 0, 0, 0}};
            SDL_GPUComputePass* pass = SDL_BeginGPUComputePass(cmd, rw.data(), 3, nullptr, 0);
            SDL_BindGPUComputePipeline(pass, s.medium.get());
            const std::array samplers{bind(mode == 0 ? m.lastPush.get() : m.lastDensity.get()),
                                      bind(mode == 0 ? m.lastPush.get() : m.flow.get()), bind(walls)};
            SDL_BindGPUComputeSamplers(pass, 0, samplers.data(), 3);
            SDL_BindGPUComputeStorageBuffers(pass, 0, &splatBuffer, 1);
            SDL_PushGPUComputeUniformData(cmd, 0, &b, sizeof b);
            SDL_DispatchGPUCompute(pass, Uint32((size.width + 7) / 8), Uint32((size.height + 7) / 8), 1);
            SDL_EndGPUComputePass(pass);
        };

        // Read-back: the density, then the flow.
        const std::uint32_t densityBytes = std::uint32_t(out.densitySize.cells() * 2);
        const std::uint32_t flowAt = (densityBytes + 15) & ~15u;
        const std::uint32_t downloadBytes = flowAt + std::uint32_t(out.velocitySize.cells() * 4);
        if (options.readBack && (!m.download || m.downloadBytes < downloadBytes)) {
            m.downloadBytes = downloadBytes;
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
            info.size = downloadBytes;
            m.download = TransferBuffer(SDL_CreateGPUTransferBuffer(device, &info), {device});
            if (!m.download) {
                throw std::runtime_error(std::string("make the medium's download buffer: ") + SDL_GetError());
            }
        }
        const auto recordDownloads = [&](SDL_GPUCommandBuffer* cmd) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            const auto download = [&](SDL_GPUTexture* t, aether::GridSize size, std::uint32_t offset) {
                SDL_GPUTextureRegion src{};
                src.texture = t;
                src.w = Uint32(size.width);
                src.h = Uint32(size.height);
                src.d = 1;
                SDL_GPUTextureTransferInfo dst{};
                dst.transfer_buffer = m.download.get();
                dst.offset = offset;
                dst.pixels_per_row = Uint32(size.width);
                dst.rows_per_layer = Uint32(size.height);
                SDL_DownloadFromGPUTexture(copy, &src, &dst);
            };
            download(m.density.get(), out.densitySize, 0);
            download(m.flow.get(), out.velocitySize, flowAt);
            SDL_EndGPUCopyPass(copy);
        };
        out.uploadMs = msSince(recordStart);

        const auto submitAndWait = [&](SDL_GPUCommandBuffer* cmd) {
            if (!cmd) {
                throw std::runtime_error(std::string("acquire a command buffer: ") + SDL_GetError());
            }
            const Clock::time_point t0 = Clock::now();
            SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
            if (!fence) {
                throw std::runtime_error(std::string("submit the medium step: ") + SDL_GetError());
            }
            SDL_WaitForGPUFences(device, true, &fence, 1);
            SDL_ReleaseGPUFence(device, fence);
            return msSince(t0);
        };
        {
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            if (cmd) {
                recordUploads(cmd);
                dispatch(cmd, 0);
                dispatch(cmd, 1);
                if (options.readBack && !options.timePasses) {
                    recordDownloads(cmd);
                }
            }
            out.ms = submitAndWait(cmd);
        }
        if (options.timePasses) {
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            if (cmd) {
                recordUploads(cmd);
            }
            out.passes.push_back({"medium uploads", submitAndWait(cmd), 0});
            for (int mode = 0; mode < 2; ++mode) {
                cmd = SDL_AcquireGPUCommandBuffer(device);
                if (cmd) {
                    dispatch(cmd, mode);
                }
                out.passes.push_back({mode == 0 ? "velocity" : "density", submitAndWait(cmd), 1});
            }
            if (options.readBack) {
                cmd = SDL_AcquireGPUCommandBuffer(device);
                if (cmd) {
                    recordDownloads(cmd);
                }
                out.readBackMs = submitAndWait(cmd);
            }
        }
        if (options.readBack) {
            const Clock::time_point t0 = Clock::now();
            const auto* bytes =
                static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device, m.download.get(), false));
            if (!bytes) {
                throw std::runtime_error(std::string("map the medium's download buffer: ") + SDL_GetError());
            }
            const auto* d = reinterpret_cast<const std::uint16_t*>(bytes);
            out.density.reset(out.densitySize, 0.f);
            for (std::size_t k = 0; k < out.densitySize.cells(); ++k) {
                out.density.cells[k] = fromHalf(d[k]);
            }
            const auto* f = reinterpret_cast<const std::uint16_t*>(bytes + flowAt);
            out.flow.reset(out.velocitySize, {});
            for (std::size_t k = 0; k < out.velocitySize.cells(); ++k) {
                out.flow.cells[k] = {fromHalf(f[2 * k]), fromHalf(f[2 * k + 1])};
            }
            SDL_UnmapGPUTransferBuffer(device, m.download.get());
            out.readBackMs += msSince(t0);
        }
        out.ok = true;
    } catch (const std::exception& e) {
        out.error = e.what();
        out.ok = false;
    }
    return out;
}

SDL_GPUDevice* createAetherDevice(bool allowSoftware, std::string* why) {
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN,
                           !allowSoftware);
    SDL_GPUDevice* device = SDL_CreateGPUDeviceWithProperties(p);
    SDL_DestroyProperties(p);
    if (!device && why) {
        *why = std::string("no GPU device for Aether: ") + SDL_GetError();
    }
    return device;
}
} // namespace prkos::render
