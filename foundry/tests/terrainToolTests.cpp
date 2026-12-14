// Interface test of the Terrain tool and the camera. It drives a hidden Foundry window with synthetic
// SDL input, exactly as a user would, saves with Ctrl+S after every step and checks the saved level.
//
//   terrain_tool_tests <rock-gallery.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped. Canvas and control positions come from the editor's F12 trace ("canvas ..." and
// "control ..." log lines), so the test follows layout changes.
#include "editor/levelEditor.hpp"
#include "riot/platform/window.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using Json = nlohmann::json;

struct Driver {
    SDL_Window* window{};
    foundry::Graphics* graphics{};
    foundry::LevelEditor* editor{};
    riot::Camera camera;
    std::filesystem::path level;

    // From the F12 trace: canvas centre (logical pixels), camera centre (metres), logical px per metre.
    double centreX{}, centreY{}, cameraX{}, cameraY{}, scale{};
    std::map<std::string, std::pair<float, float>> controls;

    riot::Viewport viewport() const {
        riot::Viewport v{};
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
    /// Save with Ctrl+S and return the terrain block of the saved file.
    Json save() {
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
        press(SDLK_S, SDL_SCANCODE_S, SDL_KMOD_LCTRL);
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, false);
        settle();
        std::ifstream in(level);
        return Json::parse(in).at("terrain");
    }
};

Driver* active = nullptr;

void trace(void*, int, SDL_LogPriority, const char* message) {
    if (!active) {
        return;
    }
    double a, b, c, d, e;
    float cx, cy;
    char label[64];
    if (std::sscanf(message, "canvas %lf %lf %lf %lf %lf", &a, &b, &c, &d, &e) == 5) {
        active->centreX = a, active->centreY = b, active->cameraX = c, active->cameraY = d, active->scale = e;
    } else if (std::sscanf(message, "control %f %f %63s", &cx, &cy, label) == 3) {
        active->controls[label] = {cx, cy};
    }
}

void require(bool ok, const char* what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

const Json& curve(const Json& terrain, const char* id) {
    for (const auto& c : terrain.at("curves")) {
        if (c.at("id") == id) {
            return c;
        }
    }
    throw std::runtime_error(std::string("missing curve ") + id);
}

bool near(const Json& point, double x, double y, double tolerance) {
    return std::abs(point.at("x").get<double>() - x) < tolerance &&
           std::abs(point.at("y").get<double>() - y) < tolerance;
}

void run(Driver& d) {
    d.settle();
    d.measure();
    require(d.scale > 0, "the canvas reports its transform");
    const double pixel = 1 / d.scale; // one logical pixel in metres

    // Drag the top point of walk-2 (29.25, 7) up by two metres.
    d.move(d.x(29.25), d.y(7));
    d.button(d.x(29.25), d.y(7), SDL_BUTTON_LEFT, true);
    for (int i = 1; i <= 10; ++i) {
        d.move(d.x(29.25), d.y(7 - 0.2 * i));
    }
    d.button(d.x(29.25), d.y(5), SDL_BUTTON_LEFT, false);
    auto terrain = d.save();
    require(near(curve(terrain, "walk-2").at("points").at(2), 29.25, 5, 2 * pixel), "a dragged point moves");

    // Shift+drag on empty space draws a new line.
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);
    d.drag(d.x(58), d.y(4), d.x(74), d.y(3));
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, false);
    terrain = d.save();
    require(terrain.at("curves").size() == 4, "Shift+drag draws a new line");

    // Right-click deletes a point.
    d.click(d.x(65.75), d.y(9), SDL_BUTTON_RIGHT);
    terrain = d.save();
    require(curve(terrain, "walk-3").at("points").size() == 2, "right-click deletes a point");

    // Click a line to select it, then double-click empty space to add a point to it.
    d.click(d.x(13.5), d.y(15.75));
    d.doubleClick(d.x(34), d.y(14));
    terrain = d.save();
    require(curve(terrain, "walk-1").at("points").size() == 13, "double-click adds a point to the line");

    // Double-click a point deletes it.
    d.doubleClick(d.x(5), d.y(16.5));
    terrain = d.save();
    require(curve(terrain, "walk-1").at("points").size() == 12, "double-click deletes a point");

    // A shape slider previews while it moves and commits on release.
    d.measure();
    require(d.controls.contains("arches"), "the arches slider is visible");
    const auto [sliderX, sliderY] = d.controls["arches"];
    d.drag(sliderX - 100, sliderY, sliderX + 150, sliderY);
    terrain = d.save();
    require(terrain.at("parameters").at("arches").get<double>() == 8, "a slider sets a parameter");

    // Undo takes every step back.
    d.key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
    for (int i = 0; i < 6; ++i) {
        d.press(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL);
    }
    d.key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, false);
    terrain = d.save();
    require(terrain.at("curves").size() == 3 && terrain.at("parameters").empty() &&
                near(curve(terrain, "walk-2").at("points").at(2), 29.25, 7, 1e-9),
            "undo restores the opened level");

    // Camera: wheel zoom keeps the point under the pointer, a drag on empty space pans, F fits.
    d.measure();
    const double fitted = d.scale;
    const float px = d.x(20), py = d.y(10);
    d.wheel(px, py, 3);
    d.measure();
    require(d.scale > fitted * 1.5 && std::abs(d.x(20) - px) < 1 && std::abs(d.y(10) - py) < 1,
            "the wheel zooms around the pointer");
    const double before = d.cameraX;
    d.drag(d.x(20), d.y(1), d.x(20) + 100, d.y(1));
    d.measure();
    require(std::abs(d.cameraX - (before - 100 / d.scale)) < 2 / d.scale, "dragging empty space pans");
    for (int i = 0; i < 40; ++i) {
        d.wheel(px, py, -1);
    }
    d.measure();
    require(std::abs(d.scale - fitted / 2) < 0.05 * fitted, "zooming out stops at half the fitted size");
    d.press(SDLK_F, SDL_SCANCODE_F);
    d.measure();
    require(std::abs(d.scale - fitted) < 1e-6, "F fits the level again");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fputs("usage: terrain_tool_tests <rock-gallery.json> <scratch folder>\n", stderr);
        return 2;
    }
    Driver d;
    std::filesystem::create_directories(argv[2]);
    d.level = std::filesystem::path(argv[2]) / "terrain-tool.json";
    std::filesystem::copy_file(argv[1], d.level, std::filesystem::copy_options::overwrite_existing);

    std::optional<riot::platform::VideoSession> video;
    riot::platform::SdlOwner<SDL_Window, SDL_DestroyWindow> window;
    std::optional<foundry::Graphics> graphics;
    try {
        video.emplace();
        window.reset(SDL_CreateWindow("terrain tool test", 1200, 720, SDL_WINDOW_HIDDEN));
        if (!window) {
            throw std::runtime_error(SDL_GetError());
        }
        graphics.emplace(window.get());
    } catch (const std::exception& error) {
        std::printf("terrain tool: skipped, no desktop or GPU (%s)\n", error.what());
        return 77;
    }
    try {
        SDL_SetLogOutputFunction(trace, nullptr);
        active = &d;
        const std::string path = d.level.string();
        foundry::LevelEditor editor(path.c_str(), window.get(), *graphics);
        d.window = window.get();
        d.graphics = &*graphics;
        d.editor = &editor;
        run(d);
        std::puts("terrain tool: drawing, editing, sliders, undo and camera pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "terrain tool: %s\n", error.what());
        return 1;
    }
}
