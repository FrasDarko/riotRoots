// Interface test of a level with rooms of the earlier generator (LevelDocument::regions): Foundry neither
// shows nor offers them, and saving leaves their records as they were. It drives a hidden Foundry window with
// synthetic SDL input.
//
//   earlier_rooms_tests <tunnels.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"

namespace {
using namespace foundry::testing;

void run(EditorDriver& d) {
    const Json opened = [&] {
        std::ifstream in(d.level);
        return Json::parse(in);
    }();
    requireThat(opened.at("environment").at("areas").size() == 2, "the level has rooms of the earlier kind");
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");
    requireThat(!d.controls.contains("Region") && !d.controls.contains("Skins"),
                "there is no tool or tab for the earlier rooms");

    // Neither the room to the left nor the passage dug from it is there to be clicked.
    d.press(SDLK_V, SDL_SCANCODE_V);
    for (const auto& [x, y] : {std::pair{23., 21.}, {34., 23.}}) {
        d.click(d.x(x), d.y(y));
        d.settle();
        d.measure();
        requireThat(!d.controls.contains("Purpose") && !d.controls.contains("Floor profile"),
                    "a click where an earlier room was selects nothing of it");
    }

    // Where one stands, a room of a cast building can be drawn; the earlier ones stay in the file.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(20.1), d.y(12.2), d.x(26), d.y(16.1));
    auto saved = d.save();
    requireThat(saved.contains("buildingsV1") && saved.at("buildingsV1").at("rooms").size() == 1,
                "a room is drawn");
    requireThat(saved.at("environment") == opened.at("environment"), "saving keeps the earlier rooms");
    d.undo(1);
    saved = d.save();
    requireThat(!saved.contains("buildingsV1") && saved.at("environment") == opened.at("environment"),
                "and so does undo");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "earlier rooms", "earlier-rooms.json", run);
}
