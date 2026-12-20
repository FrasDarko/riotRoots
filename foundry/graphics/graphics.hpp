/// @file
/// @brief Foundry's graphics shell: the engine device and the renderer of the level's materials.
/// @details The engine's platform layer owns the GPU device and compositor. This class adds what only
/// Foundry needs: the lazily created material renderer.
#pragma once
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include <memory>
#include <string>
namespace foundry {
using prkos::platform::checkSdl;
using prkos::platform::SdlDelete;
using prkos::platform::SdlOwner;
/// @brief Own the device and the material renderer on the main video thread.
/// @details Dependents are destroyed first. Draw callers borrow handles only for the current frame.
class Graphics {
public:
    /// @brief Claim the borrowed window and create the available preview backend.
    /// @pre The initialized SDL video subsystem and window outlive this instance.
    explicit Graphics(SDL_Window* window);
    /// @return Borrowed renderer for issuing canvas and HUD draws. Ownership stays with this object.
    SDL_Renderer* drawTarget() const {
        return device.renderer();
    }
    /// @return Borrowed device for shared material passes, or null on the software inspection backend.
    SDL_GPUDevice* gpuDevice() const {
        return device.gpu();
    }
    /// @return Lazily created shared material pass, or null when using the software preview.
    prkos::paint::PainterlyRenderer* materialRenderer();
    /// @return Name of the selected backend, valid for the lifetime of this instance.
    const std::string& backendName() const {
        return device.backendName();
    }

private:
    // Declaration order is destruction order in reverse: the device must be released last.
    prkos::platform::GraphicsDevice device;
    std::unique_ptr<prkos::paint::PainterlyRenderer> painter;
};
} // namespace foundry
