/// @file
/// @brief Internal SDL GPU ownership and uploads on one device.
#pragma once
#include "prkos/render/painterlyRenderer.hpp"
#include <SDL3/SDL.h>

#include <map>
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
                  unsigned samples, unsigned uniforms, unsigned storageBuffers = 0);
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
/// @brief Textures of things that come and go every moment: uploads share one kept transfer buffer and one
/// command buffer, and a texture given back is filled again instead of a new one being made. Making the
/// textures and transfer buffers of a terrain tile costs 0.5 to 1 ms, filling kept ones 0.1.
/// @code
///   TextureStore store(device);
///   store.keepFree(size_t{16} << 20);                             // at most 16 MiB wait to be used again
///   store.prepare(8, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4); // and eight do from the start
///   Texture a = store.add(pixels, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4);
///   store.submit();                                               // a pass recorded after this sees it
///   store.giveBack(std::move(a));                                 // once no frame to come draws it
/// @endcode
/// A texture is told from what it held before only by who added it: its address says nothing.
class TextureStore {
public:
    explicit TextureStore(SDL_GPUDevice* gpu) : device(gpu) {}
    /// @brief Keep at most so many bytes of textures that were given back; releases what is above it.
    void keepFree(size_t bytes);
    /// @brief Make textures now that would otherwise be made one by one later, when a busy GPU makes every
    /// one of them wait. @throws std::runtime_error when the GPU has no room.
    void prepare(size_t count, Uint32 w, Uint32 h, SDL_GPUTextureFormat format, Uint32 pixelBytes);
    /// @brief Upload one level of texels (rows top to bottom, `pixelBytes` each) to a sampled texture. It
    /// holds them once submit() was called.
    /// @throws std::runtime_error when the GPU has no room, not even once the waiting textures are released;
    /// what was added before stays valid.
    Texture add(const void* pixels, Uint32 w, Uint32 h, SDL_GPUTextureFormat format, Uint32 pixelBytes);
    /// @brief Submit the uploads added so far.
    void submit();
    /// @brief Take back a texture of add(). Frames submitted already may still read it.
    void giveBack(Texture texture);
    /// @return The bytes of the textures waiting to be used again.
    size_t freeBytes() const {
        return waiting;
    }
    /// @return How many textures were made: the others were filled again.
    size_t madeCount() const {
        return made;
    }
    /// @return The bytes of the textures handed out and not given back.
    size_t usedBytes() const {
        return handed;
    }
    /// @return The bytes of the transfer buffer; 0 before the first upload.
    size_t stagingBytes() const {
        return staging ? stageBytes : 0;
    }
    /// @brief Fail as a GPU without room would when textures beyond so many bytes are to be made, the waiting
    /// ones included: for tests.
    void refuseAbove(size_t bytes) {
        limit = bytes;
    }

private:
    /// The transfer buffer: more than this in one go is submitted in parts.
    static constexpr Uint32 stageBytes = 8u << 20;
    struct Shape {
        Uint32 w{}, h{};
        SDL_GPUTextureFormat format{};
        Uint32 pixelBytes{};
        bool operator==(const Shape&) const = default;
        size_t bytes() const {
            return size_t{w} * h * pixelBytes;
        }
    };
    struct Upload {
        SDL_GPUTexture* texture{};
        Shape shape;
        Uint32 offset{};
    };
    struct Free {
        Texture texture;
        Shape shape;
    };
    SDL_GPUDevice* device{};
    Texture make(const Shape& shape);
    void releaseFree(size_t left);
    size_t most = 0, waiting = 0, handed = 0, limit = SIZE_MAX, made = 0;
    GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> staging;
    Uint8* mapped{};
    Uint32 used = 0;
    std::vector<Upload> uploads;             ///< Written to the transfer buffer, not submitted yet.
    std::vector<Free> free;                  ///< The longest waiting first.
    std::map<SDL_GPUTexture*, Shape> shapes; ///< Of the textures handed out.
};
Buffer meshBuffer(SDL_GPUDevice* device, size_t size, SDL_GPUBufferUsageFlags usage);
/// @brief Device-local static data (vertices or indices, by `usage`) uploaded via a temporary transfer
/// buffer, submitted at once.
Buffer uploadBuffer(SDL_GPUDevice* device, std::span<const std::byte> bytes, SDL_GPUBufferUsageFlags usage);
/// @brief Decode a PNG held in memory as RGBA8, rows top to bottom.
/// @return False when it cannot be decoded; SDL_GetError() says why.
bool decodePng(std::span<const std::uint8_t> encoded, std::vector<Uint8>& rgba, Uint32& w, Uint32& h);
/// @brief The colour target of the passes that paint the canvas, which holds premultiplied colour: surfaces
/// alpha-composite onto what is drawn already. `depthOnly`: no colour writes.
SDL_GPUColorTargetDescription paintTarget(bool depthOnly);
/// @brief A pipeline that paints the canvas with vertices its shader makes, without testing depths.
/// @param premultiplied The shader's colour includes its alpha already: what it adds beyond that glows.
Pipeline canvasPipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                        SDL_GPUTextureFormat depth, bool premultiplied = false);
/// A shared depth format for the composited canvas and standalone previews.
SDL_GPUTextureFormat paintDepth(SDL_GPUDevice* device);
} // namespace prkos::paint
