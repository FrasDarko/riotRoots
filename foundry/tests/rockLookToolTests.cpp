// Interface test of the Rock look section (inspector, Terrain tab). It drives a hidden Foundry window with
// synthetic SDL input on a level from before OchreV1: gives it the OchreV1 look, moves and resets a
// parameter, chooses a palette and a colour, and checks the level saved after every step; shows a mask on the
// canvas, which the saved level knows nothing of; and takes every edit back with one undo each. Then it
// recolours a level with buildings set into the rock (set-in-rock.json beside the given one): the canvas
// shows what the saved level shows when it is opened afresh, so what has settled on the buildings has the
// new colours too.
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

    const auto [enableX, enableY] = find(d, "Terrain detail");
    d.click(enableX, enableY);
    const auto enabled = d.save().at("terrain");
    requireThat(enabled.at("terrainDetail").at("enabled") == true, "details work on a legacy level");
    const auto [veinsX, veinsY] = find(d, "B6  Mineral veins");
    if (std::getenv("PRKOS_CAPTURE_TERRAIN_TOOLS")) {
        d.editor->draw(*d.graphics, d.camera, d.viewport(), 1);
        auto* panel = SDL_RenderReadPixels(d.graphics->drawTarget(), nullptr);
        requireThat(panel &&
                        SDL_SavePNG(panel, (d.level.parent_path() / "detail-inspector.png").string().c_str()),
                    "the inspector is readable");
        SDL_DestroySurface(panel);
        SDL_RenderPresent(d.graphics->drawTarget());
        d.editor->presented(1, false);
    }
    d.click(veinsX, veinsY);
    requireThat(!d.save().at("terrain").at("terrainDetail").at("rock").at("veins").at("enabled").get<bool>(),
                "a single checkbox edits its process");
    d.undo(1);
    const auto [strengthX, strengthY] = find(d, "Overall strength");
    const auto start = SDL_GetTicksNS();
    d.drag(strengthX, strengthY, strengthX - 40, strengthY);
    const auto released = SDL_GetTicksNS();
    const auto authored = d.save().at("terrain");
    std::printf("Terrain detail drag %.2f ms, save and settle %.2f ms\n", double(released - start) / 1e6,
                double(SDL_GetTicksNS() - released) / 1e6);
    requireThat(authored.at("terrainDetail").at("strength") < 1 &&
                    authored.at("terrainDetail").at("quality") == "balanced",
                "a gesture saves the author value and keeps the full profile");
    const auto [compareX, compareY] = find(d, "Compare original");
    d.click(compareX, compareY);
    requireThat(d.save().at("terrain") == authored, "comparison is private to the editor");
    d.click(compareX, compareY);
    d.undo(1);
    requireThat(d.save().at("terrain") == enabled, "one undo restores the entire drag");
    d.press(SDLK_Y, SDL_SCANCODE_Y);
    requireThat(d.save().at("terrain") == authored, "redo restores the final strength");
    d.undo(2);
    requireThat(d.save().at("terrain") == opened, "undo leaves no new block on a legacy level");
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
void recolourBuildings(EditorDriver& d, const std::filesystem::path& buildings) {
    const auto level = d.level.parent_path() / "rock-look-buildings.json";
    std::filesystem::copy_file(buildings, level, std::filesystem::copy_options::overwrite_existing);
    std::vector<std::uint8_t> before, recoloured, reopened;
    open(d, level, [&](EditorDriver& own) {
        own.measure();
        const auto [tabX, tabY] = own.controls.at("Terrain"); // the inspector's tab, traced after the tool
        own.click(tabX, tabY);
        own.settle();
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
    std::printf(
        "recoloured rock with buildings: %zu pixels change, %zu differ from the level opened afresh\n",
        differing(before, recoloured), differing(recoloured, reopened));
    requireThat(recoloured.size() == reopened.size() && differing(before, recoloured) > 5000,
                "the palette colours the rock");
    requireThat(differing(recoloured, reopened) < 50,
                "what has settled on the buildings has the palette's colours too");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "rock look", "rock-look.json", [&](EditorDriver& d) {
        run(d);
        recolourBuildings(d, std::filesystem::path(argv[1]).parent_path() / "set-in-rock.json");
    });
}
