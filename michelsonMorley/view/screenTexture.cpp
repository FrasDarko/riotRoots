#include "view/screenTexture.hpp"

#include <vector>

namespace michelsonMorley::view {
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
    if (!SDL_UpdateTexture(texture, nullptr, rgba.data(), width * 4)) {
        failure = std::string("cannot update the texture: ") + SDL_GetError();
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
