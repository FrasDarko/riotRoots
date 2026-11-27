#include "graphics.hpp"

namespace foundry {
void check_sdl(bool success, const char* operation) {
    if (!success) {
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
    }
}

Graphics::Graphics(SDL_Window* window) {
    const char* base = SDL_GetBasePath();
    check_sdl(base != nullptr, "Locate application resources");
    const std::string assets = std::string(base) + "assets/";
    const auto options = SDL_CreateProperties();
    check_sdl(options != 0, "Create GPU options");
    const bool configured =
        SDL_SetBooleanProperty(options, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true) &&
        SDL_SetBooleanProperty(options,
                               SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, true);
    if (configured) {
        device.reset(SDL_CreateGPUDeviceWithProperties(options));
    }
    SDL_DestroyProperties(options);
    check_sdl(configured, "Set GPU options");
    if (device) {
        renderer.reset(SDL_CreateGPURenderer(device.get(), window));
        check_sdl(renderer != nullptr, "Claim window for SDL GPU");
        const auto properties = SDL_GetGPUDeviceProperties(device.get());
        backend = SDL_GetGPUDeviceDriver(device.get());
        SDL_Log("GPU: %s | %s | %s | %s | shader format mask 0x%x", backend.c_str(),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown adapter"),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown driver"),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING,
                                      "unknown driver version"),
                SDL_GetGPUShaderFormats(device.get()));
        size_t bytes = 0;
        std::unique_ptr<void, decltype(&SDL_free)> code(SDL_LoadFile((assets + "sprite.spv").c_str(), &bytes),
                                                        SDL_free);
        check_sdl(code != nullptr, "Read compiled sprite shader");
        SDL_GPUShaderCreateInfo info{};
        info.code = static_cast<const Uint8*>(code.get());
        info.code_size = bytes;
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.entrypoint = "main";
        info.num_samplers = 1;
        shader = {SDL_CreateGPUShader(device.get(), &info), ShaderDelete{device.get()}};
        check_sdl(shader != nullptr, "Create SPIR-V sprite shader");
        SDL_GPURenderStateCreateInfo state{};
        state.fragment_shader = shader.get();
        sprite_state.reset(SDL_CreateGPURenderState(renderer.get(), &state));
        check_sdl(sprite_state != nullptr, "Create sprite shader state");
    } else {
        SDL_Log("Hardware SDL GPU unavailable: %s", SDL_GetError());
        renderer.reset(SDL_CreateRenderer(window, "software"));
        check_sdl(renderer != nullptr, "Create SDL software preview");
        backend = "software";
    }
    SdlOwner<SDL_Surface, SDL_DestroySurface> surface(SDL_LoadPNG((assets + "foot-plate.png").c_str()));
    check_sdl(surface != nullptr, "Load foot plate");
    sprite.reset(SDL_CreateTextureFromSurface(renderer.get(), surface.get()));
    check_sdl(sprite != nullptr, "Upload foot plate");
    check_sdl(SDL_SetTextureBlendMode(sprite.get(), SDL_BLENDMODE_BLEND), "Set sprite transparency");
}
} // namespace foundry
