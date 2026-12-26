/// @file
/// @brief The rulers and the grid of the canvas, and the movement profile their units may come from: the
/// Display tab's section.
#include "levelEditor.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"

#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
namespace {
using prkos::WorldPoint;
using prkos::profile::Measure;
constexpr ImVec4 warning{.95f, .62f, .45f, 1};

/// "JD 6.34 m   ", or nothing where the profile lacks it.
std::string shown(const prkos::profile::MovementProfile& profile, Measure measure) {
    const auto value = profile[measure];
    return value ? std::string(prkos::profile::info(measure).symbol) + " " + plain(*value, 2) + " m   "
                 : std::string();
}

/// One axis's controls. @return Whether something changed.
bool axisControls(const char* name, GridAxis& axis, const prkos::profile::MovementProfile* profile,
                  std::string& message) {
    GridAxis next = axis;
    ImGui::PushID(name);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .34f);
    const std::string traced = std::string(name) + " unit";
    if (ImGui::BeginCombo("##unit", std::string(symbolOf(axis.unit)).c_str())) {
        for (const GridUnit unit : gridUnits()) {
            const std::string why = unavailable(unit, profile);
            const std::string text = std::string(symbolOf(unit)) + "   " + std::string(labelOf(unit));
            ImGui::BeginDisabled(!why.empty());
            if (ImGui::Selectable(text.c_str(), unit == axis.unit)) {
                next.unit = unit;
            }
            traceItem((traced + " " + std::string(symbolOf(unit))).c_str());
            ImGui::EndDisabled();
            if (!why.empty()) {
                tip(why.c_str());
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem(traced.c_str());
        tip("What one unit along this axis is. Nothing in the level moves when it changes.");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Snap##axis", &next.snap);
    traceItem((std::string(name) + " snaps").c_str());
    tip("Off: the grid leaves this axis alone. Edges and ends nearby still join.");
    ImGui::SameLine();
    ImGui::Checkbox("Values", &next.labels);
    tip("Write the values along this axis.");
    const auto number = [&](const char* label, double& value, const char* hint) {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .5f);
        toolkit::inputNumber(label, value);
        traceItem((std::string(name) + " " + label).c_str());
        tip(hint);
    };
    number("Snap step", next.snapStep, "How far apart the points a drag lands on are, in this axis's unit.");
    number("Major", next.major, "Every so many units a strong line.");
    number("Minor", next.minor, "Every so many units a faint line, where the zoom leaves room for it.");
    ImGui::PopID();
    if (next == axis) {
        return false;
    }
    const std::string problem = problemOf(next, profile);
    if (!problem.empty()) {
        message = std::string(name) + ": " + problem + ".";
        return false;
    }
    axis = next;
    return true;
}
} // namespace

bool LevelEditor::loadProfile() {
    const bool read = profile.load(profileInput);
    if (read) {
        const std::string changed = settleUnits(grid, profile.get());
        message = "Movement profile read." + (changed.empty() ? "" : " " + changed + ".");
        dirtyCanvas = true;
    } else {
        message = profile.problem();
    }
    return read;
}

void LevelEditor::startWithProfile(const std::filesystem::path& path) {
    profileInput = path.string();
    if (std::filesystem::exists(path) && !profile.load(path)) {
        message = profile.problem();
    }
}

bool LevelEditor::inspectProfile() {
    bool read = false;
    ImGui::PushID("movement profile");
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputText("##path", &profileInput, ImGuiInputTextFlags_EnterReturnsTrue);
    traceItem("Profile path");
    tip("The JSON file Puppetworks exports: \"Export as default\" writes the one Foundry starts with, the "
        "Course page's Movement Analysis any other. Enter reads it.");
    if (button("Load", "Read this file, also when it is the same one again.", !profileInput.empty(),
               "Enter a path first.") ||
        enter) {
        read = loadProfile();
    }
    traceItem("Load profile");
    ImGui::SameLine();
    if (button("Browse...", "Choose the file in the system's dialog.")) {
        profilePicker.open(osWindow, "Movement profile", "json");
    }
    if (const auto chosen = profilePicker.take()) {
        profileInput = *chosen;
        read = loadProfile();
    }
    if (const std::string why = profilePicker.problem(); !why.empty()) {
        message = "No file dialog here: " + why;
    }
    if (!profile.problem().empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(warning, "%s", profile.problem().c_str());
        ImGui::PopTextWrapPos();
    }
    if (const auto* in = profile.get()) {
        ImGui::Text("%s%s\n%s%s", shown(*in, Measure::H).c_str(), shown(*in, Measure::JD).c_str(),
                    shown(*in, Measure::JH).c_str(), shown(*in, Measure::DJD).c_str());
        tip(("Read from " + profile.path().string()).c_str());
    } else {
        ImGui::TextDisabled("No profile: metres and centimetres only.");
    }
    ImGui::PopID();
    return read;
}

std::optional<WorldPoint> LevelEditor::selectedVertex() const {
    const auto& doc = session.document();
    if (tool == Tool::Terrain) {
        if (pressedPoint && doc.terrain && pressedPoint->curve < doc.terrain->curves.size()) {
            const auto& points = doc.terrain->curves[pressedPoint->curve].points;
            if (pressedPoint->index < points.size()) {
                return points[pressedPoint->index];
            }
        }
        return std::nullopt;
    }
    if (const auto* tunnel = selectedTunnel();
        tunnel && tunnelPoint && *tunnelPoint < tunnel->points.size()) {
        return tunnel->points[*tunnelPoint].at;
    }
    if (const auto* platform = selectedPlatform();
        platform && platformPoint && *platformPoint < platform->points.size()) {
        return platform->points[*platformPoint];
    }
    const auto room = std::ranges::find(doc.buildingRooms, selected, &prkos::buildings::Room::id);
    if (kind == Kind::BuildingRoom && room != doc.buildingRooms.end()) {
        const auto& b = room->bounds;
        return WorldPoint{roomPressed.x < (b.left + b.right) / 2 ? b.left : b.right,
                          roomPressed.y < (b.top + b.bottom) / 2 ? b.top : b.bottom};
    }
    return std::nullopt;
}

void LevelEditor::inspectGrid() {
    section("RULERS AND GRID");
    inspectProfile();
    bool changed = false;
    const GridPreset now = presetOf(grid);
    if (ImGui::BeginCombo("Preset", std::string(nameOf(now)).c_str())) {
        for (const GridPreset preset : gridPresets) {
            const std::string why = unavailable(preset, profile.get());
            ImGui::BeginDisabled(!why.empty());
            if (ImGui::Selectable(std::string(nameOf(preset)).c_str(), preset == now)) {
                applyPreset(grid, preset);
                changed = true;
            }
            traceItem(("Preset " + std::string(nameOf(preset))).c_str());
            ImGui::EndDisabled();
            if (!why.empty()) {
                tip(why.c_str());
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Preset");
        tip("Units and steps for a kind of work. Custom: your own, below.");
    }
    changed |= axisControls("X", grid.x, profile.get(), message);
    changed |= axisControls("Y", grid.y, profile.get(), message);
    const SnapGrid snap = canvasGrid();
    const auto step = [](const AxisGrid& axis) {
        return axis.step > 0 ? plain(axis.step) + " m" : std::string("free");
    };
    ImGui::TextWrapped("Step: %s across, %s up and down.", step(snap.x).c_str(), step(snap.y).c_str());
    const auto vertex = selectedVertex();
    if (button("Origin at vertex",
               "Count from the chosen point of a tunnel, a platform or a terrain line, or from the corner of "
               "the selected room nearest to where it was pressed. For this session only.",
               vertex.has_value(), "Press a point or a room on the canvas first.")) {
        grid.origin = *vertex;
        changed = true;
        message = "The grid counts from this vertex.";
    }
    ImGui::SameLine();
    if (button("Global origin", "Count from the world's origin again.", grid.local(),
               "The grid counts from the world's origin.")) {
        grid.origin = {};
        changed = true;
        message = "The grid counts from the world's origin.";
    }
    if (grid.local()) {
        ImGui::Text("Local origin at %s, %s m", plain(grid.origin.x, 2).c_str(),
                    plain(grid.origin.y, 2).c_str());
    }
    dirtyCanvas |= changed;
}
} // namespace foundry
