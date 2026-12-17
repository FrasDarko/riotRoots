/// @file
/// @brief Foundry's graphics shell: the engine device plus the editor's own drawing resources.
/// @details The engine's platform layer owns the GPU device and compositor. This class adds what only
/// Foundry needs: the lazily created material renderer and the registered foot-plate sprite used by
/// the metric fixture scene.
#pragma once
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include <memory>
#include <string>
namespace foundry {
using prkos::platform::checkSdl;
using prkos::platform::SdlDelete;
using prkos::platform::SdlOwner;
/// @brief Own the device, sprite shader, render state and sprite on the main video thread.
/// @details Dependents are destroyed first. Draw callers borrow handles only for the current frame.
class Graphics {
public:
    /// @brief Claim the borrowed window, load staged assets and create the available preview backend.
    /// @pre The initialized SDL video subsystem and window outlive this instance.
    explicit Graphics(SDL_Window* window);
    /// @return Borrowed renderer for issuing lab and HUD draws. Ownership stays with this object.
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
    /// @brief Draw the registered foot-plate texture on the SDL video thread.
    /// @param rectangle Destination in drawable pixels at unit renderer scale, measured from its top left.
    /// @pre The caller uses the default GPU render state.
    /// @post A successful GPU draw restores the default render state.
    /// @throws std::runtime_error if setting render state or drawing the texture fails.
    void drawPlate(const SDL_FRect& rectangle) const;

private:
    struct ShaderDelete {
        SDL_GPUDevice* device = nullptr; ///< Borrowed device outlives every owned shader.
        void operator()(SDL_GPUShader* handle) const {
            SDL_ReleaseGPUShader(device, handle);
        }
    };
    // Declaration order is destruction order in reverse: the device must be released last.
    prkos::platform::GraphicsDevice device;
    std::unique_ptr<SDL_GPUShader, ShaderDelete> shader{nullptr, ShaderDelete{}};
    SdlOwner<SDL_GPURenderState, SDL_DestroyGPURenderState> spriteState;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> sprite;
    std::unique_ptr<prkos::paint::PainterlyRenderer> painter;
};
} // namespace foundry
