/// @file
/// @brief Drives a hidden Foundry window with synthetic SDL input, exactly as a user would, for the
/// interface tests. Canvas and control positions come from the editor's F12 trace ("canvas ..." and
/// "control ..." log lines), so the tests follow layout changes.
/// @code
///   int main(int argc, char** argv) {
///       return runEditorTest(argc, argv, "room shape", "room-shape.json", [](EditorDriver& d) {
///           d.settle();
///           d.measure();
///           d.click(d.x(0), d.y(0));
///           requireThat(d.save().contains("environment"), "the level was saved");
///       });
///   }
/// @endcode
/// A test needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
/// skipped.
#pragma once
#include "editor/levelEditor.hpp"
#include "prkos/platform/window.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace foundry::testing {
using Json = nlohmann::json;

struct EditorDriver {
    SDL_Window* window{};
    Graphics* graphics{};
    LevelEditor* editor{};
    prkos::Camera camera;
    std::filesystem::path level;

    // From the F12 trace: canvas centre (logical pixels), camera centre (metres), logical px per metre.
    double centreX{}, centreY{}, cameraX{}, cameraY{}, scale{};
    std::map<std::string, std::pair<float, float>> controls;
    int contactBuilds{}; ///< How often the traces where buildings meet the rock were made.

    prkos::Viewport viewport() const {
        prkos::Viewport v{};
        SDL_GetWindowSize(window, &v.windowWidth, &v.windowHeight);
        SDL_GetWindowSizeInPixels(window, &v.pixelWidth, &v.pixelHeight);
        return v;
    }
    void frame() {
        editor->draw(*graphics, camera, viewport(), 1);
        SDL_RenderPresent(graphics->drawTarget());
        editor->presented(1, false);
    }
    /// Draw until the background work is done (generation, tiles), at most about four seconds.
    void settle() {
        for (int i = 0; i < 3; ++i) {
            frame();
        }
        for (int i = 0; i < 400 && editor->busy(); ++i) {
            frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    void send(SDL_Event event) {
        editor->event(event);
        frame();
    }
    void key(SDL_Keycode code, SDL_Scancode scancode, bool down, SDL_Keymod mod = SDL_KMOD_NONE) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = SDL_GetWindowID(window);
        e.key.key = code;
        e.key.scancode = scancode;
        e.key.mod = mod;
        e.key.down = down;
        send(e);
    }
    void press(SDL_Keycode code, SDL_Scancode scancode, SDL_Keymod mod = SDL_KMOD_NONE) {
        key(code, scancode, true, mod);
        key(code, scancode, false, mod);
    }
    void move(float x, float y) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = SDL_GetWindowID(window);
        e.motion.x = x;
        e.motion.y = y;
        send(e);
    }
    void button(float x, float y, Uint8 which, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = SDL_GetWindowID(window);
        e.button.x = x;
        e.button.y = y;
        e.button.button = which;
        e.button.down = down;
        send(e);
    }
    void click(float x, float y, Uint8 which = SDL_BUTTON_LEFT) {
        move(x, y);
        button(x, y, which, true);
        button(x, y, which, false);
    }
    void doubleClick(float x, float y) {
        click(x, y);
        button(x, y, SDL_BUTTON_LEFT, true);
        button(x, y, SDL_BUTTON_LEFT, false);
    }
    void drag(float x0, float y0, float x1, float y1, Uint8 which = SDL_BUTTON_LEFT) {
        move(x0, y0);
        button(x0, y0, which, true);
        for (int i = 1; i <= 12; ++i) {
            move(x0 + (x1 - x0) * float(i) / 12, y0 + (y1 - y0) * float(i) / 12);
        }
        button(x1, y1, which, false);
    }
    void wheel(float x, float y, float notches) {
        move(x, y); // the wheel zooms around the pointer, wherever the last motion left it
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_WHEEL;
        e.wheel.windowID = SDL_GetWindowID(window);
        e.wheel.y = notches;
        e.wheel.mouse_x = x;
        e.wheel.mouse_y = y;
        send(e);
    }
    /// Read the canvas transform and the control positions from one F12 frame.
    void measure() {
        controls.clear();
        key(SDLK_F12, SDL_SCANCODE_F12, true);
        frame();
        key(SDLK_F12, SDL_SCANCODE_F12, false);
    }
    float x(double metres) const {
        return float(centreX + (metres - cameraX) * scale);
    }
    float y(double metres) const {
        return float(centreY + (metres - cameraY) * scale);
    }
    /// Save with Ctrl+S and return the saved file.
    Json save() {
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
        press(SDLK_S, SDL_SCANCODE_S, SDL_KMOD_LCTRL);
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, false);
        settle();
        std::ifstream in(level);
        return Json::parse(in);
    }
    /// Undo `steps` edits with Ctrl+Z.
    void undo(int steps) {
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
        for (int i = 0; i < steps; ++i) {
            press(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL);
        }
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, false);
    }
};

inline EditorDriver*& activeDriver() {
    static EditorDriver* active = nullptr;
    return active;
}
inline void readTrace(void*, int, SDL_LogPriority, const char* message) {
    auto* active = activeDriver();
    if (!active) {
        return;
    }
    double a, b, c, d, e;
    float cx, cy;
    char label[128];
    if (std::sscanf(message, "canvas %lf %lf %lf %lf %lf", &a, &b, &c, &d, &e) == 5) {
        active->centreX = a, active->centreY = b, active->cameraX = c, active->cameraY = d, active->scale = e;
    } else if (std::sscanf(message, "control %f %f %127[^\n]", &cx, &cy, label) == 3) {
        active->controls[label] = {cx, cy};
    } else if (std::sscanf(message, "Contacts: %lf ms", &a) == 1) {
        ++active->contactBuilds;
    }
}
inline void requireThat(bool ok, const char* what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}
/// Scroll the inspector until the middle of `label` lies inside it, down or up, and return where.
inline std::pair<float, float> reveal(EditorDriver& d, const std::string& label) {
    const float x = 1050, y = 400; // in the inspector of the test's window, between its controls
    const auto inside = [&] {
        const auto at = d.controls.find(label);
        return at != d.controls.end() && at->second.second > 110 && at->second.second < 670;
    };
    d.measure();
    for (const float notches : {-1.f, 1.f}) {
        for (int i = 0; i < 60 && !inside(); ++i) {
            d.wheel(x, y, notches);
            d.measure();
        }
    }
    requireThat(inside(), ("the inspector has " + label).c_str());
    return d.controls[label];
}
/// Press a control of the inspector.
inline void pressControl(EditorDriver& d, const std::string& label) {
    const auto [x, y] = reveal(d, label);
    d.click(x, y);
    d.frame();
}
/// Choose from a menu of the inspector.
inline void choose(EditorDriver& d, const std::string& combo, const std::string& choice) {
    pressControl(d, combo);
    d.measure();
    requireThat(d.controls.contains(choice), ("the menu offers " + choice).c_str());
    const auto [x, y] = d.controls[choice];
    d.click(x, y);
    d.settle();
}
/// @brief Copy the level given on the command line into the scratch folder, open it in a hidden
/// editor window and run `body` on it. Usage: `<test> <level.json> <scratch folder>`.
/// @return The process exit code: 0 on success, 1 on failure, 2 on bad usage, 77 when skipped.
inline int runEditorTest(int argc, char** argv, const char* name, const char* copyName,
                         const std::function<void(EditorDriver&)>& body) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <level.json> <scratch folder>\n", argv[0]);
        return 2;
    }
    EditorDriver d;
    std::filesystem::create_directories(argv[2]);
    d.level = std::filesystem::path(argv[2]) / copyName;
    std::filesystem::copy_file(argv[1], d.level, std::filesystem::copy_options::overwrite_existing);

    std::optional<prkos::platform::VideoSession> video;
    prkos::platform::SdlOwner<SDL_Window, SDL_DestroyWindow> window;
    std::optional<Graphics> graphics;
    try {
        video.emplace();
        window.reset(SDL_CreateWindow(name, 1200, 720, SDL_WINDOW_HIDDEN));
        if (!window) {
            throw std::runtime_error(SDL_GetError());
        }
        graphics.emplace(window.get());
    } catch (const std::exception& error) {
        std::printf("%s: skipped, no desktop or GPU (%s)\n", name, error.what());
        return 77;
    }
    try {
        SDL_SetLogOutputFunction(readTrace, nullptr);
        activeDriver() = &d;
        const std::string path = d.level.string();
        LevelEditor editor(path.c_str(), window.get(), *graphics);
        d.window = window.get();
        d.graphics = &*graphics;
        d.editor = &editor;
        body(d);
        activeDriver() = nullptr;
        std::printf("%s: pass\n", name);
        return 0;
    } catch (const std::exception& error) {
        activeDriver() = nullptr;
        std::fprintf(stderr, "%s: %s\n", name, error.what());
        return 1;
    }
}
} // namespace foundry::testing
