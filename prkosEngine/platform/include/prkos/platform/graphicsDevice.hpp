/// @file
/// @brief The GPU device and the 2D compositor that presents to a window.
/// @details Hardware mode creates an SDL GPU device (Vulkan with SPIR-V shaders) and an SDL renderer
/// on the same device, so engine render passes and 2D drawing share one swapchain. When no hardware
/// device is available the constructor falls back to SDL's software renderer: gpu() is then null and
/// callers draw flat previews only.
///
/// @code
///   prkos::platform::GraphicsDevice graphics(window.handle());
///   if (graphics.gpu()) {
///       prkos::paint::PainterlyRenderer painter(graphics.gpu(), graphics.renderer(),
///                                              prkos::platform::assetRoot());
///   }
///   SDL_RenderClear(graphics.renderer());
///   // ... draw ...
///   SDL_RenderPresent(graphics.renderer());
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"
#include <filesystem>
#include <string>

namespace prkos::platform {
/// @brief Owns the GPU device and renderer for one window on the video thread.
/// @details The device is destroyed after the renderer. Objects created from either handle must be
/// destroyed before this one.
class GraphicsDevice {
public:
    /// @brief Claim the borrowed window for hardware rendering, or for the software fallback.
    /// @pre The window and its VideoSession outlive this object.
    /// @throws std::runtime_error when neither backend can be created.
    explicit GraphicsDevice(SDL_Window* window, bool allowSoftwareVulkan = false);
    /// @return Borrowed 2D compositor. Never null.
    SDL_Renderer* renderer() const {
        return compositor.get();
    }
    /// @return Borrowed GPU device, or null on the software fallback.
    SDL_GPUDevice* gpu() const {
        return device.get();
    }
    /// @return Driver name such as "vulkan", or "software".
    const std::string& backendName() const {
        return backend;
    }

private:
    SdlOwner<SDL_GPUDevice, SDL_DestroyGPUDevice> device;
    SdlOwner<SDL_Renderer, SDL_DestroyRenderer> compositor;
    std::string backend;
};

/// @return The `assets` folder staged beside the running executable.
/// @throws std::runtime_error when SDL cannot locate the executable.
std::filesystem::path assetRoot();
} // namespace prkos::platform
