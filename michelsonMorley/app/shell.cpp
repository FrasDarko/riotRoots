#include "app/shell.hpp"

#include "app/demo.hpp"
#include "app/layout.hpp"
#include "app/workbench.hpp"
#include "studio/lighting.hpp"

#include "prkos/aether/reference.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "toolkit/uiContext.hpp"

#include <backends/imgui_impl_sdlrenderer3.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <system_error>

#ifndef MICHELSON_MORLEY_CONTENT_ROOT
#define MICHELSON_MORLEY_CONTENT_ROOT "assets"
#endif

namespace michelsonMorley {
namespace {
namespace platform = prkos::platform;

/// The user's folder for drafts, thumbnails, diagnostics and the session; a temporary one with
/// --no-session, removed at exit.
struct LocalFolder {
    std::filesystem::path path;
    bool temporary = false;

    explicit LocalFolder(bool noSession) {
        if (!noSession) {
            if (char* pref = SDL_GetPrefPath("SeedAndSprocket", "MichelsonMorley")) {
                path = pref;
                SDL_free(pref);
                return;
            }
        }
        std::error_code error;
        path = std::filesystem::temp_directory_path(error) /
               ("michelson-morley-" + std::to_string(SDL_GetTicksNS()));
        std::filesystem::create_directories(path, error);
        temporary = true;
    }
    ~LocalFolder() {
        if (temporary) {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    }
    LocalFolder(const LocalFolder&) = delete;
    LocalFolder& operator=(const LocalFolder&) = delete;
};

std::filesystem::path contentRootOf(const Options& options, const EditorSession& session) {
    if (!options.content.empty()) {
        return normalPath(options.content);
    }
    if (!session.contentRoot.empty() && std::filesystem::is_directory(session.contentRoot)) {
        return normalPath(session.contentRoot);
    }
    return normalPath(MICHELSON_MORLEY_CONTENT_ROOT);
}

void applyOptions(Workbench& bench, const Options& options) {
    for (const std::string& file : options.open) {
        bench.open(file);
    }
    if (!options.workspace.empty()) {
        bench.showWorkspace(options.workspace);
    }
    if (options.step) {
        bench.preview().clock().seekStep(*options.step);
    }
    if (!options.channel.empty()) {
        if (const std::optional<LightingChannel> channel = channelNamed(options.channel)) {
            const ChannelInfo& info = channelInfo(*channel);
            bench.preview().view.channel = info.view;
            bench.preview().view.linearHdr = *channel == LightingChannel::LinearHdr;
            bench.preview().view.clean = *channel == LightingChannel::Clean;
        } else {
            bench.note("Unknown channel '" + options.channel + "' (--channel): showing Final",
                       Message::Level::Warning);
        }
    }
}
} // namespace

int runShell(const Options& options) {
    std::unique_ptr<Demo> demo;
    if (!options.demo.empty()) {
        demo = makeDemo(options.demo, options);
        if (!demo) {
            std::string names;
            for (const std::string& n : demoNames()) {
                names += " " + n;
            }
            std::fprintf(stderr, "michelson-morley: no demo '%s'; the demos:%s\n", options.demo.c_str(),
                         names.c_str());
            return 2;
        }
    }
    std::optional<platform::VideoSession> video;
    std::optional<platform::Window> window;
    std::optional<platform::GraphicsDevice> graphics;
    try {
        video.emplace();
        window.emplace(platform::WindowOptions{.title = "MichelsonMorley",
                                               .width = 1600,
                                               .height = 940,
                                               .minimumWidth = 1100,
                                               .minimumHeight = 680,
                                               .hidden = options.hidden});
        graphics.emplace(window->handle());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "michelson-morley: skipped, no desktop session (%s)\n", error.what());
        return 77;
    }
    SDL_Renderer* renderer = graphics->renderer();
    toolkit::UiContext ui(window->handle(), renderer, {.keyboardNavigation = false});

    const LocalFolder local(options.noSession);
    const std::filesystem::path sessionFile =
        options.noSession ? std::filesystem::path() : local.path / "session.json";
    EditorSession session;
    if (!sessionFile.empty()) {
        std::vector<std::string> problems;
        if (std::optional<EditorSession> read = loadSession(sessionFile, &problems)) {
            session = std::move(*read);
        }
    }
    auto bench = std::make_unique<Workbench>(
        WorkbenchSetup{
            .contentRoot = contentRootOf(options, session),
            .localFolder = local.path,
            .sessionFile = sessionFile,
            .renderer = renderer,
            .shaderFolder = std::filesystem::path(SDL_GetBasePath()) / "assets" / "shaders" / "aether",
            .appVersion = "michelson-morley",
            .runtimeVersion = "prkos engine with aether (" + graphics->backendName() + " compositor)"},
        session);
    if (!options.cleanCapture.empty() || !options.demo.empty()) {
        bench->preview().disableGpuDisplay(); // clean images and demo checks read the preview's bytes
    }
    applyOptions(*bench, options);
    if (!std::filesystem::is_directory(bench->contentRoot())) {
        bench->note("The content root " + bench->contentRoot().string() + " is not a folder (--content)",
                    Message::Level::Error);
    }

    const bool wantsCapture = !options.capture.empty() || !options.cleanCapture.empty();
    using Clock = std::chrono::steady_clock;
    std::optional<Clock::time_point> waitingSince;
    bool running = true;
    bool timedOut = false;
    int frame = 0;
    Uint64 last = SDL_GetTicksNS();
    while (running) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ui.process(event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                // Without a device the unsaved-documents dialog cannot be shown: the drafts are written.
                bench->requestQuit(options.automated() || !bench->graphicsAvailable());
            } else if (event.type == SDL_EVENT_RENDER_DEVICE_RESET && bench->graphicsAvailable()) {
                // Every texture must be made again, Dear ImGui's font atlas included.
                ImGui_ImplSDLRenderer3_DestroyDeviceObjects();
                ImGui_ImplSDLRenderer3_CreateDeviceObjects();
                bench->graphicsReset();
                std::printf("graphics device reset: textures made again\n");
            } else if (event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
                const std::size_t drafts = bench->graphicsLost();
                std::fprintf(stderr,
                             "michelson-morley: the graphics device was lost and this window cannot make it "
                             "again; %zu modified document(s) are written as recovery drafts to %s; start "
                             "again to recover them\n",
                             drafts, bench->recovery().folder().string().c_str());
            }
        }
        if (!bench->graphicsAvailable()) {
            // Nothing is drawn or presented any more. Jobs (the drafts), the watcher and the worker go on
            // until the window is closed; a scripted run ends here, once the drafts are on disk.
            SDL_Delay(16);
            bench->update(0);
            if (options.automated()) {
                bench->jobs().waitIdle();
                std::printf("recovery drafts on disk: %zu\n", bench->recovery().list().size());
                bench->requestQuit(true);
            }
            running = !bench->quitting();
            continue;
        }
        const prkos::Viewport view = window->viewport();
        if (!platform::drawable(view) || window->minimized()) {
            SDL_Delay(16);
            last = SDL_GetTicksNS();
            bench->update(0); // jobs, watcher and the worker's results go on while minimised
            running = !bench->quitting();
            continue;
        }
        const Uint64 now = SDL_GetTicksNS();
        const double seconds = options.automated() ? 1.0 / 60 : std::min(double(now - last) / 1e9, 0.1);
        last = now;

        ui.begin(float(view.pixelHeight) / float(view.windowHeight),
                 SDL_GetWindowDisplayScale(window->handle()));
        if (demo) {
            demo->frame(*bench);
        }
        bench->update(seconds);
        drawWindow(*bench, ui);

        SDL_SetRenderDrawColor(renderer, 18, 21, 23, 255);
        SDL_RenderClear(renderer);
        ui.finish();
        ++frame;

        bool done = options.frames > 0 && frame >= options.frames;
        if (done && (wantsCapture || demo)) {
            // A scripted run ends once its script has run, however fast the device draws the frames; a
            // capture also shows the requested state. Both wait at most a minute. While playing nothing
            // settles: the newest picture is taken as it is.
            const bool ready = (!demo || demo->done()) && (!wantsCapture || bench->preview().settled() ||
                                                           bench->preview().clock().playing());
            if (!waitingSince) {
                waitingSince = Clock::now();
            }
            if (!ready && Clock::now() - *waitingSince < std::chrono::seconds(60)) {
                done = false;
            } else if (!ready) {
                timedOut = true;
                std::fprintf(stderr, "michelson-morley: the %s within a minute; %s anyway\n",
                             demo && !demo->done() ? "demo did not finish" : "preview did not settle",
                             wantsCapture ? "capturing" : "ending");
            }
        }
        if (done && !options.capture.empty()) {
            const std::string error = view::saveWindow(renderer, options.capture);
            std::printf("%s\n", error.empty() ? ("wrote " + options.capture).c_str() : error.c_str());
        }
        if (done && !options.cleanCapture.empty()) {
            const DisplayImage& picture = bench->preview().picture();
            const std::string error =
                view::saveImage(picture.width, picture.height, picture.rgba, options.cleanCapture);
            std::printf("%s\n", error.empty() ? ("wrote " + options.cleanCapture).c_str() : error.c_str());
        }
        SDL_RenderPresent(renderer);
        // A hidden swapchain may return immediately. Pace scripted captures while the same
        // GPU is building a preview, otherwise empty UI submissions can starve the worker.
        if (options.hidden && (wantsCapture || demo) && !done) {
            constexpr Uint64 interval = 1'000'000'000 / 60;
            const Uint64 elapsed = SDL_GetTicksNS() - now;
            if (elapsed < interval) {
                SDL_DelayNS(interval - elapsed);
            }
        }
        if (done) {
            bench->requestQuit(true);
        }
        running = !bench->quitting();
    }
    bench.reset(); // the session is written, the threads are joined, textures go before the compositor
    return timedOut ? 1 : 0;
}
} // namespace michelsonMorley
