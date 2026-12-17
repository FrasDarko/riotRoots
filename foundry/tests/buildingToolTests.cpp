// Interface test of the Building tool and the Buildings tab: rooms drawn, stacked, moved and resized on
// the canvas with snapping, selected and deleted, and the casting style changed with a slider. It drives
// a hidden Foundry window with synthetic SDL input, saves with Ctrl+S after every step and checks the
// saved level.
//
//   building_tool_tests <yard.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "riot/procgen/buildings/buildings.hpp"

#include <array>

namespace {
using namespace foundry::testing;

/// The saved rooms' rectangles, as left, right, top, bottom.
std::vector<std::array<double, 4>> rooms(const Json& level) {
    std::vector<std::array<double, 4>> found;
    if (level.contains("buildingsV1")) {
        for (const auto& room : level.at("buildingsV1").at("rooms")) {
            found.push_back({room.at("left").get<double>(), room.at("right").get<double>(),
                             room.at("top").get<double>(), room.at("bottom").get<double>()});
        }
    }
    return found;
}
size_t buildings(EditorDriver& d) {
    const auto document = riot::LevelDocument::load(d.level);
    return riot::buildings::generate(document.buildingRooms, document.buildingStyle).size();
}

void run(EditorDriver& d) {
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");
    requireThat(d.controls.contains("Building") && !d.controls.contains("Region"),
                "the Building tool replaces the earlier rooms' Region tool");

    // Draw a room on the yard's bed: its corners snap to the 0.5 m grid, its floor to the bed at 5 m.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-6.1), d.y(1.2), d.x(.2), d.y(5.3));
    auto saved = d.save();
    requireThat(rooms(saved) == std::vector<std::array<double, 4>>{{-6, 0, 1, 5}}, "a drawn room snaps");

    // A room drawn on top of it snaps to its edges and is cast with it as one building.
    d.drag(d.x(-6.1), d.y(-2.2), d.x(.1), d.y(1.1));
    saved = d.save();
    requireThat(rooms(saved).size() == 2 && rooms(saved)[1] == std::array<double, 4>{-6, 0, -2, 1},
                "a stacked room snaps to the room below");
    requireThat(buildings(d) == 1, "stacked rooms are one building");

    // Dragging the upper room's interior moves it; away from the lower one it is a building of its own.
    d.drag(d.x(-3), d.y(-.5), d.x(7.2), d.y(-.5));
    saved = d.save();
    requireThat(rooms(saved)[1] == std::array<double, 4>{4, 10, -2, 1}, "a dragged room moves on the grid");
    requireThat(buildings(d) == 2, "a room moved apart is a building of its own");

    // Dragging the lower room's right edge resizes it under the upper one: one building again.
    d.drag(d.x(0), d.y(3), d.x(6.1), d.y(3));
    saved = d.save();
    requireThat(rooms(saved)[0] == std::array<double, 4>{-6, 6, 1, 5}, "a dragged edge resizes the room");
    requireThat(buildings(d) == 1, "a room resized under another joins it");
    d.undo(1);
    saved = d.save();
    requireThat(rooms(saved)[0] == std::array<double, 4>{-6, 0, 1, 5}, "undo restores the size");

    // The Buildings tab: a slider changes how every building is cast, as one undo step.
    d.measure();
    requireThat(d.controls.contains("Wall (m)"), "the Buildings tab shows the casting style");
    const auto [sliderX, sliderY] = d.controls["Wall (m)"];
    d.drag(sliderX - 20, sliderY, sliderX + 400, sliderY); // the trace gives the middle of slider and label
    saved = d.save();
    requireThat(saved.at("buildingsV1").contains("style") &&
                    saved.at("buildingsV1").at("style").at("wallM").get<double>() == 2.,
                "a slider sets the wall thickness");
    d.undo(1);
    saved = d.save();
    requireThat(!saved.at("buildingsV1").contains("style"), "undo restores the default style");

    // The Select tool picks a room too; Delete removes it.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(-3), d.y(3));
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(rooms(saved) == std::vector<std::array<double, 4>>{{4, 10, -2, 1}},
                "Delete removes the room");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "building tool", "building-tool.json", run);
}
