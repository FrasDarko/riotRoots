#pragma once

#include <SDL3/SDL.h>
#include <memory>
#include <stdexcept>
#include <string>

namespace foundry {
// Use the matching SDL destroy function even if a later resource fails to initialize.
template <auto Destroy> struct SdlDelete {
    template <class Resource> void operator()(Resource* resource) const {
        Destroy(resource);
    }
};
template <class Resource, auto Destroy> using SdlOwner = std::unique_ptr<Resource, SdlDelete<Destroy>>;

void check_sdl(bool success, const char* operation);
struct ShaderDelete {
    SDL_GPUDevice* device = nullptr;
    void operator()(SDL_GPUShader* shader) const {
        SDL_ReleaseGPUShader(device, shader);
    }
};

struct Graphics {
    explicit Graphics(SDL_Window* window);
    SdlOwner<SDL_GPUDevice, SDL_DestroyGPUDevice> device;
    SdlOwner<SDL_Renderer, SDL_DestroyRenderer> renderer;
    std::unique_ptr<SDL_GPUShader, ShaderDelete> shader;
    SdlOwner<SDL_GPURenderState, SDL_DestroyGPURenderState> sprite_state;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> sprite;
    std::string backend;
};
} // namespace foundry
