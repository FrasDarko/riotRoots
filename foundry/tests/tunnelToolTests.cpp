// Interface test of the TUNNEL GEOMETRY, STRUCTURAL FRAME and WALL INFILL sections. It drives a hidden
// Foundry window with synthetic SDL input, selects a generated tunnel and a room on the canvas, moves
// their sliders and checks the saved level after each step.
//
//   tunnel_tool_tests <tunnels.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"

#include <string>

namespace {
using namespace foundry::testing;

// Scroll the inspector, with the wheel over `anchor`, until `label` is visible.
std::pair<float, float> reveal(EditorDriver& d, const std::string& label, const std::string& anchor) {
    d.measure();
    requireThat(d.controls.contains(anchor), "the inspector shows the selection");
    const auto [x, y] = d.controls[anchor];
    for (int i = 0; i < 30 && !d.controls.contains(label); ++i) {
        d.wheel(x, y, -2);
        d.measure();
    }
    requireThat(d.controls.contains(label), "the slider can be scrolled into view");
    return d.controls[label];
}

void run(EditorDriver& d) {
    d.editor->showLegacyRooms(true); // the earlier rooms' tools are hidden by default
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");

    // A click inside the passage between the two rooms selects the generated tunnel.
    d.click(d.x(34), d.y(23));
    d.settle();
    const auto [flareX, flareY] = reveal(d, "Entrance flare (m)", "Floor profile");

    // One drag is one change of the level, saved under the tunnel's identity.
    d.drag(flareX, flareY, flareX + 400, flareY);
    auto saved = d.save();
    requireThat(saved.contains("tunnelsV1") && saved.at("tunnelsV1").size() == 1,
                "the tunnel keeps its settings");
    const auto& [key, record] = *saved.at("tunnelsV1").items().begin();
    requireThat(key.find("east") != std::string::npos && key.find("west") != std::string::npos,
                "the settings belong to the tunnel between the rooms");
    requireThat(record.at("geometry").at("entranceFlareM").get<double>() == 3., "the slider sets the flare");
    d.undo(1);
    saved = d.save();
    requireThat(!saved.contains("tunnelsV1"), "one undo takes back the whole drag");

    // A room shows the same frame and infill sections.
    d.click(d.x(23), d.y(21));
    d.settle();
    const auto [coverX, coverY] = reveal(d, "Wall coverage", "Purpose");
    d.drag(coverX, coverY, coverX - 400, coverY);
    saved = d.save();
    const auto& envelope = saved.at("environment").at("areas").at(0).at("roomEnvelopeV1");
    requireThat(envelope.contains("infill") && envelope.at("infill").at("coverage").get<double>() == 0.,
                "the slider sets the room's wall coverage");
    d.undo(1);
    saved = d.save();
    requireThat(!saved.at("environment").at("areas").at(0).at("roomEnvelopeV1").contains("infill"),
                "one undo restores the room's infill");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "tunnel tool", "tunnel-tool.json", run);
}
