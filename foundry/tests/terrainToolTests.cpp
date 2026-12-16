// Interface test of the Terrain tool and the camera. It drives a hidden Foundry window with synthetic
// SDL input, exactly as a user would, saves with Ctrl+S after every step and checks the saved level.
//
//   terrain_tool_tests <rock-gallery.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"

#include <cmath>

namespace {
using namespace foundry::testing;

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

void run(EditorDriver& d) {
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");
    const double pixel = 1 / d.scale; // one logical pixel in metres

    // Drag the top point of walk-2 (29.25, 7) up by two metres.
    d.move(d.x(29.25), d.y(7));
    d.button(d.x(29.25), d.y(7), SDL_BUTTON_LEFT, true);
    for (int i = 1; i <= 10; ++i) {
        d.move(d.x(29.25), d.y(7 - 0.2 * i));
    }
    d.button(d.x(29.25), d.y(5), SDL_BUTTON_LEFT, false);
    auto terrain = d.save().at("terrain");
    requireThat(near(curve(terrain, "walk-2").at("points").at(2), 29.25, 5, 2 * pixel),
                "a dragged point moves");

    // Shift+drag on empty space draws a new line.
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);
    d.drag(d.x(58), d.y(4), d.x(74), d.y(3));
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, false);
    terrain = d.save().at("terrain");
    requireThat(terrain.at("curves").size() == 4, "Shift+drag draws a new line");

    // Right-click deletes a point.
    d.click(d.x(65.75), d.y(9), SDL_BUTTON_RIGHT);
    terrain = d.save().at("terrain");
    requireThat(curve(terrain, "walk-3").at("points").size() == 2, "right-click deletes a point");

    // Click a line to select it, then double-click empty space to add a point to it.
    d.click(d.x(13.5), d.y(15.75));
    d.doubleClick(d.x(34), d.y(14));
    terrain = d.save().at("terrain");
    requireThat(curve(terrain, "walk-1").at("points").size() == 13, "double-click adds a point to the line");

    // Double-click a point deletes it.
    d.doubleClick(d.x(5), d.y(16.5));
    terrain = d.save().at("terrain");
    requireThat(curve(terrain, "walk-1").at("points").size() == 12, "double-click deletes a point");

    // The selected line (walk-1, clicked above) has sliders of its own, below the list of lines.
    d.measure();
    requireThat(d.controls.contains("line legs"), "the selected line's legs slider is visible");
    const auto [lineX, lineY] = d.controls["line legs"];
    d.drag(lineX, lineY, lineX - 250, lineY);
    terrain = d.save().at("terrain");
    requireThat(curve(terrain, "walk-1").at("parameters").at("legs").get<double>() == 0 &&
                    !curve(terrain, "walk-2").contains("parameters"),
                "a line's slider sets a parameter of that line only");

    // A shape slider previews while it moves and commits on release. The wheel scrolls the inspector
    // down to it.
    d.measure();
    for (int i = 0; i < 30 && !d.controls.contains("arches"); ++i) {
        d.wheel(lineX, lineY, -1);
        d.measure();
    }
    d.wheel(lineX, lineY, -1);
    d.measure();
    requireThat(d.controls.contains("arches"), "the arches slider is visible");
    const auto [sliderX, sliderY] = d.controls["arches"];
    d.drag(sliderX - 100, sliderY, sliderX + 150, sliderY);
    terrain = d.save().at("terrain");
    requireThat(terrain.at("parameters").at("arches").get<double>() == 8, "a slider sets a parameter");

    // Undo takes every step back.
    d.undo(7);
    terrain = d.save().at("terrain");
    requireThat(!curve(terrain, "walk-1").contains("parameters"), "undo removes the line's own value");
    requireThat(terrain.at("curves").size() == 3 && terrain.at("parameters").empty() &&
                    near(curve(terrain, "walk-2").at("points").at(2), 29.25, 7, 1e-9),
                "undo restores the opened level");

    // Camera: wheel zoom keeps the point under the pointer, a drag on empty space pans, F fits.
    d.measure();
    const double fitted = d.scale;
    const float px = d.x(20), py = d.y(10);
    d.wheel(px, py, 3);
    d.measure();
    requireThat(d.scale > fitted * 1.5 && std::abs(d.x(20) - px) < 1 && std::abs(d.y(10) - py) < 1,
                "the wheel zooms around the pointer");
    const double before = d.cameraX;
    d.drag(d.x(20), d.y(1), d.x(20) + 100, d.y(1));
    d.measure();
    requireThat(std::abs(d.cameraX - (before - 100 / d.scale)) < 2 / d.scale, "dragging empty space pans");
    for (int i = 0; i < 40; ++i) {
        d.wheel(px, py, -1);
    }
    d.measure();
    requireThat(std::abs(d.scale - fitted / 2) < 0.05 * fitted, "zooming out stops at half the fitted size");
    d.press(SDLK_F, SDL_SCANCODE_F);
    d.measure();
    requireThat(std::abs(d.scale - fitted) < 1e-6, "F fits the level again");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "terrain tool", "terrain-tool.json", run);
}
