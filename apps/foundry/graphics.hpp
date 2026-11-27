/// @file
/// @brief Exclusive SDL resource ownership and the N1 registered-sprite draw operation.
#pragma once
#include "riot/painterlyRenderer.hpp"
#include <SDL3/SDL.h>
#include <memory>
#include <string>
namespace foundry {
/// @brief Invoke the matching SDL destruction function when a resource leaves scope.
template <auto destroy> struct SdlDelete {
    template <class Resource> void operator()(Resource* resource) const {
        destroy(resource);
    }
};
/// @brief Move-only owner of an SDL resource with its specific destruction operation.
template <class Resource, auto destroy> using SdlOwner = std::unique_ptr<Resource, SdlDelete<destroy>>;
/// @brief Throw std::runtime_error with the SDL diagnostic if a named operation fails.
void checkSdl(bool success, const char* operation);
/// @brief Own renderer, device, shader, render state and sprite on the main video thread.
/// @details Dependents are destroyed first. Draw callers borrow handles only for the current frame.
class Graphics {
public:
    /// @brief Claim the borrowed window, load staged assets and create the available preview backend.
    /// @pre The initialized SDL video subsystem and window outlive this instance.
    explicit Graphics(SDL_Window* window);
    /// @return Borrowed renderer for issuing lab and HUD draws. Ownership stays with this object.
    SDL_Renderer* drawTarget() const {
        return renderer.get();
    }
    /// @return Borrowed device for shared material passes, or null on the software inspection backend.
    SDL_GPUDevice* gpuDevice() const {
        return device.get();
    }
    /// @return Lazily created shared material pass, or null when using the software preview.
    riot::paint::PainterlyRenderer* materialRenderer();
    /// @return Name of the selected backend, valid for the lifetime of this instance.
    const std::string& backendName() const {
        return backend;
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
    SdlOwner<SDL_GPUDevice, SDL_DestroyGPUDevice> device;
    SdlOwner<SDL_Renderer, SDL_DestroyRenderer> renderer;
    std::unique_ptr<SDL_GPUShader, ShaderDelete> shader{nullptr, ShaderDelete{}};
    SdlOwner<SDL_GPURenderState, SDL_DestroyGPURenderState> spriteState;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> sprite;
    std::string backend;
    std::unique_ptr<riot::paint::PainterlyRenderer> painter;
};
} // namespace foundry
