/// @file
/// @brief Pictures on the window's compositor: one SDL texture per picture shown (the preview, an atlas),
/// updated only when a new picture arrives, never per frame; and captures written as PNG.
/// @details `ScreenTexture` keeps one `SDL_Texture` (RGBA8, sRGB bytes as `DisplayImage` has them) and
/// copies a GPU frame with `present` or uploads bytes with `upload` when the picture changes.
/// A picture of another size makes a new texture. Draw it with
/// `ImGui::Image(texture.id(), size)` or a draw list's `AddImage`.
///
/// Captures: `saveWindow` reads the window's drawn frame back (call after the interface is submitted and
/// before presenting, as Puppetworks does) and `saveImage` writes a picture alone — the clean capture of the
/// preview, without overlays. Both return what went wrong instead of throwing (the frame loop never throws).
///
/// Only `GpuPicture` can be used off the compositor's thread.
///
/// @code
///   using namespace michelsonMorley::view;
///   ScreenTexture preview(renderer);
///   if (newResult) { preview.upload(picture.width, picture.height, picture.rgba, /*nearest=*/false); }
///   ImGui::Image(preview.id(), {w, h});
///   std::string error = saveImage(picture.width, picture.height, picture.rgba, "clean.png");
/// @endcode
#pragma once
#include <SDL3/SDL.h>
#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley::view {
/// @brief An immutable frame while held by the preview. Only GPU operations may touch it off the UI thread.
struct GpuPicture {
    std::shared_ptr<SDL_GPUDevice> device;
    SDL_GPUTexture* texture = nullptr;
    int width = 0, height = 0;
    GpuPicture() = default;
    ~GpuPicture();
    GpuPicture(const GpuPicture&) = delete;
    GpuPicture& operator=(const GpuPicture&) = delete;

    /// Explicit download for windowless validation, outside playback timing.
    std::vector<std::uint8_t> download() const;
};

class ScreenTexture {
public:
    /// @param renderer Borrowed; must outlive this object.
    explicit ScreenTexture(SDL_Renderer* renderer);
    ~ScreenTexture();
    ScreenTexture(const ScreenTexture&) = delete;
    ScreenTexture& operator=(const ScreenTexture&) = delete;

    /// @brief Upload a picture: RGBA8, sRGB, straight alpha, row 0 at the top (`width * height * 4` bytes).
    /// @param nearest Sample nearest (diagnostic grids keep their cells) instead of linear.
    /// @return Whether it worked; on failure the texture is released and `error()` says why.
    bool upload(int width, int height, std::span<const std::uint8_t> rgba, bool nearest);
    /// @brief Release the texture (the window goes, or nothing is to be shown).
    void clear();
    /// Copy an RGBA8 GPU frame to the compositor on the same device, without mapping it.
    bool present(const GpuPicture& picture);

    bool empty() const {
        return texture == nullptr;
    }
    int width() const {
        return w;
    }
    int height() const {
        return h;
    }
    /// @return The texture for Dear ImGui's SDL renderer backend.
    ImTextureID id() const {
        return ImTextureID(reinterpret_cast<std::uintptr_t>(texture));
    }
    const std::string& error() const {
        return failure;
    }
    /// The owner's serial of the picture uploaded last (for "upload only when it changed").
    std::uint64_t source = ~std::uint64_t(0);

private:
    bool prepare(int width, int height, bool nearest);
    SDL_Renderer* renderer;
    SDL_Texture* texture = nullptr;
    int w = 0, h = 0;
    bool sampledNearest = false;
    std::string failure;
};

/// @brief Save the window's drawn frame. @return Empty on success, else what went wrong.
std::string saveWindow(SDL_Renderer* renderer, const std::filesystem::path& file);
/// @brief Save a picture (RGBA8, row 0 at the top). @return Empty on success, else what went wrong.
std::string saveImage(int width, int height, std::span<const std::uint8_t> rgba,
                      const std::filesystem::path& file);
} // namespace michelsonMorley::view
