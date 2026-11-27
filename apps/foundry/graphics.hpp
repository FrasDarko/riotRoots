/// @file
/// @brief Exclusive SDL resource ownership and the N1 registered-sprite draw operation.
#pragma once
#include <SDL3/SDL.h>
#include <memory>
#include <stdexcept>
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
    /// @return Name of the selected backend, valid for the lifetime of this instance.
    const std::string& backendName() const {
        return backend;
    }
    /// @brief Bind sprite state, draw the registered texture in drawable pixels and restore default state.
    void drawPlate(const SDL_FRect& rectangle) const;

private:
    struct ShaderDelete {
        SDL_GPUDevice* device = nullptr; ///< Borrowed device outlives every owned shader.
        void operator()(SDL_GPUShader* shader) const {
            SDL_ReleaseGPUShader(device, shader);
        }
    };
    SdlOwner<SDL_GPUDevice, SDL_DestroyGPUDevice> device;
    SdlOwner<SDL_Renderer, SDL_DestroyRenderer> renderer;
    std::unique_ptr<SDL_GPUShader, ShaderDelete> shader{nullptr, ShaderDelete{}};
    SdlOwner<SDL_GPURenderState, SDL_DestroyGPURenderState> spriteState;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> sprite;
    std::string backend;
};
} // namespace foundry
