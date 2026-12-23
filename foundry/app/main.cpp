#include "editor/levelEditor.hpp"
#include "prkos/core/buildInfo.hpp"
#include "prkos/platform/window.hpp"
#include <charconv>
#include <cmath>

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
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
    prkos::paint::Detail detail = prkos::paint::Detail::Full;
    prkos::WorldPoint center{};
    double widthM{}; ///< Positive after `--focus`; zero captures the interactive frame.
    bool vegetation{};
    std::optional<prkos::terrain::paint::MaskView> rockMask{};
    bool diagnostics{}; ///< With the editor's guides.
};

int run(const char* capturePath, bool trace, const char* filename, const CaptureView& captureView,
        bool hidden, foundry::LevelEditor::ContactView contacts) {
    const prkos::platform::VideoSession video;
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(SDL_CreateWindow(
        "Seed & Sprocket Foundry", 1200, 720,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (hidden ? SDL_WINDOW_HIDDEN : 0)));
    checkSdl(window != nullptr, "Create Foundry window");
    checkSdl(SDL_SetWindowMinimumSize(window.get(), 480, 300), "Set minimum viewport size");
    foundry::Graphics graphics(window.get());
    prkos::Camera camera;
    foundry::LevelEditor editor(filename, window.get(), graphics);
    editor.showContacts(contacts);
    editor.showRockMask(captureView.rockMask);
    editor.showVegetation(captureView.vegetation);
    bool running = true;
    int settleFrames = 2;
    while (running) {
        const auto view = measure(window.get());
        const float uiScale = SDL_GetWindowDisplayScale(window.get());
        const float hudScale = uiScale > 0 ? uiScale : 1;
        if (drawable(view) && !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            const auto startNs = SDL_GetTicksNS();
            if (capturePath && captureView.widthM > 0) {
                camera.center = captureView.center;
                editor.captureCanvas(graphics, camera, view, captureView.widthM, trace,
                                     captureView.appearance, captureView.detail, captureView.diagnostics);
            } else {
                editor.draw(graphics, camera, view, hudScale);
            }
            if (editor.closing()) {
                break;
            }
            if (capturePath && !editor.vegetationError().empty()) {
                throw std::runtime_error(editor.vegetationError());
            }
            if (capturePath && !editor.busy()) {
                foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(
                    SDL_RenderReadPixels(graphics.drawTarget(), nullptr));
                checkSdl(pixels != nullptr, "Read rendered frame");
                checkSdl(SDL_SavePNG(pixels.get(), capturePath), "Save captured frame");
            }
            checkSdl(SDL_RenderPresent(graphics.drawTarget()), "Present frame");
            editor.presented(double(SDL_GetTicksNS() - startNs) / 1e6, trace);
            if (trace || capturePath) {
                SDL_Log("video=%s window=%dx%d pixels=%dx%d density=%.2f displayScale=%.2f "
                        "center=(%.4f,%.4f) zoom=%.4f frame_ms=%.2f",
                        SDL_GetCurrentVideoDriver(), view.windowWidth, view.windowHeight, view.pixelWidth,
                        view.pixelHeight, SDL_GetWindowPixelDensity(window.get()), uiScale, camera.center.x,
                        camera.center.y, camera.zoom, double(SDL_GetTicksNS() - startNs) / 1.0e6);
            }
            if (capturePath && !editor.busy()) {
                break;
            }
        }
        SDL_Event event;
        if ((editor.busy() || settleFrames > 0) && drawable(view) &&
            !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            // Allow ImGui input transitions to settle and asynchronous material publication to finish.
            // A warm idle editor then blocks on SDL events.
            if (settleFrames > 0) {
                --settleFrames;
            }
            if (!SDL_WaitEventTimeout(&event, 16)) {
                continue;
            }
        } else {
            checkSdl(SDL_WaitEvent(&event), "Wait for editor event");
        }
        do {
            running = editor.event(event);
            settleFrames = 2;
            // Preserve down/up transitions for quick clicks in an event-driven immediate-mode UI.
            if (event.type != SDL_EVENT_MOUSE_MOTION) {
                break;
            }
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
    const char* filename = nullptr;
    bool hidden = false;
    auto contacts = foundry::LevelEditor::ContactView::On;
    CaptureView captureView;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--capture" && i + 1 < argc) {
            capture = argv[++i];
        } else if (option == "--open" && i + 1 < argc) {
            filename = argv[++i];
        } else if (option == "--rock-mask" && i + 1 < argc) {
            using Mask = prkos::terrain::paint::MaskView;
            constexpr std::array<std::string_view, 7> names{"regions",   "hardness", "cracks", "runoff",
                                                            "intensity", "grid",     "lod"};
            const auto it = std::ranges::find(names, argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            captureView.rockMask = Mask(int(Mask::Regions) + int(it - names.begin()));
        } else if (option == "--channel" && i + 1 < argc) {
            const std::array<std::string_view, 6> names{"lit", "silhouette", "albedo",
                                                        "uv",  "normal",     "grayscale"};
            static_assert(names.size() == size_t(prkos::paint::View::Count));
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
            captureView.detail = prkos::paint::Detail(d);
        } else if (option == "--view" && i + 1 < argc) {
            const std::string_view view = argv[++i];
            captureView.diagnostics = view == "diagnostic";
            if (!captureView.diagnostics && view != "clean") {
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
        } else if (option == "--contacts" && i + 1 < argc) {
            const std::array<std::string_view, 3> names{"off", "on", "joints"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            contacts = static_cast<foundry::LevelEditor::ContactView>(it - names.begin());
        } else if (option == "--vegetation") {
            captureView.vegetation = true;
        } else if (option == "--hidden") {
            hidden = true; // with --capture: render and save a frame without showing a window
        } else {
            std::fputs(
                "Usage: foundry [--open level.json] [--focus x y widthM] "
                "[--view clean|diagnostic] [--rock-mask regions|hardness|cracks|runoff|intensity|grid|lod] "
                "[--channel lit|silhouette|albedo|uv|normal|grayscale] "
                "[--lamp x y] [--detail quarter|half|full] "
                "[--trace] [--contacts off|on|joints] "
                "[--vegetation] [--capture image.png] [--hidden]\n",
                stderr);
            return 2;
        }
    }
    try {
        return run(capture, trace, filename, captureView, hidden, contacts);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Foundry: %s\n", error.what());
        return 1;
    }
}
