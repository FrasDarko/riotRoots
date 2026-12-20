// engine.render.texture-store: the textures that are filled again and again (TextureStore). What is given
// back is counted once however often it is given back, what was never handed out is not counted, a store that
// is asked to keep less releases it, and one that may not make more says so and keeps what it has.
//
// It needs an SDL GPU device (no window) and exits with 77, skipped, without one.
#include "render/src/gpuResources.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace prkos::paint;

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void run(SDL_GPUDevice* device) {
    constexpr Uint32 n = 64;
    constexpr size_t one = size_t{n} * n * 4;
    const std::vector<std::uint8_t> pixels(one, 200);
    const auto format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const auto add = [&](TextureStore& store) { return store.add(pixels.data(), n, n, format, 4); };

    TextureStore store(device);
    require(store.stagingBytes() == 0 && store.usedBytes() == 0, "A new store holds something");
    store.keepFree(3 * one);
    store.prepare(8, n, n, format, 4);
    require(store.freeBytes() == 3 * one, "More is made ready than may be kept");

    // the same few textures go round, however long
    for (int round = 0; round < 200; round++) {
        Texture a = add(store), b = add(store);
        require(store.usedBytes() == 2 * one && store.freeBytes() == one, "What is handed out is miscounted");
        if (round % 3) {
            store.submit();
        }
        store.giveBack(std::move(a));
        store.giveBack(std::move(b));
        require(store.usedBytes() == 0 && store.freeBytes() == 3 * one, "What comes back is miscounted");
    }
    store.submit();
    require(SDL_WaitForGPUIdle(device), "The uploads are not finished");

    // twice, nothing, and one of somewhere else
    Texture twice = add(store);
    store.giveBack(std::move(twice));
    store.giveBack(std::move(twice)); // NOLINT: what is left of it
    store.giveBack({});
    size_t elsewhere = 0;
    store.giveBack(uploadPixels(device, pixels.data(), n, n, format, 4, elsewhere));
    require(store.usedBytes() == 0 && store.freeBytes() == 3 * one,
            "A texture given back twice counts twice");

    // no more than it may make: what it has goes on
    store.refuseAbove(3 * one);
    Texture a = add(store), b = add(store), c = add(store);
    bool refused = false;
    try {
        add(store);
    } catch (const std::exception&) {
        refused = true;
    }
    require(refused && store.usedBytes() == 3 * one && store.freeBytes() == 0,
            "A store without room does not say so, or loses what it has");
    store.submit();
    store.giveBack(std::move(b));
    b = add(store);
    require(b && store.usedBytes() == 3 * one, "What comes back is not used again");

    store.giveBack(std::move(a));
    store.giveBack(std::move(c));
    store.keepFree(one);
    require(store.freeBytes() == one, "A store keeps more than asked");
    store.keepFree(0); // also what was added and never submitted
    store.giveBack(std::move(b));
    require(store.freeBytes() == 0 && store.usedBytes() == 0, "An emptied store holds something");
    store.submit();
}
} // namespace

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError() << '\n';
        return 77;
    }
    int result = 0;
    if (SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr)) {
        try {
            run(device);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        SDL_DestroyGPUDevice(device);
    } else {
        std::cerr << "skipped, no GPU device: " << SDL_GetError() << '\n';
        result = 77;
    }
    SDL_Quit();
    return result;
}
