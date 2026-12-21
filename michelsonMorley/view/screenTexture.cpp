#include "view/screenTexture.hpp"

#include <vector>

namespace michelsonMorley::view {
GpuPicture::~GpuPicture() {
    if (texture) {
        SDL_ReleaseGPUTexture(device.get(), texture);
    }
}

std::vector<std::uint8_t> GpuPicture::download() const {
    std::vector<std::uint8_t> bytes;
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = Uint32(width) * Uint32(height) * 4;
    SDL_GPUTransferBuffer* buffer = SDL_CreateGPUTransferBuffer(device.get(), &info);
    if (!buffer) {
        return {};
    }
    if (SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device.get())) {
        SDL_GPUTextureRegion src{};
        src.texture = texture;
        src.w = Uint32(width);
        src.h = Uint32(height);
        src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = buffer;
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
        if (SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd)) {
            if (SDL_WaitForGPUFences(device.get(), true, &fence, 1)) {
                if (auto* data =
                        static_cast<std::uint8_t*>(SDL_MapGPUTransferBuffer(device.get(), buffer, false))) {
                    bytes.assign(data, data + info.size);
                    SDL_UnmapGPUTransferBuffer(device.get(), buffer);
                }
            }
            SDL_ReleaseGPUFence(device.get(), fence);
        }
    }
    SDL_ReleaseGPUTransferBuffer(device.get(), buffer);
    return bytes;
}

ScreenTexture::ScreenTexture(SDL_Renderer* target) : renderer(target) {}

ScreenTexture::~ScreenTexture() {
    clear();
}

void ScreenTexture::clear() {
    if (texture) {
        SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    w = h = 0;
}

bool ScreenTexture::upload(int width, int height, std::span<const std::uint8_t> rgba, bool nearest) {
    failure.clear();
    if (width <= 0 || height <= 0 || rgba.size() < std::size_t(width) * std::size_t(height) * 4) {
        clear();
        failure = "no picture";
        return false;
    }
    if (!prepare(width, height, nearest)) {
        return false;
    }
    if (!SDL_UpdateTexture(texture, nullptr, rgba.data(), width * 4)) {
        failure = std::string("cannot update the texture: ") + SDL_GetError();
        clear();
        return false;
    }
    return true;
}

bool ScreenTexture::prepare(int width, int height, bool nearest) {
    if (!texture || width != w || height != h) {
        clear();
        texture =
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height);
        if (!texture) {
            failure = std::string("cannot make a texture: ") + SDL_GetError();
            return false;
        }
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        w = width;
        h = height;
        sampledNearest = !nearest; // forces the scale mode below
    }
    if (sampledNearest != nearest) {
        SDL_SetTextureScaleMode(texture, nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        sampledNearest = nearest;
    }
    return true;
}

bool ScreenTexture::present(const GpuPicture& picture) {
    failure.clear();
    if (SDL_GetGPURendererDevice(renderer) != picture.device.get() ||
        !prepare(picture.width, picture.height, false)) {
        return false;
    }
    SDL_GPUTextureLocation from{}, to{};
    from.texture = picture.texture;
    to.texture = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
        SDL_GetTextureProperties(texture), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    if (!to.texture) {
        failure = "the compositor has no native RGBA texture";
        clear();
        return false;
    }
    auto* cmd = SDL_AcquireGPUCommandBuffer(picture.device.get());
    if (!cmd) {
        failure = SDL_GetError();
        clear();
        return false;
    }
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_CopyGPUTextureToTexture(copy, &from, &to, Uint32(w), Uint32(h), 1, false);
    SDL_EndGPUCopyPass(copy);
    // The renderer samples its own texture later on the same queue. No fence on the UI thread.
    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        failure = SDL_GetError();
        clear();
        return false;
    }
    return true;
}

std::string saveWindow(SDL_Renderer* renderer, const std::filesystem::path& file) {
    SDL_Surface* pixels = SDL_RenderReadPixels(renderer, nullptr);
    if (!pixels) {
        return std::string("cannot read the window's picture: ") + SDL_GetError();
    }
    const bool saved = SDL_SavePNG(pixels, file.string().c_str());
    SDL_DestroySurface(pixels);
    return saved ? std::string() : std::string("cannot save ") + file.string() + ": " + SDL_GetError();
}

std::string saveImage(int width, int height, std::span<const std::uint8_t> rgba,
                      const std::filesystem::path& file) {
    if (width <= 0 || height <= 0 || rgba.size() < std::size_t(width) * std::size_t(height) * 4) {
        return "no picture to save";
    }
    std::vector<std::uint8_t> copy(rgba.begin(), rgba.begin() + std::ptrdiff_t(width) * height * 4);
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, copy.data(), width * 4);
    if (!surface) {
        return std::string("cannot wrap the picture: ") + SDL_GetError();
    }
    const bool saved = SDL_SavePNG(surface, file.string().c_str());
    SDL_DestroySurface(surface);
    return saved ? std::string() : std::string("cannot save ") + file.string() + ": " + SDL_GetError();
}
} // namespace michelsonMorley::view
