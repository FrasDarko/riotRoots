#include "gpuResources.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
namespace prkos::paint {
void requireGpu(bool ok, const char* operation) {
    if (!ok) {
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
    }
}
Shader loadShader(SDL_GPUDevice* device, const std::filesystem::path& path, SDL_GPUShaderStage stage,
                  unsigned samples, unsigned uniforms, unsigned storageBuffers) {
    size_t size = 0;
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_LoadFile(path.string().c_str(), &size), SDL_free);
    requireGpu(bool(bytes), "Read shader");
    SDL_GPUShaderCreateInfo info{};
    info.code = static_cast<const Uint8*>(bytes.get());
    info.code_size = size;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_samplers = samples;
    info.num_storage_buffers = storageBuffers;
    info.num_uniform_buffers = uniforms;
    Shader shader{SDL_CreateGPUShader(device, &info), {device}};
    requireGpu(bool(shader), "Create shader");
    return shader;
}
namespace {
using Transfer = GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer>;
Transfer stage(SDL_GPUDevice* device, const void* data, Uint32 size) {
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = size;
    Transfer transfer{SDL_CreateGPUTransferBuffer(device, &info), {device}};
    requireGpu(bool(transfer), "Allocate transfer buffer");
    auto* dst = SDL_MapGPUTransferBuffer(device, transfer.get(), false);
    requireGpu(dst != nullptr, "Map upload buffer");
    std::memcpy(dst, data, size);
    SDL_UnmapGPUTransferBuffer(device, transfer.get());
    return transfer;
}
using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
// A PNG read from `source` (closed here) as RGBA8, or null when it cannot be decoded (SDL_GetError says why).
Image decodePng(SDL_IOStream* source) {
    Image raw{source ? SDL_LoadPNG_IO(source, true) : nullptr, SDL_DestroySurface};
    if (!raw) {
        return raw;
    }
    Image rgba{SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    requireGpu(bool(rgba), "Convert PNG layout");
    return rgba;
}
} // namespace
bool decodePng(std::span<const std::uint8_t> encoded, std::vector<Uint8>& rgba, Uint32& w, Uint32& h) {
    const Image image = decodePng(SDL_IOFromConstMem(encoded.data(), encoded.size()));
    if (!image) {
        return false;
    }
    w = Uint32(image->w);
    h = Uint32(image->h);
    rgba.resize(size_t(w) * h * 4);
    for (Uint32 y = 0; y < h; ++y) {
        std::memcpy(rgba.data() + size_t(y) * w * 4,
                    static_cast<const Uint8*>(image->pixels) + size_t(y) * image->pitch, size_t(w) * 4);
    }
    return true;
}
SDL_GPUTextureFormat paintDepth(SDL_GPUDevice* dev) {
    return SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D24_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                        SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
               ? SDL_GPU_TEXTUREFORMAT_D24_UNORM
               : SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
}
SDL_GPUColorTargetDescription paintTarget(bool depthOnly) {
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    auto& blend = target.blend_state;
    blend.enable_color_write_mask = depthOnly;
    blend.color_write_mask = 0;
    blend.enable_blend = !depthOnly;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return target;
}
Pipeline canvasPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                        SDL_GPUTextureFormat depth, bool premultiplied) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    auto target = paintTarget(false);
    if (premultiplied) {
        target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    }
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = depth;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create canvas pipeline");
    return result;
}
Texture uploadTexture(SDL_GPUDevice* device, const std::vector<Uint8>& bytes, Uint32 w, Uint32 h, bool srgb,
                      size_t& allocated, bool mips) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = 1;
    info.num_levels = mips ? std::bit_width(std::max(w, h)) : 1;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.format = srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
    requireGpu(bool(texture), "Create texture");
    auto transfer = stage(device, bytes.data(), static_cast<Uint32>(bytes.size()));
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire texture upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo source{transfer.get(), 0, w, h};
    SDL_GPUTextureRegion target{};
    target.texture = texture.get();
    target.w = w;
    target.h = h;
    target.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &target, false);
    SDL_EndGPUCopyPass(copy);
    if (info.num_levels > 1) {
        SDL_GenerateMipmapsForGPUTexture(cmd, texture.get());
    }
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit texture upload");
    for (unsigned level = 0; level < info.num_levels; ++level) {
        allocated += size_t(std::max(1u, w >> level)) * std::max(1u, h >> level) * 4;
    }
    return texture;
}
namespace {
Texture sampledTexture(SDL_GPUDevice* device, Uint32 w, Uint32 h, SDL_GPUTextureFormat format) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.format = format;
    Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
    requireGpu(bool(texture), "Create texture");
    return texture;
}
void recordUpload(SDL_GPUCopyPass* copy, SDL_GPUTransferBuffer* from, Uint32 offset, SDL_GPUTexture* to,
                  Uint32 w, Uint32 h) {
    const SDL_GPUTextureTransferInfo source{from, offset, w, h};
    SDL_GPUTextureRegion target{};
    target.texture = to;
    target.w = w;
    target.h = h;
    target.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &target, false);
}
} // namespace
Texture uploadPixels(SDL_GPUDevice* device, const void* pixels, Uint32 w, Uint32 h,
                     SDL_GPUTextureFormat format, Uint32 pixelBytes, size_t& allocated) {
    Texture texture = sampledTexture(device, w, h, format);
    const auto transfer = stage(device, pixels, w * h * pixelBytes);
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire texture upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    recordUpload(copy, transfer.get(), 0, texture.get(), w, h);
    SDL_EndGPUCopyPass(copy);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit texture upload");
    allocated += size_t{w} * h * pixelBytes;
    return texture;
}
Texture TextureStore::make(const Shape& shape) {
    if (waiting + handed + shape.bytes() > limit) {
        throw std::runtime_error("Create texture: no room, as asked for");
    }
    Texture texture = sampledTexture(device, shape.w, shape.h, shape.format);
    made++;
    return texture;
}
Texture TextureStore::add(const void* pixels, Uint32 w, Uint32 h, SDL_GPUTextureFormat format,
                          Uint32 pixelBytes) {
    const Shape shape{w, h, format, pixelBytes};
    if (shape.bytes() > stageBytes) {
        throw std::length_error("A texture is larger than the transfer buffer");
    }
    if (used + shape.bytes() > stageBytes) {
        submit();
    }
    Texture texture;
    if (const auto found = std::ranges::find(free, shape, &Free::shape); found != free.end()) {
        texture = std::move(found->texture);
        waiting -= shape.bytes();
        free.erase(found);
    } else {
        try {
            texture = make(shape);
        } catch (const std::runtime_error&) { // those of other shapes that wait may be in the way
            if (free.empty()) {
                throw;
            }
            releaseFree(0);
            texture = make(shape);
        }
    }
    if (!staging) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = stageBytes;
        staging = {SDL_CreateGPUTransferBuffer(device, &info), {device}};
        requireGpu(bool(staging), "Allocate transfer buffer");
    }
    if (!mapped) { // another memory than the one frames in flight still read
        mapped = static_cast<Uint8*>(SDL_MapGPUTransferBuffer(device, staging.get(), true));
        requireGpu(mapped != nullptr, "Map upload buffer");
    }
    std::memcpy(mapped + used, pixels, shape.bytes());
    uploads.push_back({texture.get(), shape, used});
    shapes[texture.get()] = shape;
    handed += shape.bytes();
    used += Uint32((shape.bytes() + 255) / 256 * 256); // an offset every format accepts
    return texture;
}
void TextureStore::submit() {
    if (mapped) {
        SDL_UnmapGPUTransferBuffer(device, staging.get());
        mapped = nullptr;
    }
    used = 0;
    if (uploads.empty()) {
        return;
    }
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire texture upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    for (const Upload& u : uploads) {
        recordUpload(copy, staging.get(), u.offset, u.texture, u.shape.w, u.shape.h);
    }
    uploads.clear();
    SDL_EndGPUCopyPass(copy);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit texture uploads");
}
void TextureStore::giveBack(Texture texture) {
    const auto known = shapes.find(texture.get());
    if (known == shapes.end()) { // null, or not one of add()
        return;
    }
    const Shape shape = known->second;
    shapes.erase(known);
    handed -= shape.bytes();
    // (one added and given back before submit() is filled all the same, then filled again)
    waiting += shape.bytes();
    free.push_back({std::move(texture), shape});
    keepFree(most);
}
void TextureStore::keepFree(size_t bytes) {
    most = bytes;
    releaseFree(most);
}
void TextureStore::releaseFree(size_t left) {
    while (waiting > left) { // the longest waiting first
        waiting -= free.front().shape.bytes();
        std::erase_if(uploads, [&](const Upload& u) { return u.texture == free.front().texture.get(); });
        free.erase(free.begin());
    }
}
void TextureStore::prepare(size_t count, Uint32 w, Uint32 h, SDL_GPUTextureFormat format, Uint32 pixelBytes) {
    const Shape shape{w, h, format, pixelBytes};
    for (size_t i = 0; i < count && waiting + shape.bytes() <= most; i++) {
        free.push_back({make(shape), shape});
        waiting += shape.bytes();
    }
}
Buffer meshBuffer(SDL_GPUDevice* device, size_t size, SDL_GPUBufferUsageFlags usage) {
    if (!size || size > UINT32_MAX) {
        throw std::length_error("Invalid mesh buffer size");
    }
    SDL_GPUBufferCreateInfo info{};
    info.usage = usage;
    info.size = Uint32(size);
    Buffer buffer{SDL_CreateGPUBuffer(device, &info), {device}};
    requireGpu(bool(buffer), "Create vertex or index buffer");
    return buffer;
}
Buffer uploadBuffer(SDL_GPUDevice* device, std::span<const std::byte> bytes, SDL_GPUBufferUsageFlags usage) {
    auto buffer = meshBuffer(device, bytes.size(), usage);
    const auto size = static_cast<Uint32>(bytes.size());
    auto transfer = stage(device, bytes.data(), size);
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire mesh upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation source{transfer.get(), 0};
    SDL_GPUBufferRegion dest{buffer.get(), 0, size};
    SDL_UploadToGPUBuffer(copy, &source, &dest, false);
    SDL_EndGPUCopyPass(copy);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit mesh upload");
    return buffer;
}
} // namespace prkos::paint
