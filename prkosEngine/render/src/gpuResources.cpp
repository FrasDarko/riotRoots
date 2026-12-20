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
                  unsigned samples, unsigned uniforms) {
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
Texture uploadPixels(SDL_GPUDevice* device, const void* pixels, Uint32 w, Uint32 h,
                     SDL_GPUTextureFormat format, Uint32 pixelBytes, size_t& allocated) {
    TextureUploads uploads(device);
    auto texture = uploads.add(pixels, w, h, format, pixelBytes, allocated);
    uploads.submit();
    return texture;
}
TextureUploads::~TextureUploads() {
    try {
        submit();
    } catch (const std::exception& failure) {
        SDL_Log("Texture uploads: %s", failure.what());
    }
}
void TextureUploads::submit() {
    if (!cmd) {
        return;
    }
    SDL_EndGPUCopyPass(copy);
    const bool ok = SDL_SubmitGPUCommandBuffer(cmd);
    cmd = nullptr;
    copy = nullptr;
    for (auto* transfer : staged) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
    }
    staged.clear();
    requireGpu(ok, "Submit texture uploads");
}
Texture TextureUploads::add(const void* pixels, Uint32 w, Uint32 h, SDL_GPUTextureFormat format,
                            Uint32 pixelBytes, size_t& allocated) {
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
    const Uint32 size = w * h * pixelBytes;
    auto transfer = stage(device, pixels, size);
    if (!cmd) {
        cmd = SDL_AcquireGPUCommandBuffer(device);
        requireGpu(cmd != nullptr, "Acquire texture upload command");
        copy = SDL_BeginGPUCopyPass(cmd);
    }
    SDL_GPUTextureTransferInfo source{transfer.get(), 0, w, h};
    SDL_GPUTextureRegion target{};
    target.texture = texture.get();
    target.w = w;
    target.h = h;
    target.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &target, false);
    staged.push_back(transfer.release());
    allocated += size;
    return texture;
}
Buffer uploadBuffer(SDL_GPUDevice* device, std::span<const std::byte> bytes, SDL_GPUBufferUsageFlags usage) {
    if (bytes.size() > UINT32_MAX) {
        throw std::length_error("Vertex or index buffer exceeds SDL limit");
    }
    const auto size = static_cast<Uint32>(bytes.size());
    auto transfer = stage(device, bytes.data(), size);
    SDL_GPUBufferCreateInfo info{};
    info.usage = usage;
    info.size = size;
    Buffer buffer{SDL_CreateGPUBuffer(device, &info), {device}};
    requireGpu(bool(buffer), "Create vertex or index buffer");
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
