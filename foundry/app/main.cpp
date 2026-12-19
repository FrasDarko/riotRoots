#include "editor/levelEditor.hpp"
#include "labs/lab.hpp"
#include "labs/scene.hpp"
#include "prkos/core/buildInfo.hpp"
#include "prkos/platform/window.hpp"
#include <charconv>
#include <cmath>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

namespace {
using foundry::checkSdl;
using prkos::platform::drawable;

/// @return Current logical and drawable size of a borrowed window, measured together.
prkos::Viewport measure(SDL_Window* window) {
    prkos::Viewport view{};
    checkSdl(SDL_GetWindowSize(window, &view.windowWidth, &view.windowHeight), "Measure window");
    checkSdl(SDL_GetWindowSizeInPixels(window, &view.pixelWidth, &view.pixelHeight), "Measure drawable");
    return view;
}

/// @brief Command-line settings of a clean editor capture.
struct CaptureView {
    prkos::paint::Appearance appearance;
    prkos::WorldPoint center{};
    double widthM{};               ///< Positive after `--focus`; zero captures the interactive frame.
    bool diagnostics{}, section{}; ///< Structural guides with Why?, or the physical cross-section.
};

struct Controls {
    prkos::Camera camera;
    bool help = false;
    bool focused = false;
    bool dragging = false;
    bool pointerInside = false;
    Uint64 lastMotionMs = 0;
};

bool handleEvent(const SDL_Event& event, Controls& controls, const prkos::Viewport& view,
                 foundry::OrganicLab* lab, float scale) {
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
        controls.pointerInside = true;
        controls.lastMotionMs = SDL_GetTicks();
        if (event.type == SDL_EVENT_MOUSE_MOTION && controls.dragging && drawable(view)) {
            controls.camera.pan(view.toPixels(event.motion.xrel, event.motion.yrel), view);
        }
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        controls.pointerInside = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (lab && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT &&
            drawable(view)) {
            lab->key(lab->controlAt(view.toPixels(event.button.x, event.button.y), scale), controls.camera,
                     view);
        }
        if (event.button.button == SDL_BUTTON_MIDDLE) {
            controls.dragging = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (drawable(view)) {
            const auto cursor = view.toPixels(event.wheel.mouse_x, event.wheel.mouse_y);
            const double steps =
                event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            controls.camera.zoomAt(cursor, steps, view);
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        if (lab && !event.key.repeat && drawable(view) && lab->key(event.key.key, controls.camera, view)) {
            break;
        }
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
                controls.camera.pan(view.toPixels(40 * dx, 40 * dy), view);
            }
            break;
        }
        break;
    }
    return true;
}

int run(const char* capturePath, bool trace, int example, unsigned seed, const char* filename,
        const CaptureView& captureView, bool hidden, bool legacyRooms,
        foundry::LevelEditor::ContactView contacts) {
    const prkos::platform::VideoSession video;
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(SDL_CreateWindow(
        "Seed & Sprocket Foundry", example == -2 ? 1200 : 960, example == -2 ? 720 : 600,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (hidden ? SDL_WINDOW_HIDDEN : 0)));
    checkSdl(window != nullptr, "Create Foundry window");
    checkSdl(SDL_SetWindowMinimumSize(window.get(), 480, 300), "Set minimum viewport size");
    foundry::Graphics graphics(window.get());
    const foundry::Scene scene;
    Controls controls;
    std::optional<foundry::OrganicLab> lab;
    std::optional<foundry::LevelEditor> editor;
    if (example == -2) {
        editor.emplace(filename, window.get(), graphics);
        editor->showLegacyRooms(legacyRooms);
        editor->showContacts(contacts);
    }
    if (example >= 0) {
        lab.emplace(example, seed);
        lab->fit(controls.camera, measure(window.get()));
    }
    controls.focused = (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
    bool running = true;
    int settleFrames = 2;
    while (running) {
        const auto view = measure(window.get());
        const float uiScale = SDL_GetWindowDisplayScale(window.get());
        const auto idleMs = SDL_GetTicks() - controls.lastMotionMs;
        float mouseX, mouseY;
        SDL_GetMouseState(&mouseX, &mouseY);
        const float hudScale = uiScale > 0 ? uiScale : 1;
        const auto cursor = drawable(view) ? view.toPixels(mouseX, mouseY) : prkos::PixelPoint{};
        const bool overHint = cursor.x >= view.pixelWidth - 140 * hudScale && cursor.y < 40 * hudScale;
        const bool hoverPending =
            controls.focused && controls.pointerInside && !controls.dragging && !controls.help && overHint;
        const bool showHelp = controls.help || (hoverPending && idleMs >= 700);
        if (drawable(view) && !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            const auto startNs = SDL_GetTicksNS();
            if (editor) {
                if (capturePath && captureView.widthM > 0) {
                    controls.camera.center = captureView.center;
                    editor->captureCanvas(graphics, controls.camera, view, captureView.widthM, trace,
                                          captureView.appearance, captureView.diagnostics,
                                          captureView.section);
                } else {
                    editor->draw(graphics, controls.camera, view, hudScale);
                }
                if (editor->closing()) {
                    break;
                }
            } else if (lab) {
                lab->draw(graphics, controls.camera, view, hudScale, showHelp,
                          controls.pointerInside ? lab->controlAt(cursor, hudScale) : 0);
            } else {
                drawScene(graphics, scene, controls.camera, view, showHelp, hudScale);
            }
            if (capturePath && !(editor && editor->busy())) {
                foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(
                    SDL_RenderReadPixels(graphics.drawTarget(), nullptr));
                checkSdl(pixels != nullptr, "Read rendered frame");
                checkSdl(SDL_SavePNG(pixels.get(), capturePath), "Save captured frame");
            }
            checkSdl(SDL_RenderPresent(graphics.drawTarget()), "Present frame");
            if (editor) {
                editor->presented(double(SDL_GetTicksNS() - startNs) / 1e6, trace);
            }
            if (trace || capturePath) {
                SDL_Log("video=%s window=%dx%d pixels=%dx%d density=%.2f displayScale=%.2f focus=%d "
                        "center=(%.4f,%.4f) zoom=%.4f frame_ms=%.2f",
                        SDL_GetCurrentVideoDriver(), view.windowWidth, view.windowHeight, view.pixelWidth,
                        view.pixelHeight, SDL_GetWindowPixelDensity(window.get()), uiScale, controls.focused,
                        controls.camera.center.x, controls.camera.center.y, controls.camera.zoom,
                        double(SDL_GetTicksNS() - startNs) / 1.0e6);
            }
            if (capturePath && !(editor && editor->busy())) {
                break;
            }
        }
        SDL_Event event;
        if (editor && (editor->busy() || settleFrames > 0) && drawable(view) &&
            !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            // Allow ImGui input transitions to settle and asynchronous material publication to finish.
            // A warm idle editor then blocks on SDL events.
            if (settleFrames > 0) {
                --settleFrames;
            }
            if (!SDL_WaitEventTimeout(&event, 16)) {
                continue;
            }
        } else if (!editor && hoverPending && idleMs < 700) {
            if (!SDL_WaitEventTimeout(&event, static_cast<Sint32>(700 - idleMs))) {
                continue;
            }
        } else {
            checkSdl(SDL_WaitEvent(&event), "Wait for editor event");
        }
        do {
            // Re-read drawable metrics after resize events before interpreting another input event.
            const auto currentView = measure(window.get());
            if (editor) {
                running = editor->event(event);
                settleFrames = 2;
                // Preserve down/up transitions for quick clicks in an event-driven immediate-mode UI.
                if (event.type != SDL_EVENT_MOUSE_MOTION) {
                    break;
                }
                continue;
            }
            running = handleEvent(event, controls, currentView, lab ? &*lab : nullptr, hudScale);
        } while (running && SDL_PollEvent(&event));
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        return prkos::printBuildInfo("foundry");
    }
    const char* capture = nullptr;
    bool trace = false;
    int example = -2;
    const char* filename = nullptr;
    unsigned seed = 37;
    bool hidden = false;
    bool legacyRooms = false;
    auto contacts = foundry::LevelEditor::ContactView::On;
    CaptureView captureView;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--capture" && i + 1 < argc) {
            capture = argv[++i];
        } else if (option == "--open" && i + 1 < argc) {
            filename = argv[++i];
            example = -2;
        } else if (option == "--channel" && i + 1 < argc) {
            const std::array<std::string_view, 8> names{"lit", "silhouette", "coverage", "albedo",
                                                        "uv",  "normal",     "height",   "roughness"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            captureView.appearance.view = static_cast<prkos::paint::View>(it - names.begin());
        } else if (option == "--detail" && i + 1 < argc) {
            const std::string_view detail = argv[++i];
            int d = 0;
            while (d < int(prkos::paint::Detail::Count) &&
                   detail != prkos::paint::detailName(prkos::paint::Detail(d))) {
                ++d;
            }
            if (d == int(prkos::paint::Detail::Count)) {
                return 2;
            }
            captureView.appearance.detail = prkos::paint::Detail(d);
        } else if (option == "--view" && i + 1 < argc) {
            const std::string_view view = argv[++i];
            captureView.diagnostics = view == "diagnostic";
            captureView.section = view == "collision";
            if (!captureView.diagnostics && !captureView.section && view != "clean") {
                return 2;
            }
        } else if (option == "--lamp" && i + 2 < argc) {
            prkos::paint::Lamp lamp{.strength = 1.5f};
            for (double* value : {&lamp.position.x, &lamp.position.y}) {
                std::string_view arg = argv[++i];
                const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), *value);
                if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size() ||
                    !std::isfinite(*value)) {
                    return 2;
                }
            }
            captureView.appearance.lamps = {lamp};
        } else if (option == "--weathering" && i + 4 < argc) {
            for (float& value : captureView.appearance.weathering) {
                std::string_view arg = argv[++i];
                const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), value);
                if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size() || !(value >= 0) ||
                    value > 1) {
                    return 2;
                }
            }
        } else if (option == "--focus" && i + 3 < argc) {
            for (double* value : {&captureView.center.x, &captureView.center.y, &captureView.widthM}) {
                std::string_view arg = argv[++i];
                const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), *value);
                if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size() ||
                    !std::isfinite(*value)) {
                    return 2;
                }
            }
            if (captureView.widthM <= 0) {
                return 2;
            }
        } else if (option == "--trace") {
            trace = true;
        } else if (option == "--legacy-rooms") {
            legacyRooms = true; // the tools of the earlier rooms (LevelEditor::showLegacyRooms)
        } else if (option == "--contacts" && i + 1 < argc) {
            const std::array<std::string_view, 3> names{"off", "on", "joints"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            contacts = static_cast<foundry::LevelEditor::ContactView>(it - names.begin());
        } else if (option == "--hidden") {
            hidden = true; // with --capture: render and save a frame without showing a window
        } else if (option == "--metric") {
            example = -1;
        } else if (option == "--case" && i + 1 < argc && std::string_view(argv[i + 1]).size() == 1 &&
                   *argv[i + 1] >= 'A' && *argv[i + 1] <= 'I') {
            example = *argv[++i] - 'A';
        } else if (option == "--seed" && i + 1 < argc) {
            std::string_view arg = argv[++i];
            const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), seed);
            if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size()) {
                return 2;
            }
        } else {
            std::fputs("Usage: foundry [--open level.json | --case A..I | --metric] [--focus x y widthM] "
                       "[--view clean|diagnostic|collision] "
                       "[--channel lit|silhouette|coverage|albedo|uv|normal|height|roughness] "
                       "[--lamp x y] [--detail quarter|half|full] [--weathering "
                       "stains damage corrosion peel] [--seed uint32] "
                       "[--trace] [--legacy-rooms] [--contacts off|on|joints] "
                       "[--capture image.png] [--hidden]\n",
                       stderr);
            return 2;
        }
    }
    if (seed != 7 && seed != 37 && seed != 144) {
        std::fputs("The industrial lab accepts seeds 7, 37 and 144.\n", stderr);
        return 2;
    }
    try {
        return run(capture, trace, example, seed, filename, captureView, hidden, legacyRooms, contacts);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Foundry: %s\n", error.what());
        return 1;
    }
}
