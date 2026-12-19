// Interface test of the Building tool and the Buildings tab: rooms drawn, stacked, moved and resized on
// the canvas with snapping, selected and deleted, the casting style and the material changed with a
// slider, and a proposed passage chosen, closed, opened again and made lower. It drives a hidden Foundry
// window with synthetic SDL input, saves with Ctrl+S after every step and checks the saved level.
//
//   building_tool_tests <yard.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <tuple>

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
    const auto document = prkos::LevelDocument::load(d.level);
    return prkos::buildings::generate(document.buildingRooms, document.buildingStyle).size();
}
/// The first passage of the saved level's buildings.
std::optional<prkos::buildings::Cut> passage(EditorDriver& d) {
    const auto document = prkos::LevelDocument::load(d.level);
    for (const auto& building : prkos::buildings::generate(document.buildingRooms, document.buildingStyle,
                                                           document.buildingOpenings)) {
        for (const auto& cut : building.openings) {
            if (cut.opening.kind == prkos::buildings::OpeningKind::Passage) {
                return cut;
            }
        }
    }
    return std::nullopt;
}

void run(EditorDriver& d) {
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");
    requireThat(d.controls.contains("Building"), "the toolbar has the Building tool");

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

    // Further down, what they are cast from: a slider changes only that, also as one undo step.
    for (int i = 0; i < 12 && (!d.controls.contains("Wear") || d.controls["Wear"].second > 600); ++i) {
        d.wheel(sliderX, sliderY, -2);
        d.measure();
    }
    requireThat(d.controls.contains("Palette") && d.controls.contains("Wear"),
                "the Buildings tab shows the material");
    const auto [wearX, wearY] = d.controls["Wear"];
    d.drag(wearX - 20, wearY, wearX + 400, wearY);
    saved = d.save();
    requireThat(saved.at("buildingsV1").at("material") == Json{{"wear", 1.}} &&
                    !saved.at("buildingsV1").contains("style"),
                "a slider sets the wear of the material and nothing else");
    d.undo(1);
    saved = d.save();
    requireThat(!saved.at("buildingsV1").contains("material"), "undo restores the default material");
    // The ends of the sliders whose ranges are no whole numbers are values a level takes.
    for (int i = 0;
         i < 12 && (!d.controls.contains("Crackle coverage") || d.controls["Crackle coverage"].second > 600);
         ++i) {
        d.wheel(sliderX, sliderY, -2);
        d.measure();
    }
    for (const auto& [label, field, to, value] : {std::tuple{"Cell size (m)", "cellM", 400, 1.2},
                                                  {"Cell relief (mm)", "cellReliefM", 400, .006},
                                                  {"Crackle size (m)", "crackleM", -400, .08},
                                                  {"Crackle coverage", "crackleCoverage", 400, 1.}}) {
        requireThat(d.controls.contains(label), label);
        const auto [x, y] = d.controls[label];
        d.drag(x - 20, y, x + to, y);
        saved = d.save();
        requireThat(saved.at("buildingsV1").at("material") == Json{{field, value}}, label);
        d.undo(1);
        saved = d.save();
    }

    // The Select tool picks a room too; Delete removes it.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(-3), d.y(3));
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(rooms(saved) == std::vector<std::array<double, 4>>{{4, 10, -2, 1}},
                "Delete removes the room");

    // A room drawn beside it shares a partition with it, and a passage through it is proposed.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(15.9), d.y(.9), d.x(10.1), d.y(-1.9));
    saved = d.save();
    requireThat(rooms(saved).size() == 2 && rooms(saved)[1] == std::array<double, 4>{10, 16, -2, 1},
                "a room drawn beside another snaps to it");
    const auto proposed = passage(d);
    requireThat(proposed && proposed->proposed && !proposed->opening.closed,
                "rooms side by side get a passage");
    const auto& box = proposed->box;
    const double midX = (box.left + box.right) / 2, midY = (box.top + box.bottom) / 2;

    // A click chooses the passage; Delete closes it, and the level keeps it closed.
    d.click(d.x(midX), d.y(midY));
    d.press(SDLK_DELETE, SDL_SCANCODE_DELETE);
    saved = d.save();
    requireThat(rooms(saved).size() == 2, "Delete on an opening keeps the rooms");
    const auto& openings = saved.at("buildingsV1").at("openings");
    requireThat(openings.size() == 1 && openings[0].at("kind") == "passage" &&
                    openings[0].value("closed", false),
                "Delete closes a proposed passage");
    requireThat(passage(d)->opening.closed, "a closed passage leaves the partition whole");

    // A double click on it opens it again.
    d.doubleClick(d.x(midX), d.y(midY));
    saved = d.save();
    requireThat(!passage(d)->opening.closed && !saved.at("buildingsV1").contains("openings"),
                "a double click opens a closed passage as proposed");

    // Dragging its top down makes it lower; the top lands on a tenth of a metre.
    const double length = proposed->track.bottom - proposed->track.top;
    d.drag(d.x(midX), d.y(box.top), d.x(midX), d.y(box.top + 1.02));
    d.save();
    const auto lower = passage(d);
    requireThat(*lower->opening.at == 0 &&
                    std::abs(*lower->opening.size - std::round((length - 1.02) * 10) / 10) < 1e-9,
                "dragging an end resizes an opening");
    d.undo(1);
    d.save();
    requireThat(*passage(d)->opening.size == *proposed->opening.size, "undo restores the opening");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "building tool", "building-tool.json", run);
}
