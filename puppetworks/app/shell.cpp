#include "app/shell.hpp"

#include "pages/page.hpp"
#include "pages/playbackBar.hpp"
#include "play/defaultMovement.hpp"
#include "stage/machines.hpp"
#include "stage/wardrobe.hpp"
#include "workbench/movementExporter.hpp"
#include "workbench/playback.hpp"
#include "workbench/sharedTuning.hpp"

#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/inputDevices.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "toolkit/uiContext.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>

namespace puppetworks {
namespace stage = seedAndSprocket::stage;
namespace {
namespace platform = prkos::platform;

void savePicture(SDL_Renderer* renderer, const std::string& file) {
    SDL_Surface* pixels = SDL_RenderReadPixels(renderer, nullptr);
    platform::checkSdl(pixels != nullptr, "Read the window's picture");
    const bool saved = SDL_SavePNG(pixels, file.c_str());
    SDL_DestroySurface(pixels);
    platform::checkSdl(saved, "Save the window's picture");
    std::printf("wrote %s\n", file.c_str());
}

} // namespace

int runShell(const Options& options) {
    std::optional<platform::VideoSession> video;
    std::optional<platform::Window> window;
    std::optional<platform::GraphicsDevice> graphics;
    try {
        video.emplace();
        window.emplace(platform::WindowOptions{.title = "Puppetworks",
                                               .width = 1600,
                                               .height = 940,
                                               .minimumWidth = 900,
                                               .minimumHeight = 560,
                                               .hidden = options.hidden});
        graphics.emplace(window->handle());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "puppetworks: skipped, no desktop session (%s)\n", error.what());
        return 77;
    }
    SDL_Renderer* renderer = graphics->renderer();
    std::unique_ptr<prkos::paint::PainterlyRenderer> painter;
    if (graphics->gpu()) {
        try {
            painter = std::make_unique<prkos::paint::PainterlyRenderer>(graphics->gpu(), renderer,
                                                                        platform::assetRoot());
        } catch (const std::exception& error) {
            std::fprintf(stderr, "puppetworks: drawing without the engine's renderer (%s)\n", error.what());
        }
    }
    toolkit::UiContext ui(window->handle(), renderer, {.keyboardNavigation = false});
    platform::InputDevices input;
    stage::Wardrobe wardrobe(platform::assetRoot(), painter.get());
    wardrobe.choose(std::max(0, wardrobe.indexOf("model-d")));
    stage::Machines machines(platform::assetRoot(), painter.get());
    std::unique_ptr<SharedTuning> tuning;
    try {
        tuning = std::make_unique<SharedTuning>(platform::assetRoot() / "seeds/kinds.json");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "puppetworks: the seed kinds are not read (%s); the pod alone\n", error.what());
        tuning = std::make_unique<SharedTuning>();
    }
    MovementExporter exporter(seedAndSprocket::play::defaultMovement(platform::assetRoot()));
    try {
        tuning->openMovement(exporter.folder());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "puppetworks: starting from the build's own movement (%s)\n", error.what());
    }
    Playback playback;
    playback.setSpeed(options.speed);
    PageContext context{.renderer = renderer,
                        .painter = painter.get(),
                        .wardrobe = &wardrobe,
                        .machines = &machines,
                        .tuning = tuning.get(),
                        .playback = &playback,
                        .assets = platform::assetRoot().string(),
                        .course = options.course,
                        .strip = options.strip,
                        .demo = options.demo};
    const std::vector<std::unique_ptr<Page>> pages = makePages(context);

    std::size_t open = 0;
    if (!options.page.empty()) {
        const auto named = std::find_if(pages.begin(), pages.end(),
                                        [&](const auto& page) { return page->name() == options.page; });
        if (named == pages.end()) {
            std::fprintf(stderr, "puppetworks: no page '%s'; the pages:", options.page.c_str());
            for (const auto& page : pages) {
                std::fprintf(stderr, " %.*s", int(page->name().size()), page->name().data());
            }
            std::fputc('\n', stderr);
            return 2;
        }
        open = std::size_t(named - pages.begin());
    }

    bool running = true;
    int frame = 0;
    Uint64 last = SDL_GetTicksNS();
    while (running) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ui.process(event);
            input.handle(event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                running = false;
            }
        }
        const prkos::Viewport view = window->viewport();
        if (!platform::drawable(view) || window->minimized()) {
            SDL_Delay(16);
            last = SDL_GetTicksNS();
            continue;
        }
        const Uint64 now = SDL_GetTicksNS();
        const double seconds = options.frames > 0 ? 1.0 / 60 : std::min(double(now - last) / 1e9, 0.1);
        last = now;

        ui.begin(float(view.pixelHeight) / float(view.windowHeight),
                 SDL_GetWindowDisplayScale(window->handle()));
        playbackKeys(playback);
        playback.begin(seconds);
        const PageFrame pageFrame{
            .seconds = seconds, .devices = &input.state(), .keyboardFree = !ImGui::GetIO().WantTextInput};
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        constexpr ImGuiWindowFlags whole = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoBringToFrontOnFocus;
        if (ImGui::Begin("Puppetworks", nullptr, whole)) {
            if (ImGui::BeginTabBar("pages")) {
                for (std::size_t i = 0; i < pages.size(); ++i) {
                    char title[64];
                    std::snprintf(title, sizeof title, "%.*s###%.*s", int(pages[i]->title().size()),
                                  pages[i]->title().data(), int(pages[i]->name().size()),
                                  pages[i]->name().data());
                    const ImGuiTabItemFlags flags =
                        frame == 0 && i == open ? ImGuiTabItemFlags_SetSelected : 0;
                    if (ImGui::BeginTabItem(title, nullptr, flags)) {
                        if (ImGui::BeginChild("##page", {0, -playbackBarHeight()}, ImGuiChildFlags_None,
                                              ImGuiWindowFlags_NoScrollbar |
                                                  ImGuiWindowFlags_NoScrollWithMouse)) {
                            pages[i]->frame(pageFrame);
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }
            exporter.update();
            playbackBar(playback, exporter, *tuning);
        }
        ImGui::End();

        SDL_SetRenderDrawColor(renderer, 22, 27, 29, 255);
        SDL_RenderClear(renderer);
        ui.finish();
        ++frame;
        const bool done = options.frames > 0 && frame >= options.frames;
        if (done && !options.capture.empty()) {
            savePicture(renderer, options.capture);
        }
        SDL_RenderPresent(renderer);
        running = running && !done;
    }
    return 0;
}

} // namespace puppetworks
