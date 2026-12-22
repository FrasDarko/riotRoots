#include "prkos/platform/graphicsDevice.hpp"

namespace prkos::platform {
GraphicsDevice::GraphicsDevice(SDL_Window* window, bool allowSoftwareVulkan) {
    // Hardware mode requires a real Vulkan adapter and precompiled SPIR-V. Select software only
    // when device acquisition fails, so errors after acquisition remain visible.
    const auto options = SDL_CreateProperties();
    checkSdl(options != 0, "Create GPU options");
    const bool configured =
        SDL_SetBooleanProperty(options, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true) &&
        SDL_SetBooleanProperty(options,
                               SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN,
                               !allowSoftwareVulkan);
    if (configured) {
        device.reset(SDL_CreateGPUDeviceWithProperties(options));
    }
    SDL_DestroyProperties(options);
    checkSdl(configured, "Set GPU options");

    if (device) {
        compositor.reset(SDL_CreateGPURenderer(device.get(), window));
        checkSdl(compositor != nullptr, "Claim window for SDL GPU");
        const auto properties = SDL_GetGPUDeviceProperties(device.get());
        backend = SDL_GetGPUDeviceDriver(device.get());
        SDL_Log("GPU: %s | %s | %s | %s | shader format mask 0x%x", backend.c_str(),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown adapter"),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown driver"),
                SDL_GetStringProperty(properties, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING,
                                      "unknown driver version"),
                SDL_GetGPUShaderFormats(device.get()));
    } else {
        SDL_Log("Hardware SDL GPU unavailable: %s", SDL_GetError());
        compositor.reset(SDL_CreateRenderer(window, "software"));
        checkSdl(compositor != nullptr, "Create SDL software preview");
        backend = "software";
    }
}

std::filesystem::path assetRoot() {
    const char* base = SDL_GetBasePath();
    checkSdl(base != nullptr, "Locate application resources");
    return std::filesystem::path(base) / "assets";
}
} // namespace prkos::platform
