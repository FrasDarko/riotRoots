// Interface test of the Building tool's Tunnel mode: a corridor drawn point by point into a room (its
// points snapped to the grid and the room's floor, finished by a double click), a slope drawn with Shift's
// 15 degree steps, Backspace and Enter, a path cancelled with Esc, a shaft branched off the corridor, and
// with the Select tool a point dragged, a point inserted by a double click, a width handle dragged, a point
// and a tunnel deleted and the inspector's settings changed, each undone. It drives a hidden Foundry
// window with synthetic SDL input, saves with Ctrl+S after every step and checks the saved level.
//
//   building_tunnel_tool_tests <empty.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace foundry::testing;
using Points = std::vector<std::pair<double, double>>;

/// The saved tunnels' points.
std::vector<Points> tunnels(const Json& level) {
    std::vector<Points> found;
    if (level.contains("buildingsV1") && level.at("buildingsV1").contains("tunnels")) {
        for (const auto& tunnel : level.at("buildingsV1").at("tunnels")) {
            Points points;
            for (const auto& point : tunnel.at("points")) {
                points.emplace_back(point.at("x").get<double>(), point.at("y").get<double>());
            }
            found.push_back(points);
        }
    }
    return found;
}
const Json& tunnel(const Json& level, size_t index) {
    return level.at("buildingsV1").at("tunnels").at(index);
}
/// The saved level's buildings, cast as the editor casts them.
std::vector<prkos::buildings::Building> cast(EditorDriver& d) {
    const auto document = prkos::LevelDocument::load(d.level);
    return prkos::buildings::generate(document.buildingRooms, document.buildingStyle,
                                      document.buildingOpenings, {}, document.buildingTunnels);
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

void run(EditorDriver& d) {
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");
    while (d.scale < 17) { // near enough that a pixel is less than a step of a width
        d.wheel(float(d.centreX), float(d.centreY), 1);
        d.measure();
    }

    // A room, its floor at 5 m, then the Building tool's third mode.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-6.1), d.y(1.2), d.x(.2), d.y(5.1));
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.measure();
    requireThat(d.controls.contains("Tunnel") && d.controls.contains("Floor line") &&
                    d.controls.contains("Centerline"),
                "B goes on to the Tunnel mode, which offers its two lines");

    // A corridor at the height of the room's floor into it: points on the grid, the last on the room's floor.
    d.click(d.x(8.1), d.y(4.9));
    d.click(d.x(3.1), d.y(5.1));
    d.doubleClick(d.x(.05), d.y(4.95));
    auto saved = d.save();
    requireThat(tunnels(saved) == std::vector<Points>{{{8, 5}, {3, 5}, {0, 5}}},
                "a double click finishes a corridor whose points snap");
    requireThat(!tunnel(saved, 0).contains("line"), "a tunnel is drawn along its floor by default");
    const auto corridor = tunnel(saved, 0).at("id").get<std::string>();
    bool entrance = false;
    for (const auto& building : cast(d)) {
        for (const auto& cut : building.openings) {
            entrance |= prkos::idText(cut.opening.other) == corridor && !cut.opening.closed &&
                        cut.opening.wall == prkos::buildings::Wall::Right &&
                        std::abs(cut.box.bottom - 5) < 1e-9;
        }
    }
    requireThat(entrance, "the corridor enters the room through its wall with no threshold");

    // A slope: Shift keeps a 15 degree step, Backspace takes the point back, Enter finishes.
    d.click(d.x(8.1), d.y(-1.1));
    hold(d, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT, true);
    d.click(d.x(12.1), d.y(-1.6));
    hold(d, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT, false);
    d.press(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE);
    d.click(d.x(10.1), d.y(-4.9));
    d.press(SDLK_RETURN, SDL_SCANCODE_RETURN);
    saved = d.save();
    requireThat(tunnels(saved).size() == 2 && tunnels(saved)[1] == Points{{8, -1}, {10, -5}},
                "Backspace takes a point back and Enter finishes at the last one");

    // Esc drops a path being drawn.
    d.click(d.x(16), d.y(0));
    d.click(d.x(19), d.y(0));
    d.press(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
    saved = d.save();
    requireThat(tunnels(saved).size() == 2, "Esc cancels the path");

    // A click on the corridor starts a branch: a shaft up from it.
    d.click(d.x(5), d.y(5.05));
    d.doubleClick(d.x(5.05), d.y(1));
    saved = d.save();
    requireThat(tunnels(saved).size() == 3 && tunnels(saved)[2] == Points{{5, 5}, {5, 1}},
                "a branch starts on the tunnel clicked");
    size_t joined = 0;
    for (const auto& building : cast(d)) {
        joined = std::max(joined, building.tunnels.size());
    }
    requireThat(joined == 2, "the branch is cast with the corridor it leaves");

    // The Select tool: a click selects the slope, a dragged point moves on the grid.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(9), d.y(-3));
    d.drag(d.x(10), d.y(-5), d.x(11.1), d.y(-5.2));
    saved = d.save();
    requireThat(tunnels(saved)[1] == Points{{8, -1}, {11, -5}}, "a dragged point moves");

    // A double click on its line inserts a point there; its width handle widens it there.
    d.doubleClick(d.x(9.5), d.y(-3));
    saved = d.save();
    requireThat(tunnels(saved)[1] == Points{{8, -1}, {9.5, -3}, {11, -5}}, "a double click inserts a point");
    d.drag(d.x(9.5 - 1.92), d.y(-3 - 1.44), d.x(9.5 - 2.72), d.y(-3 - 2.04));
    saved = d.save();
    const auto& middle = tunnel(saved, 1).at("points").at(1);
    requireThat(middle.contains("widthM") && std::abs(middle.at("widthM").get<double>() - 3.4) < 1e-9 &&
                    tunnels(saved)[1][1] == std::pair{9.5, -3.},
                "a width handle sets the width at its point, which stays on the floor");

    // Delete removes the chosen point; undo brings it back.
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(tunnels(saved)[1] == Points{{8, -1}, {11, -5}}, "Delete removes the chosen point");
    d.undo(1);
    saved = d.save();
    requireThat(tunnels(saved)[1].size() == 3, "undo restores the point");

    // The inspector: the line and the terrain masking of the selected tunnel.
    d.click(d.x(8.75), d.y(-2));
    const auto [centreX, centreY] = reveal(d, "Centerline", "Find owner");
    d.click(centreX, centreY);
    saved = d.save();
    requireThat(tunnel(saved, 1).value("line", "") == "centre", "the inspector sets the line");
    const auto [maskX, maskY] = reveal(d, "Terrain masking", "Find owner");
    d.click(maskX, maskY);
    saved = d.save();
    requireThat(!tunnel(saved, 1).value("terrainMasking", true), "the inspector turns terrain masking off");
    const auto [orbsX, orbsY] = reveal(d, "Orbs per room##tunnel", "Find owner");
    d.click(orbsX - 60, orbsY); // (the trace gives the middle of field and label)
    SDL_Event letters{};
    letters.type = SDL_EVENT_TEXT_INPUT;
    letters.text.windowID = SDL_GetWindowID(d.window);
    letters.text.text = "6";
    d.send(letters);
    d.press(SDLK_RETURN, SDL_SCANCODE_RETURN);
    saved = d.save();
    requireThat(tunnel(saved, 1).value("inhabitants", -1) == 6, "typed, so many orbs live in the tunnel");
    bool hidden = false;
    for (const auto& building : cast(d)) {
        hidden |= building.rooms.empty() && building.tunnels.size() == 1 && !building.masksTerrain;
    }
    requireThat(hidden, "a tunnel that leaves the terrain whole is cast so");
    d.undo(3);

    // Delete removes a tunnel selected as a whole; undo brings it back.
    d.click(d.x(8.75), d.y(-2));
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(tunnels(saved).size() == 2, "Delete removes the selected tunnel");
    d.undo(1);
    saved = d.save();
    requireThat(tunnels(saved).size() == 3 && !tunnel(saved, 1).contains("line") &&
                    tunnel(saved, 1).value("terrainMasking", true),
                "undo restores the tunnel as it was");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "building tunnel tool", "building-tunnel-tool.json", run);
}
