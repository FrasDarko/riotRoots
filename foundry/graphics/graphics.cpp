#include "graphics.hpp"

namespace foundry {
Graphics::Graphics(SDL_Window* window) : device(window) {
    const auto assets = prkos::platform::assetRoot();
    if (device.gpu()) {
        // SDL consumes the shader bytes during creation. Only the shader and its device survive.
        size_t bytes = 0;
        std::unique_ptr<void, decltype(&SDL_free)> code(
            SDL_LoadFile((assets / "shaders" / "sprite.spv").string().c_str(), &bytes), SDL_free);
        checkSdl(code != nullptr, "Read compiled sprite shader");
        SDL_GPUShaderCreateInfo info{};
        info.code = static_cast<const Uint8*>(code.get());
        info.code_size = bytes;
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.entrypoint = "main";
        info.num_samplers = 1;
        shader = {SDL_CreateGPUShader(device.gpu(), &info), ShaderDelete{device.gpu()}};
        checkSdl(shader != nullptr, "Create SPIR-V sprite shader");
        SDL_GPURenderStateCreateInfo state{};
        state.fragment_shader = shader.get();
        spriteState.reset(SDL_CreateGPURenderState(device.renderer(), &state));
        checkSdl(spriteState != nullptr, "Create sprite shader state");
    }
    SdlOwner<SDL_Surface, SDL_DestroySurface> surface(
        SDL_LoadPNG((assets / "sprites" / "foot-plate.png").string().c_str()));
    checkSdl(surface != nullptr, "Load foot plate");
    sprite.reset(SDL_CreateTextureFromSurface(device.renderer(), surface.get()));
    checkSdl(sprite != nullptr, "Upload foot plate");
    checkSdl(SDL_SetTextureBlendMode(sprite.get(), SDL_BLENDMODE_BLEND), "Set sprite transparency");
}
prkos::paint::PainterlyRenderer* Graphics::materialRenderer() {
    if (device.gpu() && !painter) {
        painter = std::make_unique<prkos::paint::PainterlyRenderer>(device.gpu(), device.renderer(),
                                                                    prkos::platform::assetRoot(), true);
    }
    return painter.get();
}
void Graphics::drawPlate(const SDL_FRect& rectangle) const {
    if (spriteState) {
        checkSdl(SDL_SetGPURenderState(device.renderer(), spriteState.get()), "Bind sprite shader");
    }
    checkSdl(SDL_RenderTexture(device.renderer(), sprite.get(), nullptr, &rectangle),
             "Draw registered texture");
    if (spriteState) {
        checkSdl(SDL_SetGPURenderState(device.renderer(), nullptr), "Restore standard render state");
    }
}
} // namespace foundry
