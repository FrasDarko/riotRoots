/// @file
/// @brief Internal SDL GPU ownership and uploads on one device.
#pragma once
#include "prkos/render/painterlyRenderer.hpp"
#include <SDL3/SDL.h>

#include <vector>
namespace prkos::paint {
/// @brief Releases an object through its creating device after SDL retires pending uses.
template <auto release> struct GpuDelete {
    SDL_GPUDevice* device{};
    template <class Object> void operator()(Object* object) const {
        release(device, object);
    }
};
template <class Object, auto release> using GpuOwner = std::unique_ptr<Object, GpuDelete<release>>;
using Texture = GpuOwner<SDL_GPUTexture, SDL_ReleaseGPUTexture>;
using Buffer = GpuOwner<SDL_GPUBuffer, SDL_ReleaseGPUBuffer>;
using Shader = GpuOwner<SDL_GPUShader, SDL_ReleaseGPUShader>;
using Pipeline = GpuOwner<SDL_GPUGraphicsPipeline, SDL_ReleaseGPUGraphicsPipeline>;
using Sampler = GpuOwner<SDL_GPUSampler, SDL_ReleaseGPUSampler>;
/// @brief Throw an English operation diagnostic with the last SDL error on failure.
void requireGpu(bool ok, const char* operation);
/// @brief Load a build-compiled SPIR-V shader. The caller owns the returned module.
Shader loadShader(SDL_GPUDevice* device, const std::filesystem::path& path, SDL_GPUShaderStage stage,
                  unsigned samples, unsigned uniforms);
/// @brief Upload RGBA8 texels, rows top to bottom, to a new sampled texture; submitted at once, so a pass
/// recorded after this call sees them.
/// @param srgb Sample as sRGB. @param allocated Grows by the bytes of every level.
/// @param mips Build the mip chain on the GPU.
Texture uploadTexture(SDL_GPUDevice* device, const std::vector<Uint8>& bytes, Uint32 w, Uint32 h, bool srgb,
                      size_t& allocated, bool mips = true);
/// @brief Upload one level of texels of any uncompressed `format` (`pixelBytes` each, rows top to bottom) to
/// a new sampled texture; submitted at once, as uploadTexture().
Texture uploadPixels(SDL_GPUDevice* device, const void* pixels, Uint32 w, Uint32 h,
                     SDL_GPUTextureFormat format, Uint32 pixelBytes, size_t& allocated);
/// @brief Uploads of many textures recorded into one copy pass and submitted together: one command buffer
/// for all of them instead of one each, which a frame that uploads dozens of textures cannot afford.
/// @code
///   TextureUploads uploads(device);
///   Texture a = uploads.add(pixelsA, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
///   Texture b = uploads.add(pixelsB, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
///   uploads.submit(); // a pass recorded after this sees both
/// @endcode
class TextureUploads {
public:
    explicit TextureUploads(SDL_GPUDevice* gpu) : device(gpu) {}
    /// Submits what is still recorded.
    ~TextureUploads();
    TextureUploads(const TextureUploads&) = delete;
    TextureUploads& operator=(const TextureUploads&) = delete;
    /// @brief Record the upload of one level of texels to a new sampled texture, as uploadPixels().
    Texture add(const void* pixels, Uint32 w, Uint32 h, SDL_GPUTextureFormat format, Uint32 pixelBytes,
                size_t& allocated);
    /// @brief Submit the uploads recorded so far.
    void submit();

private:
    SDL_GPUDevice* device{};
    SDL_GPUCommandBuffer* cmd{};
    SDL_GPUCopyPass* copy{};
    std::vector<SDL_GPUTransferBuffer*> staged; ///< Released once submitted.
};
/// @brief Device-local static data (vertices or indices, by `usage`) uploaded via a temporary transfer
/// buffer, submitted at once.
Buffer uploadBuffer(SDL_GPUDevice* device, std::span<const std::byte> bytes, SDL_GPUBufferUsageFlags usage);
/// @brief Decode a PNG held in memory as RGBA8, rows top to bottom.
/// @return False when it cannot be decoded; SDL_GetError() says why.
bool decodePng(std::span<const std::uint8_t> encoded, std::vector<Uint8>& rgba, Uint32& w, Uint32& h);
/// @brief The colour target of the passes that paint the canvas, which holds premultiplied colour: surfaces
/// alpha-composite onto what is drawn already. `depthOnly`: no colour writes.
SDL_GPUColorTargetDescription paintTarget(bool depthOnly);
} // namespace prkos::paint
