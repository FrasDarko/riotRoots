#include "game/game.hpp"

#include <algorithm>
#include <stdexcept>

namespace seedAndSprocket {
namespace {
using prkos::platform::checkSdl;

std::filesystem::path levelToLoad(const Options& options) {
    return options.level.empty() ? prkos::platform::assetRoot() / "levels" / "examples" / "rock-gallery.json"
                                 : options.level;
}

SDL_GPUDevice* requireGpu(const prkos::platform::GraphicsDevice& graphics) {
    if (!graphics.gpu()) {
        throw std::runtime_error(
            "Seed & Sprocket needs a graphics adapter with Vulkan support; none was found.");
    }
    return graphics.gpu();
}
} // namespace

Game::Game(const Options& requested)
    : options(requested),
      window({.title = "Seed & Sprocket", .width = 1280, .height = 720, .hidden = requested.hidden}),
      graphics(window.handle()),
      painter(requireGpu(graphics), graphics.renderer(), prkos::platform::assetRoot(), true),
      terrainLayer(requireGpu(graphics), prkos::platform::assetRoot()),
      earthLayer(requireGpu(graphics), prkos::platform::assetRoot(), 2), world(levelToLoad(requested)) {
    camera.frame(world.bounds());
    if (options.focus) {
        camera.focus(*options.focus, options.focusWidthM);
    }
    if (const auto& terrain = world.terrain()) {
        // the layer keeps the terrain alive through an aliasing pointer to its scene
        const prkos::paint::TerrainPlacement placement{.origin = {terrain->extent.left, terrain->extent.top},
                                                       .unitsPerMetre = prkos::terrainUnitsPerMetre,
                                                       .frontZ = terrain->frontZ};
        terrainLayer.show({terrain, &terrain->scene}, placement);
        const auto& works = world.earthworks();
        earthLayer.show({works, &works->scene}, placement);
        SDL_Log("Terrain generated in %.1f ms (%zu pieces %.1f, joined %.1f, ground %.1f)",
                terrain->piecesMs + terrain->joinMs + terrain->surveyMs, terrain->pieces.size(),
                terrain->piecesMs, terrain->joinMs, terrain->surveyMs);
    }
    // Play in step with the display; measure without that limit.
    if (!SDL_SetRenderVSync(graphics.renderer(), options.frames > 0 ? 0 : 1)) {
        SDL_Log("Vertical sync could not be set: %s", SDL_GetError());
    }
    SDL_Log("Level ready in %.1f ms: %zu things to draw", world.loadMs(), world.scene().size());
}

int Game::run() {
    Uint64 previous = SDL_GetTicksNS();
    double accumulator = 0;
    bool running = true;
    while (running) {
        running = handleEvents();

        const Uint64 now = SDL_GetTicksNS();
        const double elapsed = std::min(longestFrameSeconds, static_cast<double>(now - previous) * 1e-9);
        previous = now;
        accumulator += elapsed;
        while (accumulator >= stepSeconds) {
            simulate(stepSeconds);
            accumulator -= stepSeconds;
        }

        if (window.minimized()) {
            SDL_Delay(50); // nothing to draw; do not spin
            continue;
        }
        const bool complete = draw(accumulator / stepSeconds);
        // A bounded run measures and captures the finished picture: frames shown while materials are
        // still loading in the background do not count (for at most loadingAllowanceSeconds).
        loadingSeconds += complete ? 0 : elapsed;
        if (complete || options.frames == 0 || loadingSeconds > loadingAllowanceSeconds) {
            frameMs.push_back(static_cast<double>(SDL_GetTicksNS() - now) * 1e-6);
        }
        if (options.frames > 0 && static_cast<int>(frameMs.size()) >= options.frames) {
            running = false;
        }
    }
    if (options.frames > 0) {
        reportTimings();
    }
    return 0;
}

bool Game::handleEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_KEY_DOWN:
            if (event.key.key == SDLK_ESCAPE) {
                return false;
            }
            if (event.key.key == SDLK_F) {
                camera.frame(world.bounds());
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            camera.nudgeZoom(event.wheel.y);
            break;
        default:
            break;
        }
    }
    return true;
}

void Game::simulate(double seconds) {
    // Held keys are sampled per step, so movement speed does not depend on the frame rate.
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const auto held = [&](SDL_Scancode first, SDL_Scancode second) { return keys[first] || keys[second]; };
    CameraInput input;
    input.moveX = (held(SDL_SCANCODE_RIGHT, SDL_SCANCODE_D) ? 1.0 : 0.0) -
                  (held(SDL_SCANCODE_LEFT, SDL_SCANCODE_A) ? 1.0 : 0.0);
    input.moveY = (held(SDL_SCANCODE_DOWN, SDL_SCANCODE_S) ? 1.0 : 0.0) -
                  (held(SDL_SCANCODE_UP, SDL_SCANCODE_W) ? 1.0 : 0.0);
    input.zoom = (keys[SDL_SCANCODE_E] ? 4.0 : 0.0) - (keys[SDL_SCANCODE_Q] ? 4.0 : 0.0);
    camera.step(seconds, input);
}

bool Game::draw(double alpha) {
    const prkos::Viewport viewport = window.viewport();
    if (!prkos::platform::drawable(viewport)) {
        return true;
    }
    SDL_Renderer* renderer = graphics.renderer();
    checkSdl(SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255), "Set background colour");
    checkSdl(SDL_RenderClear(renderer), "Clear frame");
    const prkos::Camera view = camera.interpolated(alpha);
    terrainLayer.setDetail(options.detail);
    earthLayer.setDetail(options.detail);
    // The rock behind the structures and in front of them where they are dug in, drawn and lit with them.
    terrainLayer.prepare(view, viewport);
    earthLayer.prepare(view, viewport);
    prkos::paint::Appearance look;
    look.detail = options.detail;
    look.perspective = world.perspective();
    const auto stats =
        painter.draw(world.scene(), view, viewport, look, false, {terrainLayer.quads(), earthLayer.quads()});
    const bool finished =
        !stats.pending && (!world.terrain() || (terrainLayer.complete() && earthLayer.complete()));
    const bool lastFrame = options.frames > 0 && static_cast<int>(frameMs.size()) + 1 >= options.frames;
    if (lastFrame && finished && !options.capture.empty()) {
        prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(
            SDL_RenderReadPixels(renderer, nullptr));
        checkSdl(pixels != nullptr, "Read frame for capture");
        checkSdl(SDL_SavePNG(pixels.get(), options.capture.string().c_str()), "Save capture");
    }
    checkSdl(SDL_RenderPresent(renderer), "Present frame");
    return finished;
}

void Game::reportTimings() const {
    if (frameMs.empty()) {
        return;
    }
    std::vector<double> sorted = frameMs;
    std::sort(sorted.begin(), sorted.end());
    const auto at = [&](double share) {
        return sorted[static_cast<size_t>(share * static_cast<double>(sorted.size() - 1))];
    };
    SDL_Log("frames=%zu backend=%s first_ms=%.2f median_ms=%.2f p95_ms=%.2f max_ms=%.2f", frameMs.size(),
            graphics.backendName().c_str(), frameMs.front(), at(0.5), at(0.95), sorted.back());
}
} // namespace seedAndSprocket
