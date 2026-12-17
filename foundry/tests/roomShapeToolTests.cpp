// Interface test of a room's ROOM GEOMETRY section and its control points on the canvas. It drives a
// hidden Foundry window with synthetic SDL input, saves with Ctrl+S after every step and checks the
// saved level.
//
//   room_shape_tool_tests <n622-asymmetric.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"
#include "prkos/level/levelDocument.hpp"

#include <algorithm>
#include <cmath>

namespace {
using namespace foundry::testing;

const Json& envelope(const Json& level) {
    return level.at("environment").at("areas").at(0).at("roomEnvelopeV1");
}

void run(EditorDriver& d) {
    d.editor->showLegacyRooms(true); // the earlier rooms' tools are hidden by default
    d.settle();
    d.measure();
    requireThat(d.scale > 0, "the canvas reports its transform");

    // Select the room, then pull its roof curvature to the end of the slider: the room's automatic
    // shape becomes its own, with the new value.
    d.click(d.x(0), d.y(1));
    d.settle();
    d.measure();
    requireThat(d.controls.contains("Roof curvature (m)"), "the room geometry section is visible");
    const auto [sliderX, sliderY] = d.controls["Roof curvature (m)"];
    d.drag(sliderX - 100, sliderY, sliderX + 400, sliderY);
    auto saved = d.save();
    requireThat(envelope(saved).contains("shape") && envelope(saved).at("shape").at("preset") == "custom" &&
                    envelope(saved).at("shape").at("roofCurveM").get<double>() == 6.,
                "a slider sets the room's shape");

    // Drag the roof's highest control point a metre up: the shape keeps its control points.
    const auto document = prkos::LevelDocument::load(d.level);
    const auto& room = document.regions.front();
    const auto b = room.bounds;
    const auto outline = prkos::architecture::roomOutline(room, document.authored.seed, {});
    const auto points = prkos::architecture::shapePoints(
        prkos::architecture::effectiveShape(room, document.authored.seed), b, outline.roofSlabM);
    const auto crown = std::ranges::min_element(points, {}, &prkos::architecture::ShapePoint::v);
    const double x = b.left + crown->u * (b.right - b.left), y = b.top + crown->v * (b.bottom - b.top);
    d.measure();
    d.drag(d.x(x), d.y(y), d.x(x), d.y(y - 1));
    saved = d.save();
    const auto& dragged = envelope(saved).at("shape");
    requireThat(dragged.contains("points") && dragged.at("points").size() == points.size(),
                "dragging a control point keeps the shape's points");
    const auto moved = dragged.at("points").at(size_t(crown - points.begin()));
    const double pixel = 1 / d.scale / (b.bottom - b.top);
    requireThat(std::abs(moved.at("v").get<double>() - (crown->v - 1 / (b.bottom - b.top))) < 2 * pixel &&
                    std::abs(moved.at("u").get<double>() - crown->u) < 2 * pixel * (b.bottom - b.top),
                "the dragged control point follows the pointer");

    // Each change was one step: two undos restore the automatic shape.
    d.undo(2);
    saved = d.save();
    requireThat(!envelope(saved).contains("shape"), "undo restores the automatic shape");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "room shape tool", "room-shape-tool.json", run);
}
