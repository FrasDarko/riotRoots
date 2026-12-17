/// @file
/// @brief Editing a room's shape: the ROOM GEOMETRY section of the inspector and the control points
/// on the canvas. Both preview the outline while they move and change the room once, on release.
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
using prkos::architecture::Region;
using prkos::architecture::RoomShape;
struct Preset {
    const char* key;
    const char* label;
    const char* hint;
};
constexpr Preset presets[] = {
    {"auto", "Automatic", "Let the room's purpose choose the shape; the level seed varies it."},
    {"rectangular", "Rectangular", "Upright walls and a level roof around the space."},
    {"trapezoid", "Trapezoid", "Walls that stand wider at their feet."},
    {"asymmetric", "Asymmetric", "A pitched roof, one head higher than the other."},
    {"vaulted", "Curved roof", "A roof that rises to a crown over the middle."},
    {"leaning", "Slanted walls", "Both walls lean the same way."},
    {"irregular", "Irregular polygon", "A seeded outline of control points."},
    {"composite", "Mixed", "Control points mixing curves and sharp corners."},
    {"custom", "Custom", "Keep the current shape and edit its values or points freely."},
};
const Region* findRoom(const prkos::LevelDocument& doc, const prkos::organic::Id& id) {
    const auto it = std::ranges::find(doc.regions, id, &Region::id);
    return it == doc.regions.end() || !it->envelope ? nullptr : &*it;
}
} // namespace

void LevelEditor::inspectShape(Region& next) {
    section("ROOM GEOMETRY");
    const auto seed = session.document().authored.seed;
    auto& design = next.envelope->shape;
    if (shapePreview && shapeOwner != next.id) {
        shapePreview.reset();
        shapeHandle.reset();
    }
    const auto effective = prkos::architecture::effectiveShape(next, seed);
    const auto chosen = std::ranges::find(presets, design.preset, &Preset::key);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.f);
    if (ImGui::BeginCombo("Preset", chosen == std::end(presets) ? design.preset.c_str() : chosen->label,
                          ImGuiComboFlags_HeightLarge)) {
        for (const auto& preset : presets) {
            if (option(preset.label, preset.hint, design.preset == preset.key) &&
                design.preset != preset.key) {
                const double floorRise = design.floorRiseM, floorBow = design.floorBowM;
                if (std::string_view(preset.key) == "custom") {
                    design = effective;
                    design.preset = "custom";
                } else {
                    design = prkos::architecture::presetShape(preset.key, next, seed);
                }
                design.floorRiseM = floorRise;
                design.floorBowM = floorBow;
                shapePreview.reset();
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Preset");
        tip("Choose a starting shape. Every preset is a set of the values below.");
    }
    // Sliders show the room's actual values, an automatic room's included; moving one makes the
    // shape the room's own.
    auto shape = shapePreview.value_or(design.preset == "auto" ? effective : design);
    bool released = false;
    auto slider = [&](const char* label, double RoomShape::* field, float low, float high, const char* hint) {
        auto amount = static_cast<float>(shape.*field);
        if (ImGui::SliderFloat(label, &amount, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
            shape.*field = std::round(double(amount) * 100.) / 100.;
            if (shape.preset == "auto") {
                shape.preset = "custom";
            }
            shapePreview = shape;
            shapeOwner = next.id;
            dirtyCanvas = true;
        }
        traceItem(label);
        tip(hint);
        released |= ImGui::IsItemDeactivatedAfterEdit();
    };
    const bool pointed = !shape.points.empty();
    ImGui::BeginDisabled(pointed);
    slider("Left wall lean (m)", &RoomShape::leftLeanM, -4.f, 4.f,
           "How far the wall's head stands out past its foot. Negative leans it in at the top, its foot "
           "standing out instead: the space stays clear.");
    slider("Right wall lean (m)", &RoomShape::rightLeanM, -4.f, 4.f,
           "How far the wall's head stands out past its foot. Negative leans it in at the top.");
    slider("Left wall bow (m)", &RoomShape::leftBowM, -2.f, 2.f,
           "How far the wall's middle bows in towards the space; negative bows it out.");
    slider("Right wall bow (m)", &RoomShape::rightBowM, -2.f, 2.f,
           "How far the wall's middle bows in towards the space; negative bows it out.");
    slider("Roof height (m)", &RoomShape::roofRiseM, 0.f, 6.f,
           "Headroom between the space and the underside of the roof at its lower end.");
    slider("Roof curvature (m)", &RoomShape::roofCurveM, -1.f, 6.f,
           "How far the roof's crown rises over the line between the wall heads.");
    slider("Roof asymmetry", &RoomShape::roofAsymmetry, -1.f, 1.f,
           "Lift one wall head over the other: -1 the left, 1 the right. Moves the crown with it.");
    ImGui::EndDisabled();
    if (pointed) {
        ImGui::TextWrapped("Control points replace the values above. Drag them on the canvas.");
        if (button("Use values instead", "Drop the control points and shape the room by its values again.")) {
            shape.points.clear();
            design = shape;
            shapePreview.reset();
        }
    }
    slider("Corner radius (m)", &RoomShape::cornerRadiusM, 0.f, 4.f,
           "Round the outline's corners above the floor, as far as they can without entering the space.");
    slider("Floor rise (m)", &RoomShape::floorRiseM, -2.f, 2.f,
           "Give the floor its own walking line: its right end raised by this much. Zero keeps it flat.");
    slider("Floor bow (m)", &RoomShape::floorBowM, -2.f, 2.f,
           "Raise the middle of the floor's walking line by this much. Zero keeps it flat.");
    if (released && shapePreview) {
        design = *shapePreview;
        shapePreview.reset();
        dirtyCanvas = true;
    }
    if (const auto overlay = shapeOverlay()) {
        ImGui::Text("Control points   %zu", overlay->handles.size());
        tip("Drag a point on the canvas to reshape the room. Round points curve the outline, square ones "
            "turn a corner.");
    }
    if (button("Restore automatic shape", "Let the room's purpose and the level seed shape it again.",
               design != RoomShape{}, "The shape is already automatic.")) {
        design = {};
        shapePreview.reset();
    }
}

std::optional<LevelEditor::ShapeOverlay> LevelEditor::shapeOverlay() const {
    if (kind != Kind::Region || !inspector || !fieldSelection.empty()) {
        return {};
    }
    const auto& doc = session.document();
    const auto* found = findRoom(doc, selected);
    if (!found) {
        return {};
    }
    auto room = *found;
    if (shapePreview && shapeOwner == room.id) {
        room.envelope->shape = *shapePreview;
    }
    const auto seed = doc.authored.seed;
    ShapeOverlay overlay;
    overlay.outline = prkos::architecture::roomOutline(room, seed, {});
    const auto b = room.bounds;
    const double width = b.right - b.left, height = b.bottom - b.top;
    const auto shape = prkos::architecture::effectiveShape(room, seed);
    for (const auto& p : prkos::architecture::shapePoints(shape, b, overlay.outline.roofSlabM)) {
        overlay.handles.push_back({b.left + p.u * width, b.top + p.v * height});
        overlay.smooth.push_back(p.smooth);
    }
    return overlay;
}

bool LevelEditor::grabShapeHandle(prkos::WorldPoint point, double reach) {
    const auto overlay = shapeOverlay();
    if (!overlay) {
        return false;
    }
    const auto& doc = session.document();
    const auto& room = *findRoom(doc, selected);
    const auto b = room.bounds;
    // A point on a corner of the space is the corner's: dragging there resizes the room.
    auto corner = [&](prkos::WorldPoint p) {
        return (std::abs(p.x - b.left) < 1e-3 || std::abs(p.x - b.right) < 1e-3) &&
               (std::abs(p.y - b.top) < 1e-3 || std::abs(p.y - b.bottom) < 1e-3);
    };
    std::optional<size_t> nearest;
    double best = reach;
    for (size_t i = 0; i < overlay->handles.size(); ++i) {
        const auto p = overlay->handles[i];
        const double d = std::hypot(point.x - p.x, point.y - p.y);
        if (d <= best && !corner(p)) {
            best = d;
            nearest = i;
        }
    }
    if (!nearest) {
        return false;
    }
    auto shape = shapePreview && shapeOwner == room.id
                     ? *shapePreview
                     : prkos::architecture::effectiveShape(room, doc.authored.seed);
    if (shape.points.empty()) {
        shape.points = prkos::architecture::shapePoints(shape, b, overlay->outline.roofSlabM);
    }
    shape.preset = "custom";
    shapePreview = shape;
    shapeOwner = room.id;
    shapeHandle = nearest;
    origin = point;
    dragging = true;
    dirtyCanvas = true;
    return true;
}
} // namespace foundry
