// Interface test of the Building tool's Platform mode: a cantilever drawn out of a room's wall (its points
// snapped to the grid, finished by a double click) with its support placed, a segment too steep kept to
// the steepest allowed, Shift's steps, Backspace and Enter, a path cancelled with Esc, a ramp snapped to the
// cantilever's end, and with the Select tool an end dragged (the support following), a point inserted by
// a double click, dragged and deleted, the supports switched off in the inspector and a platform deleted,
// each undone. It drives a hidden Foundry window with synthetic SDL input, saves with Ctrl+S after every
// step and checks the saved level.
//
//   building_platform_tool_tests <empty.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <cmath>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace foundry::testing;
using Points = std::vector<std::pair<double, double>>;

/// The saved platforms' points.
std::vector<Points> platforms(const Json& level) {
    std::vector<Points> found;
    if (level.contains("buildingsV1") && level.at("buildingsV1").contains("platforms")) {
        for (const auto& platform : level.at("buildingsV1").at("platforms")) {
            Points points;
            for (const auto& point : platform.at("points")) {
                points.emplace_back(point.at("x").get<double>(), point.at("y").get<double>());
            }
            found.push_back(points);
        }
    }
    return found;
}
const Json& platform(const Json& level, size_t index) {
    return level.at("buildingsV1").at("platforms").at(index);
}
/// The saved level's buildings, cast as the editor casts them: the level has no rock.
std::vector<prkos::buildings::Building> cast(EditorDriver& d) {
    const auto document = prkos::LevelDocument::load(d.level);
    return prkos::buildings::generate(document.buildingRooms, document.buildingStyle,
                                      document.buildingOpenings, {}, document.buildingTunnels,
                                      document.buildingPlatforms);
}
/// The layouts of the supports cast under the saved platform `index`.
std::vector<prkos::buildings::SupportLayout> supports(EditorDriver& d, const Json& level, size_t index) {
    const auto id = platform(level, index).at("id").get<std::string>();
    std::vector<prkos::buildings::SupportLayout> found;
    for (const auto& building : cast(d)) {
        for (const auto& support : building.supports) {
            if (prkos::idText(support.platform) == id) {
                found.push_back(support.layout);
            }
        }
    }
    return found;
}
// Scroll the inspector, with the wheel over `anchor`, until `label` is visible.
std::pair<float, float> reveal(EditorDriver& d, const std::string& label, const std::string& anchor) {
    d.measure();
    requireThat(d.controls.contains(anchor), "the inspector shows the selection");
    const auto [x, y] = d.controls[anchor];
    for (int i = 0; i < 30 && !d.controls.contains(label); ++i) {
        d.wheel(x, y, -2);
        d.measure();
    }
    requireThat(d.controls.contains(label), "the control can be scrolled into view");
    return d.controls[label];
}
void hold(EditorDriver& d, SDL_Keycode code, SDL_Scancode scancode, SDL_Keymod mod, bool down) {
    d.key(code, scancode, down, down ? mod : SDL_KMOD_NONE);
}
bool near(const Points& a, const Points& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t k = 0; k < a.size(); ++k) {
        if (std::abs(a[k].first - b[k].first) > 1e-9 || std::abs(a[k].second - b[k].second) > 1e-9) {
            return false;
        }
    }
    return true;
}

void run(EditorDriver& d) {
    using prkos::buildings::SupportLayout;
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");

    // A tall room, its floor at 5 m, then the Building tool's fourth mode.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-6.1), d.y(-1.1), d.x(.2), d.y(5.1));
    for (int k = 0; k < 3; ++k) {
        d.press(SDLK_B, SDL_SCANCODE_B);
    }
    d.measure();
    requireThat(d.controls.contains("Platform"), "B goes on to the Platform mode");

    // A cantilever out of the room's right wall, halfway up: points on the grid.
    d.click(d.x(.1), d.y(2.1));
    d.doubleClick(d.x(6.05), d.y(1.95));
    auto saved = d.save();
    requireThat(platforms(saved) == std::vector<Points>{{{0, 2}, {6, 2}}},
                "a double click finishes a platform whose points snap");
    requireThat(supports(d, saved, 0) == std::vector{SupportLayout::Cantilever},
                "out of a wall it is a cantilever, its support placed");

    // Shift steps; Backspace takes the point back; a point too steep is kept at the steepest allowed.
    d.click(d.x(10.1), d.y(-.9));
    hold(d, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT, true);
    d.click(d.x(14.1), d.y(-2.1));
    hold(d, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT, false);
    d.press(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE);
    d.click(d.x(10.6), d.y(-6.1));
    d.press(SDLK_RETURN, SDL_SCANCODE_RETURN);
    saved = d.save();
    const double steepest = std::tan(prkos::buildings::platformSlopeDeg * std::numbers::pi / 180);
    requireThat(platforms(saved).size() == 2 &&
                    near(platforms(saved)[1], {{10, -1}, {10.5, -1 - .5 * steepest}}),
                "Backspace takes a point back, Enter finishes, and no segment is steeper than allowed");

    // Esc drops a path being drawn.
    d.click(d.x(16), d.y(0));
    d.click(d.x(19), d.y(0));
    d.press(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
    saved = d.save();
    requireThat(platforms(saved).size() == 2, "Esc cancels the path");

    // A ramp from the cantilever's end: it snaps there and is cast with it.
    d.click(d.x(6.06), d.y(2.05));
    d.doubleClick(d.x(9.05), d.y(.45));
    saved = d.save();
    requireThat(platforms(saved).size() == 3 && platforms(saved)[2] == Points{{6, 2}, {9, .5}},
                "a ramp starts on the end of a platform");
    size_t joined = 0;
    for (const auto& building : cast(d)) {
        joined = std::max(joined, building.platforms.size());
    }
    requireThat(joined == 2, "the ramp is cast with the platform it leaves");
    d.undo(1);

    // The Select tool: a click selects the cantilever; its end dragged, the support follows.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(3), d.y(2));
    d.drag(d.x(6), d.y(2), d.x(8.1), d.y(2.1));
    saved = d.save();
    requireThat(platforms(saved).size() == 2 && platforms(saved)[0] == Points{{0, 2}, {8, 2}},
                "a dragged end moves");
    requireThat(supports(d, saved, 0) == std::vector{SupportLayout::Cantilever}, "and the support follows");

    // A double click on its top inserts a point there; dragged, it bends the slab; Delete removes it.
    d.doubleClick(d.x(4), d.y(2));
    saved = d.save();
    requireThat(platforms(saved)[0] == Points{{0, 2}, {4, 2}, {8, 2}}, "a double click inserts a point");
    d.drag(d.x(4), d.y(2), d.x(4.1), d.y(1.1));
    saved = d.save();
    requireThat(platforms(saved)[0] == Points{{0, 2}, {4, 1}, {8, 2}}, "a dragged point bends the top");
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(platforms(saved)[0] == Points{{0, 2}, {8, 2}}, "Delete removes the chosen point");
    d.undo(1);
    saved = d.save();
    requireThat(platforms(saved)[0].size() == 3, "undo restores the point");

    // The inspector switches its supports off: the slab stays, its support goes.
    d.click(d.x(6), d.y(1.5));
    const auto [noneX, noneY] = reveal(d, "No supports", "Find owner");
    d.click(noneX, noneY);
    saved = d.save();
    requireThat(platform(saved, 0).value("supports", "") == "none" && supports(d, saved, 0).empty(),
                "the inspector switches the supports off");
    d.undo(1);

    // Delete removes a platform selected as a whole; undo brings it back.
    d.click(d.x(6), d.y(1.5));
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(platforms(saved).size() == 1, "Delete removes the selected platform");
    d.undo(1);
    saved = d.save();
    requireThat(platforms(saved).size() == 2 && !platform(saved, 0).contains("supports") &&
                    supports(d, saved, 0) == std::vector{SupportLayout::Cantilever},
                "undo restores the platform as it was");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "building platform tool", "building-platform-tool.json", run);
}
