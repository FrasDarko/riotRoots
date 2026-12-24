#include "atlas/runtime.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include <imgui.h>
#include <stdexcept>
using namespace atlas;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            throw std::runtime_error(#test);                                                                 \
        }                                                                                                    \
    } while (false)
int main() {
    SDL_Event e{};
    Input input;
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.scancode = SDL_SCANCODE_A;
    CHECK(input.capture(e, true, false));
    e.type = SDL_EVENT_KEY_UP;
    CHECK(input.capture(e, false, false));
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button = 1;
    CHECK(input.capture(e, false, true));
    e.type = SDL_EVENT_MOUSE_MOTION;
    CHECK(input.capture(e, false, false));
    e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    CHECK(!input.capture(e, false, false));
    e.type = SDL_EVENT_MOUSE_MOTION;
    CHECK(!input.capture(e, false, false));
    prkos::platform::VideoSession video;
    prkos::platform::Window window({.width = 840, .height = 480, .hidden = true});
    prkos::platform::GraphicsDevice gpu(window.handle());
    // Check allocations at the allocator boundary, after the context and both backends shut down.
    struct Counters {
        ImGuiMemAllocFunc allocate;
        ImGuiMemFreeFunc release;
        void* previous;
        int outstanding{};
    } tracker{};
    ImGui::GetAllocatorFunctions(&tracker.allocate, &tracker.release, &tracker.previous);
    ImGui::SetAllocatorFunctions(
        [](size_t bytes, void* data) -> void* {
            auto& counters = *static_cast<Counters*>(data);
            void* result = counters.allocate(bytes, counters.previous);
            if (result) {
                ++counters.outstanding;
            }
            return result;
        },
        [](void* block, void* data) {
            auto& counters = *static_cast<Counters*>(data);
            if (block) {
                --counters.outstanding;
            }
            counters.release(block, counters.previous);
        },
        &tracker);
    for (unsigned world = 0; world < 20; ++world) {
        Runtime app(window.handle(), gpu.renderer(), prkos::platform::assetRoot(), 16.67, "");
        for (unsigned i = 0; i < 5; ++i) {
            e = {};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = SDLK_F8;
            auto start = SDL_GetTicksNS();
            CHECK(app.event(e) && app.panels());
            app.begin(1, 0, .01);
            app.time(.01);
            app.simulationDone();
            Scene scene{};
            scene.viewport = window.viewport();
            app.draw(scene);
            app.presenting();
            SDL_RenderPresent(gpu.renderer());
            app.end(1);
            if (i == 0) {
                SDL_Log("ATLAS world=%u first_open_present_ms=%.3f", world + 1,
                        double(SDL_GetTicksNS() - start) * 1e-6);
            }
            e.key.key = i % 2 == 0 ? SDLK_F12 : SDLK_F8;
            CHECK(app.event(e));
            app.begin(2, 1, .01);
            CHECK(!app.active() && !ImGui::GetCurrentContext());
            CHECK(tracker.outstanding == 0);
            if (i == 2) {
                SDL_SetWindowSize(window.handle(), world % 2 ? 1240 : 840, 560);
            }
        }
    }
    ImGui::SetAllocatorFunctions(tracker.allocate, tracker.release, tracker.previous);
    SDL_Log("ATLAS 100 open/close cycles in 20 world contexts passed, retained ImGui allocations=%d",
            tracker.outstanding);
    // The load dialog takes keyboard ownership, reports a rejected file and allows another request.
    const auto assets = prkos::platform::assetRoot();
    const auto path = assets / "levels/examples/rock-gallery.json";
    Runtime app(window.handle(), gpu.renderer(), assets, 16.67, "panels", path);
    Id frame = 0;
    auto draw = [&] {
        ++frame;
        app.begin(frame, frame, .01);
        app.time(.01);
        app.simulationDone();
        Scene scene{};
        scene.viewport = window.viewport();
        app.draw(scene);
        app.presenting();
        SDL_RenderPresent(gpu.renderer());
        app.end(60.52);
    };
    auto open = [&] {
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.key = SDLK_O;
        key.key.mod = SDL_KMOD_CTRL;
        CHECK(app.event(key));
        draw();
        draw();
        draw();
    };
    auto press = [&](ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        draw();
        ImGui::GetIO().AddKeyEvent(key, false);
        draw();
    };
    draw();
    open();
    press(ImGuiKey_Enter);
    CHECK(app.levelRequest() == path);
    app.levelFailed("Test load failed");
    draw();
    CHECK(app.levelRequest().empty() && app.panels());
    press(ImGuiKey_Escape);
    open();
    press(ImGuiKey_Enter);
    CHECK(app.levelRequest() == path);
}
