#include "foundry/compositionLab.hpp"
#include "foundry/lab.hpp"
#include "foundry/levelEditor.hpp"
#include "foundry/scene.hpp"
#include "foundry/stemLab.hpp"
#include "foundry/terrainLab.hpp"
#include "riot/buildInfo.hpp"
#include <charconv>
#include <cmath>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

namespace {
using foundry::checkSdl;
class VideoSession {
public:
    VideoSession() {
        checkSdl(SDL_Init(SDL_INIT_VIDEO), "Initialize SDL video");
    }
    ~VideoSession() {
        SDL_Quit();
    }
    VideoSession(const VideoSession&) = delete;
    VideoSession& operator=(const VideoSession&) = delete;
};

riot::Viewport measure(SDL_Window* window) {
    riot::Viewport view{};
    checkSdl(SDL_GetWindowSize(window, &view.windowWidth, &view.windowHeight), "Measure window");
    checkSdl(SDL_GetWindowSizeInPixels(window, &view.pixelWidth, &view.pixelHeight), "Measure drawable");
    return view;
}

bool drawable(const riot::Viewport& view) {
    return view.windowWidth > 0 && view.windowHeight > 0 && view.pixelWidth > 0 && view.pixelHeight > 0;
}

struct Controls {
    riot::Camera camera;
    bool help = false;
    bool focused = false;
    bool dragging = false;
    bool pointerInside = false;
    Uint64 lastMotionMs = 0;
};

bool handleEvent(const SDL_Event& event, Controls& controls, const riot::Viewport& view,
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
        const foundry::TerrainOptions& terrainOptions) {
    const VideoSession video;
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(SDL_CreateWindow(
        "RIOT ROOTS Foundry", terrainOptions.frameReport.empty() ? (example <= -2 ? 1200 : 960) : 1920,
        terrainOptions.frameReport.empty() ? (example <= -2 ? 720 : 600) : 1080,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    checkSdl(window != nullptr, "Create Foundry window");
    checkSdl(SDL_SetWindowMinimumSize(window.get(), 480, 300), "Set minimum viewport size");
    foundry::Graphics graphics(window.get());
    const foundry::Scene scene;
    Controls controls;
    std::optional<foundry::OrganicLab> lab;
    std::optional<foundry::LevelEditor> editor;
    std::optional<foundry::TerrainLab> terrain;
    std::optional<foundry::StemLab> stem;
    std::optional<foundry::CompositionLab> composition;
    if (example == -5) {
        composition.emplace(terrainOptions, window.get(), graphics.drawTarget());
        composition->fit(controls.camera, measure(window.get()));
    }
    if (example == -4) {
        stem.emplace(terrainOptions, window.get(), graphics.drawTarget());
        stem->fit(controls.camera, measure(window.get()));
    }
    if (example == -3) {
        terrain.emplace(terrainOptions, window.get(), graphics.drawTarget());
        terrain->fit(controls.camera, measure(window.get()));
        if (!terrainOptions.frameReport.empty()) {
            terrain->benchmark(graphics, controls.camera);
            return 0;
        }
    }
    if (example == -2) {
        editor.emplace(filename, window.get(), graphics);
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
        const auto cursor = drawable(view) ? view.toPixels(mouseX, mouseY) : riot::PixelPoint{};
        const bool overHint = cursor.x >= view.pixelWidth - 140 * hudScale && cursor.y < 40 * hudScale;
        const bool hoverPending =
            controls.focused && controls.pointerInside && !controls.dragging && !controls.help && overHint;
        const bool showHelp = controls.help || (hoverPending && idleMs >= 700);
        if (drawable(view) && !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            const auto startNs = SDL_GetTicksNS();
            if (editor) {
                if (capturePath && terrainOptions.widthM > 0) {
                    controls.camera.center = terrainOptions.center;
                    editor->captureCanvas(graphics, controls.camera, view, terrainOptions.widthM, trace,
                                          terrainOptions.appearance,
                                          terrainOptions.view == foundry::TerrainView::Diagnostics,
                                          terrainOptions.view == foundry::TerrainView::Collision);
                } else {
                    editor->draw(graphics, controls.camera, view, hudScale);
                }
                if (editor->closing()) {
                    break;
                }
            } else if (composition) {
                composition->draw(graphics, controls.camera, view, hudScale, capturePath != nullptr);
            } else if (stem) {
                stem->draw(graphics, controls.camera, view, hudScale, capturePath != nullptr);
            } else if (terrain) {
                terrain->draw(graphics, controls.camera, view, hudScale, capturePath != nullptr);
            } else if (lab) {
                lab->draw(graphics, controls.camera, view, hudScale, showHelp,
                          controls.pointerInside ? lab->controlAt(cursor, hudScale) : 0);
            } else {
                drawScene(graphics, scene, controls.camera, view, showHelp, hudScale);
            }
            if (capturePath && !(editor && editor->loadingMaterials()) &&
                !(terrain && terrain->loadingMaterials())) {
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
            if (capturePath && !(editor && editor->loadingMaterials()) &&
                !(terrain && terrain->loadingMaterials())) {
                break;
            }
        }
        SDL_Event event;
        if (((editor && editor->loadingMaterials()) || (terrain && terrain->loadingMaterials()) ||
             ((terrain || editor || stem || composition) && settleFrames > 0)) &&
            drawable(view) && !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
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
            if (terrain || stem || composition) {
                settleFrames = 2;
                const bool consumed = terrain ? terrain->event(event, controls.camera, currentView)
                                      : stem  ? stem->event(event, controls.camera, currentView)
                                              : composition->event(event, controls.camera, currentView);
                if (!consumed) {
                    running = handleEvent(event, controls, currentView, nullptr, hudScale);
                }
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
        return riot::printBuildInfo("foundry");
    }
    const char* capture = nullptr;
    bool trace = false;
    int example = -2;
    const char* filename = nullptr;
    unsigned seed = 37;
    foundry::TerrainOptions terrain;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--capture" && i + 1 < argc) {
            capture = argv[++i];
        } else if (option == "--open" && i + 1 < argc) {
            filename = argv[++i];
            example = -2;
        } else if (option == "--terrain") {
            example = -3;
        } else if (option == "--terrain-file" && i + 1 < argc) {
            example = -3;
            terrain.file = argv[++i];
        } else if (option == "--composition-file" && i + 1 < argc) {
            example = -5;
            terrain.file = argv[++i];
        } else if (option == "--stem-file" && i + 1 < argc) {
            example = -4;
            terrain.file = argv[++i];
        } else if (option == "--stem-only") {
            terrain.stemOnly = true;
        } else if (option == "--stem-method" && i + 1 < argc) {
            const std::array<std::string_view, 3> names{"independent", "width", "blend"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.stemMethod = static_cast<riot::terrain::StemMethod>(it - names.begin());
        } else if (option == "--variation" && i + 1 < argc) {
            const std::array<std::string_view, 9> names{
                "baseline", "double", "deep", "adaptive", "refined", "open", "scour", "network", "wind"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.variation = static_cast<riot::terrain::Variation>(it - names.begin());
        } else if (option == "--composition" && i + 1 < argc) {
            constexpr std::array<std::string_view, 8> names{"base", "beds",   "faces",    "edges",
                                                            "soil", "recess", "contours", "complete"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.appearance.composition = static_cast<riot::paint::GeologyStage>(it - names.begin());
        } else if (option == "--depth" && i + 1 < argc) {
            const std::array<std::string_view, 4> names{"none", "minimal", "moderate", "adaptive"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.depth = static_cast<riot::terrain::Depth>(it - names.begin());
        } else if (option == "--terrain-benchmark" && i + 1 < argc) {
            example = -3;
            terrain.frameReport = argv[++i];
        } else if (option == "--no-proxy") {
            terrain.proxy = false;
        } else if (option == "--formation" && i + 1 < argc) {
            const std::array<std::string_view, 5> names{"compact", "bridges", "branched", "cavernous",
                                                        "mixed"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.style = static_cast<riot::terrain::Style>(it - names.begin());
        } else if (option == "--rock" && i + 1 < argc) {
            const std::array<std::string_view, 3> names{"golden", "weathered", "mineral"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.appearance.rock = static_cast<riot::paint::RockTreatment>(it - names.begin());
        } else if (option == "--channel" && i + 1 < argc) {
            const std::array<std::string_view, 8> names{"lit", "silhouette", "coverage", "albedo",
                                                        "uv",  "normal",     "height",   "roughness"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.appearance.view = static_cast<riot::paint::View>(it - names.begin());
        } else if (option == "--light" && i + 1 < argc) {
            const std::string_view light = argv[++i];
            if (light == "right") {
                terrain.appearance.light = {.69f, .54f, .48f};
            } else if (light == "front") {
                terrain.appearance.light = {0, 0, 1};
            } else if (light != "left") {
                return 2;
            }
        } else if (option == "--view" && i + 1 < argc) {
            const std::array<std::string_view, 5> names{"clean", "routes", "diagnostic", "collision",
                                                        "painted"};
            const auto it = std::find(names.begin(), names.end(), argv[++i]);
            if (it == names.end()) {
                return 2;
            }
            terrain.view = static_cast<foundry::TerrainView>(it - names.begin());
        } else if (option == "--focus" && i + 3 < argc) {
            for (double* value : {&terrain.center.x, &terrain.center.y, &terrain.widthM}) {
                std::string_view arg = argv[++i];
                const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), *value);
                if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size() ||
                    !std::isfinite(*value)) {
                    return 2;
                }
            }
            if (terrain.widthM <= 0) {
                return 2;
            }
        } else if (option == "--trace") {
            trace = true;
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
            terrain.seed = seed;
            terrain.stemSeed = seed;
        } else {
            std::fputs("Usage: foundry [--open level.json | --case A..I | --metric] [--terrain | "
                       "--terrain-file path | --stem-file path | --composition-file path] [--stem-method "
                       "independent|width|blend] "
                       "[--stem-only] [--variation "
                       "baseline|double|deep|adaptive|refined|open|scour|network|wind] [--formation "
                       "compact|bridges|branched|cavernous|mixed] [--view "
                       "clean|painted|routes|diagnostic|collision] [--depth none|minimal|moderate|adaptive] "
                       "[--composition base|beds|faces|edges|soil|recess|contours|complete] [--rock "
                       "golden|weathered|mineral] "
                       "[--focus x y widthM] [--seed uint32] "
                       "[--trace] [--capture image.png]\n",
                       stderr);
            return 2;
        }
    }
    if (example != -3 && example != -4 && example != -5 && seed != 7 && seed != 37 && seed != 144) {
        std::fputs("The industrial lab accepts seeds 7, 37 and 144.\n", stderr);
        return 2;
    }
    try {
        return run(capture, trace, example, seed, filename, terrain);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Foundry: %s\n", error.what());
        return 1;
    }
}
