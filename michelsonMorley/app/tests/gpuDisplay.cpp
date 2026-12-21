// Application integration test. A worker produces the playback image for a hidden SDL GPU renderer.
#include "app/gpuPreview.hpp"
#include "studio/display.hpp"
#include "view/screenTexture.hpp"

#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"

#include <cmath>
#include <future>
#include <iostream>
#include <stdexcept>

namespace {
using namespace michelsonMorley;
using namespace prkos::platform;
namespace aether = prkos::aether;

void check(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

void exercise(SDL_Renderer* renderer) {
    const auto assets = assetRoot();
    const view::PictureCache cache(assets);
    const GpuPreview gpu(cache, assets / "shaders" / "aether", renderer);
    check(gpu.canPresent(), "the compositor device was not shared");
    view::ScreenTexture screen(renderer);
    PreviewScene scene = newScene("display", "Display");
    scene.background = {.04f, .12f, .2f};
    scene.fog.visible = false;
    SceneObstacle wall;
    wall.id = "wall";
    wall.colour = {.9f, .3f, .01f};
    wall.shape.kind = ShapeKind::Block;
    wall.shape.widthM = wall.shape.heightM = 2;
    scene.obstacles.push_back(wall);
    PreviewRun run({.gpu = gpu.renderer()});
    run.setScenario(
        std::make_shared<const RunScenario>(makeScenario(scene, {}, {.profile = aether::Profile::Low})));
    run.seek(1);
    RenderRequest request{.output = {65, 37}, .renderer = Renderer::Gpu};
    const auto hdr = run.render(request);
    check(hdr->gpu && !hdr->reference.output.cells.empty(), "missing HDR reference: " + gpu.status());
    const auto expected = displayFinal(*hdr, {});
    request.gpuDisplay = std::make_shared<const DisplaySettings>();
    auto playback = [&] { return std::async(std::launch::async, [&] { return run.render(request); }).get(); };
    const auto frame = playback();
    check(frame->gpu && frame->gpuPicture && frame->reference.output.cells.empty() &&
              frame->gpu->readBackMs == 0 && frame->gpu->frameMs == 0,
          "playback read the HDR frame back");
    const auto compare = [](const PreviewFrame& result, const DisplayImage& reference) {
        check(result.gpuPicture != nullptr, "the GPU display fell back to the CPU");
        auto pixels = result.gpuPicture->download();
        check(pixels.size() == reference.rgba.size(), "wrong display size");
        for (std::size_t k = 0; k < pixels.size(); ++k) {
            check(std::abs(int(pixels[k]) - int(reference.rgba[k])) <= 1, "wrong GPU display colour");
        }
        return pixels;
    };
    const auto bytes = compare(*frame, expected);
    request.gpuDisplay = std::make_shared<const DisplaySettings>(
        DisplaySettings{.exposureEv = 1, .toneMap = ToneMap::Clip, .standInScene = false});
    const auto black = playback();
    check(black->gpuPicture && black->gpuPicture->texture != frame->gpuPicture->texture,
          "the worker overwrote a picture held by the UI");
    const auto dark = black->gpuPicture->download();
    check(dark.size() == bytes.size() && dark[0] == 0 && dark[3] == 255, "the hidden backdrop was visible");

    // Sample the original picture through the UI renderer after producing a different one.
    const int w = expected.width, h = expected.height;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> target(
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h));
    checkSdl(target != nullptr, "create a render target");
    checkSdl(SDL_SetRenderTarget(renderer, target.get()), "select a render target");
    if (!screen.present(*frame->gpuPicture)) {
        throw std::runtime_error("present failed: " + screen.error());
    }
    auto* texture = reinterpret_cast<SDL_Texture*>(std::uintptr_t(screen.id()));
    checkSdl(SDL_RenderTexture(renderer, texture, nullptr, nullptr), "draw the preview");
    SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(SDL_RenderReadPixels(renderer, nullptr));
    checkSdl(pixels != nullptr, "read the rendered preview");
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "restore the renderer");
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            Uint8 r{}, g{}, b{}, a{};
            checkSdl(SDL_ReadSurfacePixel(pixels.get(), x, y, &r, &g, &b, &a), "read the pixel");
            const auto k = std::size_t(y * w + x) * 4;
            check(r == bytes[k] && g == bytes[k + 1] && b == bytes[k + 2] && a == 255,
                  "the compositor sampled different bytes");
        }
    }
    request.probe = WorldPoint{0, 0};
    const auto probe = playback();
    check(probe->gpu && probe->probe && !probe->gpuPicture && !probe->reference.output.cells.empty(),
          "a probe needs the full reference grids");

    // Move the stand-in while the first picture is still held. Both the old and new areas must update.
    request.probe.reset();
    scene.obstacles.front().pose.position = {3, 0};
    request.gpuDisplay = std::make_shared<const DisplaySettings>();
    auto moved = run.render(request, &scene);
    check(compare(*moved, displayFinal(hdr->reference, moved->silhouettes, scene.background, {})) != bytes,
          "the backdrop did not move");
    check(!playback()->gpuPicture, "all three textures are still held by readers");
    moved.reset();

    // Check both the fused and wide filter, with partial workgroups and an off-centre light.
    scene.fog.visible = true;
    scene.fog.look.bloomScale = 1;
    scene.fog.medium.atmosphere = .6;
    scene.lights.push_back({.id = "test", .pose = {{-6, -2}, 0}, .intensity = 12});
    request.gpuDisplay.reset();
    request.output = {131, 73};
    request.localLights = true;
    const auto lit = run.render(request, &scene);
    check(lit->gpu && !lit->reference.output.cells.empty(), "missing lit image");
    for (int radius : {1, 5, 16, 17}) {
        DisplaySettings settings;
        settings.bloomRadiusM = (radius + .5) * lit->reference.map.cellWidth();
        request.gpuDisplay = std::make_shared<const DisplaySettings>(settings);
        compare(*run.render(request, &scene), displayFinal(*lit, settings));
    }

    // The player can resize the same paused picture in both directions with lighting reuse on.
    request.gpuDisplay = std::make_shared<const DisplaySettings>();
    request.reuseLighting = true;
    for (const auto size :
         {aether::GridSize{384, 216}, aether::GridSize{960, 540}, aether::GridSize{384, 216}}) {
        request.output = size;
        request.transferLimit = size.width == 384 ? aether::GridSize{96, 63} : aether::GridSize{192, 126};
        const auto resized = run.render(request, &scene);
        check(resized->step == lit->step && resized->historyKey == lit->historyKey,
              "resizing changed the paused simulation");
        check(resized->gpuPicture && screen.present(*resized->gpuPicture) && screen.width() == size.width &&
                  screen.height() == size.height,
              "the compositor kept the old picture size");
    }
}
} // namespace

int main() {
    try {
        const prkos::platform::VideoSession video;
        const prkos::platform::Window window({.width = 480, .height = 300, .hidden = true});
        prkos::platform::GraphicsDevice graphics(window.handle());
        if (!graphics.gpu()) {
            return 77;
        }
        try {
            exercise(graphics.renderer());
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "No window device: " << e.what() << '\n';
        return 77;
    }
    return 0;
}
