#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/procgen/vegetation/mapCache.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include <array>
#include <iostream>
#include <vector>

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
    prkos::vegetation::MapCache library(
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
    std::vector<Uint8> frame;
    auto render = [&](float transmission, float sun, bool pair = false) {
        item.transmission = transmission;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        prkos::Viewport viewport{256, 256, 256, 256};
        prkos::Camera camera{{0, -.4}, 1};
        camera.zoom = 250 / camera.pixelsPerMeter(viewport);
        std::array scene{item, item};
        if (pair) {
            // Coincident sheets with distinct tints exercise the tie rule at every covered pixel.
            scene[item.firstAtDepth ? 1 : 0].tint = {.12f, .32f, .18f, 1};
        }
        painter.drawModels({scene.data(), pair ? 2u : 1u}, camera, viewport,
                           {.towardsSun = {-.6f, -.2f, -.74f}, .ambient = .46f, .sun = sun, .rise = 0});
        SdlOwner<SDL_Surface, SDL_DestroySurface> raw(SDL_RenderReadPixels(renderer, nullptr));
        check(bool(raw), "Read model target");
        SdlOwner<SDL_Surface, SDL_DestroySurface> rgba(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32));
        check(bool(rgba), "Convert model target");
        auto* p = static_cast<Uint8*>(rgba->pixels);
        frame.clear();
        size_t sum = 0;
        for (int y = 0; y < raw->h; ++y) {
            frame.insert(frame.end(), p + y * rgba->pitch, p + y * rgba->pitch + raw->w * 4);
            for (int x = 0; x < raw->w * 4; ++x) {
                sum += p[y * rgba->pitch + x];
            }
        }
        return sum;
    };
    check(render(.8f, .8f) > render(0, .8f), "Missing transmitted sunlight");
    check(render(.8f, 0) == render(0, 0), "Transmission with no sunlight");
    painter.releaseModel(item.model);

    // Compare the opaque sheet to the ordinary alpha-test pipeline with a fully passing mask.
    // Keep this sheet flat so no primitive overlaps another within either draw.
    leaf.geometry = "splineSurface";
    leaf.bend = 0;
    leaf.twist = 0;
    auto sheet = build::Library{}.prepare(leaf, materials, {}, 32, false).full;
    auto& material = sheet.materials.front();
    check(material.doubleSided, "Expected an open sheet");
    auto drawSheet = [&](prkos::model::AlphaMode mode, float alpha) {
        material.alphaMode = mode;
        material.baseColour[3] = alpha;
        material.alphaCutoff = .5f;
        item.model = painter.uploadModel(sheet);
        auto pixels = render(.8f, .8f);
        painter.releaseModel(item.model);
        return pixels;
    };
    using Mode = prkos::model::AlphaMode;
    const auto solid = drawSheet(Mode::Opaque, 1);
    material.alphaMode = Mode::Opaque;
    item.model = painter.uploadModel(sheet);
    render(.8f, .8f, true);
    const auto reference = frame;
    item.firstAtDepth = true;
    render(.8f, .8f, true);
    check(reference == frame, "Reversed opaque layers changed the visible petal");
    painter.releaseModel(item.model);
    check(solid == drawSheet(Mode::Mask, 1), "Opaque and masked sheet lighting differ");
    check(solid != drawSheet(Mode::Mask, .2f), "Masked fragments ignored cutoff");
    check(solid != drawSheet(Mode::Blend, .45f), "Blended sheet lost opacity");
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore window");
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
