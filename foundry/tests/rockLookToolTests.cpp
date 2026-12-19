// Interface test of the Rock look section (inspector, Terrain tab). It drives a hidden Foundry window with
// synthetic SDL input on a level from before OchreV1: gives it the OchreV1 look, moves and resets a
// parameter, chooses a palette and a colour, and checks the level saved after every step; shows a mask on the
// canvas, which the saved level knows nothing of; and takes every edit back with one undo each.
//
//   rock_look_tool_tests <rock-gallery.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

namespace {
using namespace foundry::testing;

/// Scroll the inspector until a control shows, and return where it is.
std::pair<float, float> find(EditorDriver& d, const std::string& control) {
    int width, height;
    SDL_GetWindowSize(d.window, &width, &height);
    for (const float notch : {-1.f, 1.f}) { // down to the end, then up again
        for (int i = 0; i < 60; ++i) {
            d.frame();
            d.measure();
            // (not at the very edge of the panel, where a popup would not open beside the control)
            if (const auto found = d.controls.find(control);
                found != d.controls.end() && found->second.second < float(height) * .9f) {
                return found->second;
            }
            d.wheel(float(width) - 60, float(height) * .6f, notch);
        }
    }
    throw std::runtime_error("no control '" + control + "' in the inspector");
}
void choose(EditorDriver& d, const std::string& combo, const std::string& entry) {
    const auto [x, y] = find(d, combo);
    d.click(x, y);
    d.frame();
    d.measure();
    requireThat(d.controls.contains(entry), ("the list of '" + combo + "' holds '" + entry + "'").c_str());
    const auto [ex, ey] = d.controls[entry];
    d.click(ex, ey);
    d.settle();
}

/// How many pixels of the window have exactly one of the colours of the zones (Mode::Mask).
size_t zonePixels(EditorDriver& d) {
    d.editor->draw(*d.graphics, d.camera, d.viewport(), 1);
    SDL_Surface* read = SDL_RenderReadPixels(d.graphics->drawTarget(), nullptr);
    SDL_Surface* rgba = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(read);
    requireThat(rgba, "the window can be read back");
    size_t count = 0;
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row = static_cast<const std::uint8_t*>(rgba->pixels) + size_t(y) * size_t(rgba->pitch);
        for (int x = 0; x < rgba->w; ++x) {
            for (size_t zone = 0; zone < 4; ++zone) {
                const auto& c = prkos::terrain::paint::MASK_COLOURS[zone];
                count += row[x * 4] == c[0] && row[x * 4 + 1] == c[1] && row[x * 4 + 2] == c[2];
            }
        }
    }
    SDL_DestroySurface(rgba);
    return count;
}

void run(EditorDriver& d) {
    d.settle();
    const Json opened = d.save().at("terrain");
    requireThat(!opened.contains("look"), "the level is from before OchreV1");

    const auto [styleX, styleY] = find(d, "OchreV1");
    d.click(styleX, styleY);
    Json look = d.save().at("terrain").at("look");
    requireThat(look.at("version") == 2 && look.at("palette") == "ochre",
                "the switch gives it the OchreV1 look");
    const Json defaults = look;

    // A slider sets its parameter on release, Reset gives the default back.
    const auto [peelX, peelY] = find(d, "look peel");
    d.drag(peelX, peelY, peelX + 200, peelY);
    look = d.save().at("terrain").at("look");
    requireThat(look.at("peel") == 1 && look.at("compactness") == defaults.at("compactness"),
                "a slider sets its parameter and no other");
    const auto [resetX, resetY] = find(d, "Reset##look peel");
    d.click(resetX, resetY);
    requireThat(d.save().at("terrain").at("look") == defaults, "Reset gives the default back");

    // Colours: a preset, then a colour for one role, picked in the square that opens over its swatch (find()
    // leaves the swatch near the bottom of the window, so there is no room below it).
    choose(d, "Palette", "Slate");
    look = d.save().at("terrain").at("look");
    requireThat(look.at("palette") == "slate", "a palette is chosen");
    const Json slate = look;
    const auto [swatchX, swatchY] = find(d, "look body");
    d.click(swatchX, swatchY);
    d.frame();
    d.frame();
    d.drag(swatchX - 60, swatchY - 250, swatchX + 20, swatchY - 200);
    d.press(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
    look = d.save().at("terrain").at("look");
    requireThat(look != slate && look.at("palette") == "slate" &&
                    look.dump().find("\"body\":\"#") != std::string::npos,
                "a colour of the designer's replaces that of one role");

    // A mask shows on the canvas, and the level stays as it is.
    requireThat(zonePixels(d) < 100, "the rock is painted as it looks");
    choose(d, "Rock view", "Zones");
    const size_t shown = zonePixels(d);
    requireThat(shown > 20000, "the zones of the rock are painted");
    requireThat(d.save().at("terrain").at("look") == look, "a view is not part of the level");
    choose(d, "Rock view", "Off");
    requireThat(zonePixels(d) < 100, "the rock is painted as it looks again");

    // Style, slider, reset, palette and colour: one undo step each.
    d.undo(1);
    requireThat(d.save().at("terrain").at("look") == slate, "picking a colour is one undo step");
    d.undo(3);
    requireThat(d.save().at("terrain").at("look") == defaults,
                "so are the palette, the reset and the slider");
    d.undo(1);
    requireThat(d.save().at("terrain") == opened, "and the switch, which brings the opened level back");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "rock look", "rock-look.json", run);
}
