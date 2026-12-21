// Read-only Aether scene playback without the editor.
#include "app/gpuPreview.hpp"
#include "studio/clock.hpp"
#include "studio/display.hpp"
#include "studio/files.hpp"
#include "studio/previewWorker.hpp"
#include "view/screenTexture.hpp"

#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "toolkit/uiContext.hpp"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace michelsonMorley;
namespace aether = prkos::aether;
namespace platform = prkos::platform;
namespace fs = std::filesystem;

constexpr std::array scenes{"crawler-beam", "night-sequence", "moving-gate",
                            "fog-chamber",  "camera-edge",    "neutral"};
constexpr int sceneCount = int(scenes.size());

// Increase picture detail without restarting the simulation. Keep the extended light grid
// bounded even when the final picture fills a large monitor.
struct Resolution {
    aether::GridSize output, lightLimit;
};
constexpr std::array resolutions{Resolution{{384, 216}, {96, 63}},     Resolution{{480, 270}, {128, 84}},
                                 Resolution{{640, 360}, {160, 105}},   Resolution{{960, 540}, {192, 126}},
                                 Resolution{{1280, 720}, {224, 147}},  Resolution{{1600, 900}, {256, 168}},
                                 Resolution{{1920, 1080}, {256, 168}}, Resolution{{2560, 1440}, {256, 168}}};
constexpr int lastResolution = int(resolutions.size()) - 1;

struct Options {
    int scene = 0, frames = 0, step = 1;
    int resolution = 1; // Start at 480 x 270 on shared hardware.
    bool hidden = false, tour = true, slits = false, detail = false;
    fs::path capture, cleanCapture;
};

Options parse(int count, char** args) {
    Options out;
    for (int i = 1; i < count; ++i) {
        std::string_view flag(args[i]);
        if (flag == "--hidden") {
            out.hidden = true;
            continue;
        }
        if (flag == "--slits") {
            out.slits = true;
            continue;
        }
        if (flag == "--detail") {
            out.detail = true;
            continue;
        }
        if (++i == count) {
            throw std::runtime_error("Missing value for " + std::string(flag));
        }
        std::string_view value(args[i]);
        if (flag == "--scene") {
            const auto found = std::ranges::find(scenes, value);
            if (found == scenes.end()) {
                throw std::runtime_error("Unknown scene " + std::string(value));
            }
            out.scene = int(found - scenes.begin());
            out.tour = false;
        } else if (flag == "--resolution") {
            const auto found = std::ranges::find_if(resolutions, [&](const Resolution& preset) {
                const auto size = preset.output;
                return value == std::to_string(size.width) + "x" + std::to_string(size.height);
            });
            if (found == resolutions.end()) {
                throw std::runtime_error("Unsupported resolution " + std::string(value) +
                                         ". Use a preset such as 1280x720 or 1920x1080.");
            }
            out.resolution = int(found - resolutions.begin());
        } else if (flag == "--capture") {
            out.capture = args[i];
        } else if (flag == "--clean-capture") {
            out.cleanCapture = args[i];
        } else if (flag == "--frames" || flag == "--step") {
            int n = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), n);
            if (error != std::errc{} || end != value.data() + value.size() ||
                n < (flag == "--step" ? 0 : 1)) {
                throw std::runtime_error("Invalid value for " + std::string(flag));
            }
            (flag == "--frames" ? out.frames : out.step) = n;
        } else {
            throw std::runtime_error("Unknown argument " + std::string(flag));
        }
    }
    if ((out.hidden || !out.capture.empty() || !out.cleanCapture.empty()) && !out.frames) {
        throw std::runtime_error("Hidden playback and capture require --frames.");
    }
    if (out.slits && std::string_view(scenes[std::size_t(out.scene)]) != "fog-chamber") {
        throw std::runtime_error("Use --slits with --scene fog-chamber.");
    }
    return out;
}

std::string read(const fs::path& file) {
    auto result = readWholeFile(file);
    if (!result.ok) {
        throw std::runtime_error("Cannot load " + file.string() +
                                 ". Keep the assets folder next to the player.");
    }
    return std::move(result.bytes);
}

std::shared_ptr<const RunScenario> loadScene(const fs::path& root, int index) {
    const std::string id = scenes[std::size_t(index)];
    auto loaded = readScene(read(root / "michelsonMorley" / "scenes" / (id + ".scene.json")));
    if (!loaded.ok() || loaded.scene.id != id) {
        throw std::runtime_error("Cannot read scene " + id);
    }
    std::vector<EffectText> effects;
    for (const auto& instance : loaded.scene.instances) {
        if (std::ranges::find(effects, instance.effect, &EffectText::id) == effects.end()) {
            const auto path = "effects/" + instance.effect + ".json";
            effects.push_back({instance.effect, read(root / path), 0, path});
        }
    }
    return std::make_shared<const RunScenario>(
        makeScenario(std::move(loaded.scene), std::move(effects), {.profile = aether::Profile::Low}));
}

struct Player {
    std::array<std::shared_ptr<const RunScenario>, scenes.size()> playlist;
    int index = 0;
    bool tour = true, controls = true, slits = false, dirty = true;
    bool loading = true;
    int resolution = 0;
    int cap = 30;
    std::int64_t lastStep = 0;
    PreviewClock clock;
    PreviewRequest request;
    DisplaySettings display;
    aether::GridMap map{};
    std::optional<WorldPoint> lamp;

    explicit Player(const fs::path& root, const Options& options) : tour(options.tour) {
        for (int i = 0; i < sceneCount; ++i) {
            playlist[std::size_t(i)] = loadScene(root, i);
        }
        request.view.renderer = Renderer::Gpu;
        request.view.localLights = request.view.reuseLighting = true;
        request.view.gpuDisplay = std::make_shared<const DisplaySettings>(display);
        setResolution(options.resolution);
        select(options.scene, options.step);
        if (options.detail) {
            key(SDLK_H);
        }
        if (options.slits) {
            key(SDLK_W);
        }
    }

    void setResolution(int next) {
        resolution = std::clamp(next, 0, lastResolution);
        const auto& preset = resolutions[std::size_t(resolution)];
        request.view.output = preset.output;
        // A denser transfer for smoke, housings and complex masks, independent of output size.
        // The simulation stays at Low. The Medium picture also sharpens the effect layers.
        request.view.transferLimit = request.view.picture ? aether::GridSize{512, 336} : preset.lightLimit;
        dirty = true;
    }

    void select(int next, int first = 1) {
        index = (next + sceneCount) % sceneCount;
        request.scenario = playlist[std::size_t(index)];
        request.inspect.reset();
        lamp.reset();
        slits = false;
        map = {};
        const auto& scene = request.scenario->scene;
        clock = PreviewClock({.stepSeconds = scene.stepSeconds});
        clock.setLoop(0, PreviewClock::nearestStep(scene.durationSeconds, scene.stepSeconds));
        if (first >= clock.loopOut()) {
            throw std::runtime_error("The requested step is past the end of " + scene.name);
        }
        clock.seekStep(first);
        clock.play();
        lastStep = first;
        loading = dirty = true;
    }

    bool chamber() const {
        return request.scenario->scene.id == "fog-chamber";
    }

    // A handheld light and the slit wall change only optical inputs. Leave the timeline intact.
    void relight() {
        dirty = true;
        if (!lamp && !slits) {
            request.inspect.reset();
            return;
        }
        auto optical = std::make_shared<PreviewScene>(request.scenario->scene);
        if (slits) {
            for (auto& wall : optical->obstacles) {
                if (wall.id == "wall" || wall.id == "slits") {
                    wall.enabled = wall.visible = wall.id == "slits";
                }
            }
        }
        if (lamp) {
            SceneLight light;
            light.id = "player-light";
            light.pose.position = *lamp;
            light.radiusM = .13;
            light.colour = {.45f, .8f, 1.f};
            light.intensity = 24;
            optical->lights.push_back(light);
        }
        request.inspect = std::move(optical);
    }

    void key(SDL_Keycode code) {
        if ((code >= SDLK_1 && code <= SDLK_6) || code == SDLK_LEFT || code == SDLK_RIGHT) {
            tour = false;
            select(code == SDLK_LEFT ? index - 1 : code == SDLK_RIGHT ? index + 1 : int(code - SDLK_1));
            return;
        }
        auto& optical = request.view;
        switch (code) {
        case SDLK_SPACE:
            clock.playing() ? clock.pause() : clock.play();
            return;
        case SDLK_A:
            tour = !tour;
            return;
        case SDLK_TAB:
            controls = !controls;
            return;
        case SDLK_T:
            cap = cap == 30 ? 60 : 30;
            return;
        case SDLK_R:
            select(index);
            return;
        case SDLK_Q:
        case SDLK_MINUS:
        case SDLK_KP_MINUS:
            setResolution(resolution - 1);
            return;
        case SDLK_E:
        case SDLK_PLUS:
        case SDLK_EQUALS:
        case SDLK_KP_PLUS:
            setResolution(resolution + 1);
            return;
        case SDLK_H:
            if (optical.picture) {
                optical.picture.reset();
            } else {
                optical.picture = QualityChoice{.profile = aether::Profile::Medium};
            }
            setResolution(resolution);
            return;
        case SDLK_W:
            if (chamber()) {
                slits = !slits;
                relight();
            }
            return;
        case SDLK_S:
            optical.rhrcOcclusion = !optical.rhrcOcclusion;
            break;
        case SDLK_F:
            optical.fog =
                optical.fog == aether::FogMode::None ? aether::FogMode::Transfer : aether::FogMode::None;
            break;
        case SDLK_L:
            optical.sceneLights = optical.effectLights = !optical.sceneLights;
            break;
        case SDLK_B:
            display.bloom = !display.bloom;
            if (optical.gpuDisplay) {
                optical.gpuDisplay = std::make_shared<const DisplaySettings>(display);
            }
            break;
        default:
            return;
        }
        dirty = true;
    }
};

// The image always fits inside the window. Keep controls out of the picture, even on a resize.
void draw(Player& player, const view::ScreenTexture& screen, bool gpu, int fps, float scale) {
    auto* canvas = ImGui::GetBackgroundDrawList();
    const auto size = ImGui::GetIO().DisplaySize;
    const auto mouse = ImGui::GetIO().MousePos;
    const float s = std::min({scale, size.x / 880.f, size.y / 300.f});
    const float bottom = size.y - (player.controls ? 82 * s : 0);
    const float w = std::min(size.x, bottom * 16 / 9);
    const float h = w * 9 / 16;
    const float x = (size.x - w) / 2, y = (bottom - h) / 2;
    constexpr ImU32 mint = IM_COL32(122, 232, 198, 255);
    constexpr ImU32 ink = IM_COL32(14, 21, 29, 255);
    constexpr ImU32 white = IM_COL32(238, 242, 248, 255);
    constexpr ImU32 muted = IM_COL32(164, 181, 202, 255);
    if (!screen.empty() && !player.loading) {
        canvas->AddImage(screen.id(), {x, y}, {x + w, y + h});
    } else {
        const auto text = "Loading Aether...";
        canvas->AddText({(size.x - ImGui::CalcTextSize(text).x) / 2, bottom / 2}, muted, text);
    }
    const bool over = mouse.x >= x && mouse.x < x + w && mouse.y >= y && mouse.y < y + h;
    if (over && player.map.valid() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const auto p = player.map.toPlane(
            {(mouse.x - x) / w * player.map.size.width, (mouse.y - y) / h * player.map.size.height});
        if (!player.lamp || p.x != player.lamp->x || p.y != player.lamp->y) {
            player.lamp = p;
            player.relight();
        }
    } else if (player.lamp) {
        player.lamp.reset();
        player.relight();
    }
    if (!player.controls) {
        return;
    }
    canvas->AddRectFilled({0, bottom}, size, ink);
    canvas->AddRectFilled({0, bottom}, {size.x, bottom + 2 * s}, IM_COL32(62, 75, 92, 255));
    const float fraction = float(player.lastStep) / float(player.clock.loopOut());
    canvas->AddRectFilled({0, bottom}, {size.x * fraction, bottom + 2 * s}, mint);

    const float cy = bottom + 27 * s;
    const auto label = [&](float left, float centre, float height, ImU32 colour, const char* text) {
        canvas->AddText(ImGui::GetFont(), height * s, {left, centre - height * s / 2}, colour, text);
    };
    const auto hot = [&](float left, float width, float centre) {
        const bool hover = mouse.x >= left && mouse.x < left + width && std::abs(mouse.y - centre) < 17 * s;
        if (hover) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        return hover;
    };
    const auto clicked = [] { return ImGui::IsMouseClicked(ImGuiMouseButton_Left); };
    // Previous, play/pause, next.
    for (int i = -1; i <= 1; ++i) {
        const float cx = (68 + i * 36) * s;
        const bool hover = hot(cx - 16 * s, 32 * s, cy);
        if (hover && clicked()) {
            player.key(i < 0 ? SDLK_LEFT : i > 0 ? SDLK_RIGHT : SDLK_SPACE);
        }
        if (i == 0) {
            canvas->AddCircleFilled({cx, cy}, 16 * s, hover ? white : mint);
            if (player.clock.playing()) {
                for (int side : {-1, 1}) {
                    float line = cx + side * 3 * s;
                    canvas->AddRectFilled({line - 1.5f * s, cy - 6 * s}, {line + 1.5f * s, cy + 6 * s}, ink);
                }
            } else {
                canvas->AddTriangleFilled({cx - 4 * s, cy - 7 * s}, {cx - 4 * s, cy + 7 * s},
                                          {cx + 7 * s, cy}, ink);
            }
        } else {
            const auto c = hover ? mint : white;
            canvas->AddLine({cx - i * 3 * s, cy - 6 * s}, {cx + i * 3 * s, cy}, c, 2 * s);
            canvas->AddLine({cx - i * 3 * s, cy + 6 * s}, {cx + i * 3 * s, cy}, c, 2 * s);
        }
    }
    char text[192];
    std::snprintf(text, sizeof text, "%02d   %s", player.index + 1,
                  player.request.scenario->scene.name.c_str());
    label(135 * s, cy, 18, white, text);
    float bx = 305 * s;
    const auto toggle = [&](const char* title, float width, bool on, SDL_Keycode key) {
        const bool hover = hot(bx, width * s, cy);
        canvas->AddRectFilled({bx, cy - 13 * s}, {bx + width * s, cy + 13 * s},
                              hover ? IM_COL32(61, 80, 95, 255)
                              : on  ? IM_COL32(30, 59, 59, 255)
                                    : IM_COL32(35, 44, 56, 255),
                              5 * s);
        label(bx + 10 * s, cy, 14, on ? mint : muted, title);
        if (hover && clicked()) {
            player.key(key);
        }
        bx += (width + 6) * s;
    };
    const auto& optical = player.request.view;
    toggle("Fog", 44, optical.fog != aether::FogMode::None, SDLK_F);
    toggle("Lights", 59, optical.sceneLights, SDLK_L);
    toggle("Shadows", 77, optical.rhrcOcclusion, SDLK_S);
    toggle("Bloom", 62, player.display.bloom, SDLK_B);
    toggle("Tour", 49, player.tour, SDLK_A);
    toggle("H  Detail", 74, optical.picture.has_value(), SDLK_H);
    if (player.chamber()) {
        toggle("Slits", 48, player.slits, SDLK_W);
    }
    if (player.clock.playing() && fps > 0) {
        std::snprintf(text, sizeof text, "%s    %d FPS", gpu ? "GPU" : "CPU", fps);
    } else {
        std::snprintf(text, sizeof text, "%s    %s", gpu ? "GPU" : "CPU",
                      player.clock.playing() ? "Live" : "Paused");
    }
    label(size.x - 110 * s, cy, 15, muted, text);
    const float row = bottom + 61 * s;
    std::snprintf(text, sizeof text,
                  "1-6   Scenes     Drag   Light     Space   Pause     R   Replay     T   %d fps     "
                  "Tab   Hide     F11   Fullscreen",
                  player.cap);
    label(24 * s, row, 14, muted, text);

    const float centre = size.x - 110 * s;
    for (int direction : {-1, 1}) {
        const float left = centre + (direction * 75 - 22) * s;
        const bool enabled = direction < 0 ? player.resolution > 0 : player.resolution < lastResolution;
        const bool hover = enabled && hot(left, 44 * s, row);
        canvas->AddRectFilled({left, row - 13 * s}, {left + 44 * s, row + 13 * s},
                              hover ? IM_COL32(61, 80, 95, 255) : IM_COL32(35, 44, 56, 255), 5 * s);
        label(left + 10 * s, row, 15, enabled ? mint : muted, direction < 0 ? "Q  -" : "+  E");
        if (hover && clicked()) {
            player.setResolution(player.resolution + direction);
        }
    }
    std::snprintf(text, sizeof text, "%d x %d", optical.output.width, optical.output.height);
    const float width = ImGui::CalcTextSize(text).x * (14 * s / ImGui::GetFontSize());
    label(centre - width / 2, row, 14, white, text);
}

int play(const Options& options) {
    std::optional<platform::VideoSession> video;
    std::optional<platform::Window> host;
    try {
        video.emplace();
        host.emplace(platform::WindowOptions{.title = "Aether Player",
                                             .width = 960,
                                             .height = 622,
                                             .minimumWidth = 720,
                                             .minimumHeight = 450,
                                             .hidden = options.hidden});
    } catch (const std::exception& e) {
        if (!options.hidden) {
            throw;
        }
        std::fprintf(stderr, "No desktop session: %s\n", e.what());
        return 77;
    }
    auto& window = *host;
    platform::GraphicsDevice graphics(window.handle());
    auto* renderer = graphics.renderer();
    toolkit::UiContext ui(window.handle(), renderer, {.keyboardNavigation = false});
    const auto assets = platform::assetRoot();
    view::PictureCache pictures(assets);
    const GpuPreview gpu(pictures, assets / "shaders" / "aether", renderer);
    view::ScreenTexture screen(renderer);
    Player player(assets, options);
    if (!gpu.canPresent()) {
        player.request.view.gpuDisplay.reset();
    }
    PreviewWorker worker({.images = pictures.probe(),
                          .sampler = pictures.sampler(),
                          .contentRoot = assets,
                          .gpu = gpu.renderer()});

    bool onGpu = gpu.canPresent();
    std::uint64_t pending = 0;
    int frames = 0, fps = 0, presented = 0;
    Uint64 last = SDL_GetTicksNS(), sample = last;
    while (true) {
        const auto start = SDL_GetTicksNS();
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ui.process(event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                return 0;
            }
            if (event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
                throw std::runtime_error("Graphics device lost. Restart Aether Player.");
            }
            if (event.type == SDL_EVENT_RENDER_DEVICE_RESET) {
                screen.clear();
                player.dirty = true;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                const auto key = event.key.key;
                if (key == SDLK_ESCAPE) {
                    return 0;
                }
                if (key == SDLK_F11 && !options.hidden) {
                    const bool full = (SDL_GetWindowFlags(window.handle()) & SDL_WINDOW_FULLSCREEN) != 0;
                    SDL_SetWindowFullscreen(window.handle(), !full);
                } else {
                    player.key(key);
                }
            }
        }
        const auto viewport = window.viewport();
        if (!platform::drawable(viewport) || window.minimized()) {
            SDL_Delay(80);
            last = SDL_GetTicksNS();
            continue;
        }

        // At most one outstanding frame. Keep handling window events even during pipeline creation.
        if (player.loading && player.dirty) {
            pending = 0; // the worker discards superseded requests when changing scenes
        }
        if (!pending) {
            if (!player.loading && player.clock.playing()) {
                const double dt = options.hidden ? 1. / player.cap : double(start - last) * 1e-9;
                const auto tick = player.clock.advance(dt, player.lastStep);
                if (tick.wrapped && player.tour) {
                    player.select(player.index + 1);
                }
                player.dirty |= tick.advanced > 0;
            }
            last = start;
            if (player.dirty) {
                auto job = player.request;
                job.targetStep = player.clock.step();
                if (!player.loading) {
                    // The worker already owns this immutable scenario. Avoid hashing it every frame.
                    job.scenario.reset();
                }
                pending = worker.submit(std::move(job));
                player.dirty = false;
            }
        }
        bool fresh = false;
        if (pending) {
            const auto result = worker.waitFor(pending, std::chrono::milliseconds(8));
            if (!result) {
                continue;
            }
            pending = 0;
            if (!result->frame || !result->error.empty()) {
                throw std::runtime_error(result->error.empty() ? "No Aether frame" : result->error);
            }
            if (player.loading) {
                for (const auto& effect : result->stageReports) {
                    if (!effect.accepted) {
                        throw std::runtime_error("Aether could not load " + effect.source);
                    }
                }
                last = sample = SDL_GetTicksNS();
                presented = fps = 0;
            }
            const auto& frame = *result->frame;
            if (player.dirty && frame.plan.output != player.request.view.output) {
                continue; // Resolution changed while this frame was in flight.
            }
            onGpu = frame.renderer == Renderer::Gpu;
            const bool capture = !options.cleanCapture.empty() && frames + 1 == options.frames;
            std::string captureError;
            if (frame.gpuPicture) {
                if (!screen.present(*frame.gpuPicture)) {
                    player.request.view.gpuDisplay.reset();
                    player.dirty = true;
                    continue;
                }
                if (capture) {
                    captureError = view::saveImage(screen.width(), screen.height(),
                                                   frame.gpuPicture->download(), options.cleanCapture);
                }
            } else {
                const auto image = displayFinal(frame, player.display);
                if (!screen.upload(image.width, image.height, image.rgba, false)) {
                    throw std::runtime_error(screen.error());
                }
                if (capture) {
                    captureError =
                        view::saveImage(image.width, image.height, image.rgba, options.cleanCapture);
                }
            }
            if (!captureError.empty()) {
                throw std::runtime_error(captureError);
            }
            if (options.hidden && frames + 1 == options.frames) {
                std::fprintf(stderr, "Aether Player: %s %dx%d, ", onGpu ? "GPU" : "CPU", screen.width(),
                             screen.height());
                if (frame.gpu && frame.gpu->pixelShadows) {
                    std::fprintf(stderr, "per-pixel shadows\n");
                } else {
                    const auto light = frame.plan.light.map.size;
                    std::fprintf(stderr, "light grid %dx%d\n", light.width, light.height);
                }
            }
            player.map = frame.reference.map;
            player.lastStep = result->step;
            player.loading = false;
            fresh = true;
            ++presented;
            ++frames;
        }
        const auto now = SDL_GetTicksNS();
        if (now - sample >= 1000000000) {
            fps = int(std::lround(1e9 * presented / double(now - sample)));
            sample = now;
            presented = 0;
        }
        ui.begin(float(viewport.pixelHeight) / float(viewport.windowHeight),
                 SDL_GetWindowDisplayScale(window.handle()));
        draw(player, screen, onGpu, fps, ui.scale());
        SDL_SetRenderDrawColor(renderer, 5, 8, 12, 255);
        SDL_RenderClear(renderer);
        ui.finish();
        const bool done = options.frames && frames >= options.frames;
        if (done && !options.capture.empty()) {
            if (auto error = view::saveWindow(renderer, options.capture); !error.empty()) {
                throw std::runtime_error(error);
            }
        }
        SDL_RenderPresent(renderer);
        if (done) {
            return 0;
        }
        // Keep the CPU available to other applications. Hidden smoke tests use spaced samples.
        const auto interval = options.hidden ? 250000000ULL : 1000000000ULL / player.cap;
        const auto elapsed = SDL_GetTicksNS() - (fresh ? last : start);
        if (elapsed < interval) {
            SDL_DelayNS(interval - elapsed);
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        return play(parse(argc, argv));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Aether Player: %s\n", error.what());
        if (std::find_if(argv + 1, argv + argc, [](const char* arg) {
                return std::string_view(arg) == "--hidden";
            }) == argv + argc) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Aether Player", error.what(), nullptr);
        }
        return 1;
    }
}
