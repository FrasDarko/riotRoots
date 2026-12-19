// Interface test of the Rock look section (inspector, Terrain tab). It drives a hidden Foundry window with
// synthetic SDL input on a level from before OchreV1: gives it the OchreV1 look, moves and resets a
// parameter, chooses a palette and a colour, and checks the level saved after every step; shows a mask on the
// canvas, which the saved level knows nothing of; and takes every edit back with one undo each. Then it
// recolours a level with rooms in the rock (tunnels.json beside the given one): the canvas shows what the
// saved level shows when it is opened afresh, so the rock laid over the rooms has the new colours too.
//
//   rock_look_tool_tests <rock-gallery.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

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

/// The middle of the canvas, 560 x 400 points around its centre, as the window shows it: rgb, row by row.
std::vector<std::uint8_t> canvas(EditorDriver& d) {
    d.measure();
    d.editor->draw(*d.graphics, d.camera, d.viewport(), 1);
    SDL_Surface* read = SDL_RenderReadPixels(d.graphics->drawTarget(), nullptr);
    SDL_Surface* rgba = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(read);
    requireThat(rgba, "the window can be read back");
    const auto view = d.viewport();
    const double density = double(view.pixelWidth) / view.windowWidth;
    std::vector<std::uint8_t> rgb;
    for (int y = int((d.centreY - 200) * density); y < int((d.centreY + 200) * density); ++y) {
        const auto* row = static_cast<const std::uint8_t*>(rgba->pixels) + size_t(y) * size_t(rgba->pitch);
        for (int x = int((d.centreX - 280) * density); x < int((d.centreX + 280) * density); ++x) {
            rgb.insert(rgb.end(), row + size_t(x) * 4, row + size_t(x) * 4 + 3);
        }
    }
    SDL_DestroySurface(rgba);
    return rgb;
}
/// How many of its pixels have exactly one of the colours of the zones (Mode::Mask).
size_t zonePixels(EditorDriver& d) {
    const auto rgb = canvas(d);
    size_t count = 0;
    for (size_t i = 0; i < rgb.size(); i += 3) {
        for (size_t zone = 0; zone < 4; ++zone) {
            const auto& c = prkos::terrain::paint::MASK_COLOURS[zone];
            count += std::equal(c.begin(), c.end(), rgb.begin() + std::ptrdiff_t(i));
        }
    }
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

/// Run `body` on another editor, opened on `level` in the window of `d`. An editor expects to be the only one
/// with a Dear ImGui context, so that of `d` is put aside meanwhile.
void open(EditorDriver& d, const std::filesystem::path& level,
          const std::function<void(EditorDriver&)>& body) {
    ImGuiContext* const context = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(nullptr);
    {
        foundry::LevelEditor editor(level.string().c_str(), d.window, *d.graphics);
        EditorDriver own;
        own.window = d.window;
        own.graphics = d.graphics;
        own.editor = &editor;
        own.level = level;
        activeDriver() = &own;
        own.settle();
        body(own);
    }
    ImGui::SetCurrentContext(context);
    activeDriver() = &d;
}
void recolourRooms(EditorDriver& d, const std::filesystem::path& rooms) {
    const auto level = d.level.parent_path() / "rock-look-rooms.json";
    std::filesystem::copy_file(rooms, level, std::filesystem::copy_options::overwrite_existing);
    std::vector<std::uint8_t> before, recoloured, reopened;
    open(d, level, [&](EditorDriver& own) {
        own.measure();
        const auto [tabX, tabY] = own.controls.at("Terrain"); // the inspector's tab, traced after the tool
        own.click(tabX, tabY);
        const auto [x, y] = find(own, "OchreV1");
        own.click(x, y);
        own.save();
        before = canvas(own);
        choose(own, "Palette", "Slate");
        own.save();
        recoloured = canvas(own);
    });
    open(d, level, [&](EditorDriver& own) { reopened = canvas(own); });
    const auto differing = [](const auto& a, const auto& b) {
        size_t count = 0;
        for (size_t i = 0; i < std::min(a.size(), b.size()); i += 3) {
            int most = 0;
            for (size_t c = i; c < i + 3; ++c) {
                most = std::max(most, std::abs(int(a[c]) - int(b[c])));
            }
            count += most > 8;
        }
        return count;
    };
    std::printf("recoloured rock with rooms: %zu pixels change, %zu differ from the level opened afresh\n",
                differing(before, recoloured), differing(recoloured, reopened));
    requireThat(recoloured.size() == reopened.size() && differing(before, recoloured) > 5000,
                "the palette colours the rock");
    requireThat(differing(recoloured, reopened) < 50,
                "the rock laid over the rooms has the palette's colours too");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "rock look", "rock-look.json", [&](EditorDriver& d) {
        run(d);
        recolourRooms(d, std::filesystem::path(argv[1]).parent_path() / "tunnels.json");
    });
}
