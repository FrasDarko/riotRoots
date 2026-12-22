#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "studio/maps.hpp"
#include <iostream>

namespace {
using namespace prkos::platform;
namespace build = prkos::construction;
void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}
int run() {
    VideoSession video;
    Window window({.title = "Nursery material tests", .hidden = true});
    GraphicsDevice device(window.handle(), true);
    if (!device.gpu()) {
        return 77;
    }
    auto* renderer = device.renderer();
    prkos::paint::PainterlyRenderer painter(device.gpu(), renderer, assetRoot());
    auto materials = build::loadMaterials(assetRoot() / "materials/surfaces.json");
    build::Tone tone;
    nursery::MapCache library(
        materials, tone, [&](const auto& m) { return painter.uploadMaps(m).id; },
        [&](std::uint32_t id) { painter.releaseModel({id}); });
    bool wait = false;
    build::Recipe leaf;
    leaf.anatomy.type = build::Venation::Pinnate;
    leaf.stack = {{build::Channel::Height, build::Mask::Veins},
                  {build::Channel::Thickness, build::Mask::All, build::Blend::Replace, 1, 1, {.1f, 0, 0}}};
    const auto key = build::mapRecipe(leaf);
    auto bind = [&](double pixels, const build::Recipe& r) {
        prkos::paint::ModelInstance item{};
        auto binding = library.request(r, pixels, wait);
        item.maps = {binding.maps};
        item.mapDetail = binding.mapDetail;
        item.transmission = binding.transmission;
        return item;
    };
    library.beginFrame();
    check(!bind(360, key).maps, "First request blocked on baking");
    auto start = SDL_GetTicks();
    while (!library.count() && SDL_GetTicks() - start < 5000) {
        SDL_Delay(1);
        library.beginFrame();
    }
    auto item = bind(360, key);
    check(item.maps && item.transmission > 0 && item.mapDetail == 1, "Missing asynchronous material");
    const auto bytes = library.bytes();
    leaf.twist = -32;
    check(bind(400, build::mapRecipe(leaf)).maps == item.maps && library.count() == 1, "Unshared material");
    auto data = build::Library{}.prepare(leaf, materials, {}, 32, false);

    item.model = painter.uploadModel(data.full);
    constexpr prkos::model::JointMatrix matrix{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0};
    item.palette = {&matrix, 1};
    SdlOwner<SDL_Texture, SDL_DestroyTexture> target(
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 256, 256));
    checkSdl(target && SDL_SetRenderTarget(renderer, target.get()), "Select model target");
    auto render = [&](float transmission, float sun) {
        item.transmission = transmission;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        prkos::Viewport viewport{256, 256, 256, 256};
        prkos::Camera camera{{0, -.4}, 1};
        camera.zoom = 250 / camera.pixelsPerMeter(viewport);
        painter.drawModels({&item, 1}, camera, viewport,
                           {.towardsSun = {-.6f, -.2f, -.74f}, .ambient = .46f, .sun = sun, .rise = 0});
        SdlOwner<SDL_Surface, SDL_DestroySurface> raw(SDL_RenderReadPixels(renderer, nullptr));
        check(bool(raw), "Read model target");
        SdlOwner<SDL_Surface, SDL_DestroySurface> rgba(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32));
        check(bool(rgba), "Convert model target");
        auto* p = static_cast<Uint8*>(rgba->pixels);
        size_t sum = 0;
        for (int y = 0; y < raw->h; ++y) {
            for (int x = 0; x < raw->w * 4; ++x) {
                sum += p[y * rgba->pitch + x];
            }
        }
        return sum;
    };
    check(render(.8f, .8f) > render(0, .8f), "Missing transmitted sunlight");
    check(render(.8f, 0) == render(0, 0), "Transmission with no sunlight");
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore window");
    painter.releaseModel(item.model);
    wait = true;
    auto far = bind(80, key);
    check(far.maps && far.mapDetail == 0 && far.transmission == 0 && library.bytes() > bytes, "Far LOD");
    for (int i = 0; i < 8; ++i) {
        library.beginFrame();
        auto variant = key;
        variant.gradient = .1f * i;
        check(bool(bind(800, variant).maps), "Eviction lost active set");
        check(library.bytes() <= 32 * 1024 * 1024, "Map cache exceeded budget");
    }
    check(library.count() < 8, "Missing LRU eviction");
    for (int i = 0; i < 181; ++i) {
        library.beginFrame();
    }
    check(library.bytes() == 0 && library.count() == 0, "Unused maps retained");
    return 0;
}
} // namespace
int main() {
    try {
        return run();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}