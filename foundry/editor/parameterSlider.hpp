/// @file
/// @brief The slider of one generator parameter, as the sections of the inspector's Terrain tab show them.
/// @details The control (prkos::TerrainControl or prkos::LookControl) gives the label, the range and the
/// step. Call it inside an active ImGui window on the editor thread.
///
/// @code
///   for (const auto& control : prkos::terrainControls) {
///       if (const auto value = parameterSlider(control, brief.parameter(control.name), "shape id")) {
///           brief.setParameter(control.name, *value);   // the slider moved
///       }
///   }
/// @endcode
#pragma once
#include "editing/terrainLook.hpp"
#include "ui/workspaceControls.hpp"

#include <cmath>
#include <imgui.h>
#include <optional>
#include <string>

namespace foundry {
/// @param id Names the slider for tests (traceItem) and must be unique in the window.
/// @param suffix Follows the value on the slider.
/// @param room Width left free to the right of the slider, pixels.
/// @return The value, on the control's step, while the slider moves.
template <class Control>
std::optional<double> parameterSlider(const Control& control, double current, const std::string& id,
                                      const char* suffix = "", float room = 0) {
    const std::string name = "##" + id, label(control.label);
    float value = float(current);
    bool changed;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - room);
    if (control.step >= 1) {
        int number = int(std::lround(value));
        changed = ImGui::SliderInt(name.c_str(), &number, int(control.minimum), int(control.maximum),
                                   (label + ": %d" + suffix).c_str());
        value = float(number);
    } else {
        changed = ImGui::SliderFloat(name.c_str(), &value, float(control.minimum), float(control.maximum),
                                     (label + ": %.2f" + suffix).c_str());
    }
    traceItem(id.c_str());
    return changed ? std::optional(snapToControl(control, value)) : std::nullopt;
}
} // namespace foundry
