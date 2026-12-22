#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/field.hpp"
#include <algorithm>
#include <iostream>

namespace {
namespace veg = prkos::vegetation;
using namespace prkos::platform;
void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}
std::vector<Uint8> read(SDL_Renderer* renderer, SDL_Texture* texture) {
    checkSdl(SDL_SetRenderTarget(renderer, texture), "Select field");
    SdlOwner<SDL_Surface, SDL_DestroySurface> raw(SDL_RenderReadPixels(renderer, nullptr));
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore window");
    checkSdl(bool(raw), "Read field");
    SdlOwner<SDL_Surface, SDL_DestroySurface> rgba(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32));
    checkSdl(bool(rgba), "Convert field");
    std::vector<Uint8> pixels;
    for (int y = 0; y < rgba->h; ++y) {
        auto* row = static_cast<Uint8*>(rgba->pixels) + y * rgba->pitch;
        pixels.insert(pixels.end(), row, row + 4 * rgba->w);
    }
    return pixels;
}
int run() {
    VideoSession video;
    Window window({.title = "Nursery field tests", .hidden = true});
    GraphicsDevice device(window.handle(), true);
    if (!device.gpu()) {
        return 77;
    }
    prkos::paint::FieldRenderer renderer(device.gpu(), device.renderer(), assetRoot());
    veg::Library library;
    auto field = veg::plantField(library, veg::meadow(true));
    renderer.upload(library, field);
    auto bytes = renderer.stats().staticBytes;
    veg::View view;
    view.width = 1000;
    view.height = 160;
    view.scale = 10;
    view.soil = false;
    view.frame.wind = 0;
    auto pixels = [&] { return read(device.renderer(), renderer.draw(field, view)); };
    view.frame.growth = 0;
    auto empty = pixels();
    check(renderer.stats().draws == 0 &&
              std::all_of(empty.begin(), empty.end(), [](auto p) { return p == 0; }),
          "Hidden field");
    view.frame.growth = 1;
    for (auto mode : {veg::Grass::Blades, veg::Grass::Tufts, veg::Grass::Strip}) {
        view.grass = mode;
        auto grown = pixels();
        check(grown != empty && renderer.stats().draws == 1, "Grass batch");
        check(renderer.stats().triangles == (mode == veg::Grass::Blades  ? 30000u
                                             : mode == veg::Grass::Tufts ? 10000u
                                                                         : 1600u),
              "Triangle budget");
    }
    view.scale = 150;
    view.centre.x = 48;
    auto rest = pixels();
    view.contacts[0] = {{48, 0}, 1, .9, veg::Plane::Front};
    check(rest == pixels(), "Touch crossed planes");
    view.contacts[0].plane = veg::Plane::Ground;
    check(rest != pixels() && renderer.stats().staticBytes == bytes, "Touch in still air");
    view.contacts = {};
    view.frame.wind = 1;
    view.frame.seconds = .627;
    check(rest != pixels(), "Missing wind");
    view.soil = true;
    view.moss = false;
    auto bare = pixels();
    view.moss = true;
    check(bare != pixels(), "Missing moss");
    library = veg::makeLibrary(std::array<veg::Species, 1>{});
    field = veg::plantField(library, veg::meadow());
    renderer.upload(library, field);
    view.height = 640;
    view.flowers = false;
    auto grass = pixels();
    view.flowers = true;
    check(grass != pixels(), "Missing flower instances");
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
