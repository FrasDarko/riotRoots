#include "foundry/scene.hpp"
#include "riot/build_info.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace {
using foundry::check_sdl;
class VideoSession {
public:
    VideoSession() {
        check_sdl(SDL_Init(SDL_INIT_VIDEO), "Initialize SDL video");
    }
    ~VideoSession() {
        SDL_Quit();
    }
    VideoSession(const VideoSession&) = delete;
    VideoSession& operator=(const VideoSession&) = delete;
};

riot::Viewport measure(SDL_Window* window) {
    riot::Viewport view{};
    check_sdl(SDL_GetWindowSize(window, &view.window_width, &view.window_height), "Measure window");
    check_sdl(SDL_GetWindowSizeInPixels(window, &view.pixel_width, &view.pixel_height), "Measure drawable");
    return view;
}

bool drawable(const riot::Viewport& view) {
    return view.window_width > 0 && view.window_height > 0 && view.pixel_width > 0 && view.pixel_height > 0;
}

struct Controls {
    riot::Camera camera;
    bool help = false;
    bool focused = false;
    bool dragging = false;
    bool pointer_inside = false;
    Uint64 last_motion_ms = 0;
};

bool handle_event(const SDL_Event& event, Controls& controls, const riot::Viewport& view) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        return false;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        controls.focused = true;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        controls.focused = false;
        controls.dragging = false;
        break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_MOUSE_MOTION:
        controls.pointer_inside = true;
        controls.last_motion_ms = SDL_GetTicks();
        if (event.type == SDL_EVENT_MOUSE_MOTION && controls.dragging && drawable(view)) {
            controls.camera.pan(view.to_pixels(event.motion.xrel, event.motion.yrel), view);
        }
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        controls.pointer_inside = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_MIDDLE) {
            controls.dragging = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (drawable(view)) {
            const auto cursor = view.to_pixels(event.wheel.mouse_x, event.wheel.mouse_y);
            const double steps =
                event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            controls.camera.zoom_at(cursor, steps, view);
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        switch (event.key.key) {
        case SDLK_ESCAPE:
            return false;
        case SDLK_F1:
            if (!event.key.repeat) {
                controls.help = !controls.help;
            }
            break;
        case SDLK_HOME:
            controls.camera = {};
            break;
        case SDLK_LEFT:
        case SDLK_RIGHT:
        case SDLK_UP:
        case SDLK_DOWN:
            if (drawable(view)) {
                const int dx = (event.key.key == SDLK_LEFT) - (event.key.key == SDLK_RIGHT);
                const int dy = (event.key.key == SDLK_UP) - (event.key.key == SDLK_DOWN);
                controls.camera.pan(view.to_pixels(40 * dx, 40 * dy), view);
            }
            break;
        }
        break;
    }
    return true;
}

int run(const char* capture_path, bool trace) {
    const VideoSession video;
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(SDL_CreateWindow(
        "RIOT ROOTS Foundry", 960, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    check_sdl(window != nullptr, "Create Foundry window");
    check_sdl(SDL_SetWindowMinimumSize(window.get(), 480, 300), "Set minimum viewport size");
    foundry::Graphics graphics(window.get());
    const foundry::Scene scene;
    Controls controls;
    controls.focused = (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
    bool running = true;
    while (running) {
        const auto view = measure(window.get());
        const float ui_scale = SDL_GetWindowDisplayScale(window.get());
        const auto idle_ms = SDL_GetTicks() - controls.last_motion_ms;
        float mouse_x, mouse_y;
        SDL_GetMouseState(&mouse_x, &mouse_y);
        const float hud_scale = ui_scale > 0 ? ui_scale : 1;
        const auto cursor = drawable(view) ? view.to_pixels(mouse_x, mouse_y) : riot::PixelPoint{};
        const bool over_hint = cursor.x >= view.pixel_width - 140 * hud_scale && cursor.y < 40 * hud_scale;
        const bool hover_pending =
            controls.focused && controls.pointer_inside && !controls.dragging && !controls.help && over_hint;
        const bool show_help = controls.help || (hover_pending && idle_ms >= 700);
        if (drawable(view) && !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            const auto start_ns = SDL_GetTicksNS();
            draw_scene(graphics, scene, controls.camera, view, show_help, hud_scale);
            if (capture_path) {
                foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(
                    SDL_RenderReadPixels(graphics.renderer.get(), nullptr));
                check_sdl(pixels != nullptr, "Read rendered frame");
                check_sdl(SDL_SavePNG(pixels.get(), capture_path), "Save captured frame");
            }
            check_sdl(SDL_RenderPresent(graphics.renderer.get()), "Present frame");
            if (trace || capture_path) {
                SDL_Log("video=%s window=%dx%d pixels=%dx%d density=%.2f display_scale=%.2f focus=%d "
                        "center=(%.4f,%.4f) zoom=%.4f frame_ms=%.2f",
                        SDL_GetCurrentVideoDriver(), view.window_width, view.window_height, view.pixel_width,
                        view.pixel_height, SDL_GetWindowPixelDensity(window.get()), ui_scale,
                        controls.focused, controls.camera.center.x, controls.camera.center.y,
                        controls.camera.zoom, double(SDL_GetTicksNS() - start_ns) / 1.0e6);
            }
            if (capture_path) {
                break;
            }
        }
        SDL_Event event;
        if (hover_pending && idle_ms < 700) {
            if (!SDL_WaitEventTimeout(&event, static_cast<Sint32>(700 - idle_ms))) {
                continue;
            }
        } else {
            check_sdl(SDL_WaitEvent(&event), "Wait for editor event");
        }
        do {
            // Re-read drawable metrics after resize events before interpreting another input event.
            running = handle_event(event, controls, measure(window.get()));
        } while (running && SDL_PollEvent(&event));
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        return riot::print_build_info("foundry");
    }
    const bool capture = argc == 3 && std::string_view(argv[1]) == "--capture";
    const bool trace = argc == 2 && std::string_view(argv[1]) == "--trace";
    if (argc != 1 && !capture && !trace) {
        std::fputs("Usage: foundry [--version | --trace | --capture image.png]\n", stderr);
        return 2;
    }
    try {
        return run(capture ? argv[2] : nullptr, trace);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Foundry: %s\n", error.what());
        return 1;
    }
}
