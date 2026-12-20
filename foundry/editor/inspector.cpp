#include "levelEditor.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
constexpr const char* viewHints[] = {"Paint with the registered textures and directional preview light.",
                                     "Inspect the exact filled structure and its openings.",
                                     "Identify the material covering each visible pixel.",
                                     "Inspect pigmentation without directional lighting.",
                                     "Inspect material registration using 0.1 metre cells.",
                                     "Inspect the surface normal in world coordinates.",
                                     "Inspect registered material height.",
                                     "Inspect the roughness driving specular highlights.",
                                     "Inspect the exposed brass material mask.",
                                     "Inspect tonal contrast in the lit painterly image without hue."};
// By prkos::paint::Detail.
constexpr const char* detailNames[] = {"Quarter", "Half", "Full"};
constexpr const char* detailHints[] = {
    "Paint the rock at a quarter of the screen's resolution: fastest, softest.",
    "Paint the rock at half the screen's resolution.",
    "Paint the rock as finely as the screen shows it: slowest, sharpest."};
} // namespace
void LevelEditor::inspect(prkos::Camera& camera) {
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .49f);
    ImGui::PushFont(ui.title());
    ImGui::TextUnformatted("Inspector");
    ImGui::PopFont();
    ImGui::Spacing();
    const auto& doc = session.document();
    if (ImGui::BeginTabBar("Inspector tabs", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        bool selectedTab =
            ImGui::BeginTabItem("Selection", nullptr, focusSelection ? ImGuiTabItemFlags_SetSelected : 0);
        traceItem("Selection");
        tip("Inspect and edit the selected room, tunnel or platform.");
        if (selectedTab) {
            focusSelection = false;
            if (ImGui::BeginCombo("Find owner",
                                  selected.empty() ? "Choose..." : prkos::idText(selected).c_str())) {
                auto list = [&](const auto& items, Kind ownerKind, const char* hint) {
                    for (const auto& item : items) {
                        if (option((doc.ownerName(item.id) + "###" + prkos::idText(item.id)).c_str(), hint,
                                   item.id == selected)) {
                            selected = item.id;
                            kind = ownerKind;
                            group.clear();
                            cancelGesture();
                            dirtyCanvas = true;
                        }
                    }
                };
                list(doc.buildingRooms, Kind::BuildingRoom, "Select this room of a cast building.");
                list(doc.buildingTunnels, Kind::BuildingTunnel, "Select this tunnel of the cast buildings.");
                list(doc.buildingPlatforms, Kind::BuildingPlatform,
                     "Select this platform of the cast buildings.");
                ImGui::EndCombo();
            } else {
                traceItem("Find owner");
                tip("Find and inspect an element even when it is hidden behind another.");
            }
            if (button("Focus selection", "Fit the selected object or group in the canvas.",
                       !selected.empty(), "Select an element first.")) {
                fit(camera, canvasView, true);
            }
            if (group.size() > 1) {
                section("MOVE GROUP");
                ImGui::Text("%zu elements", group.size());
                ImGui::TextWrapped("Drag any member to translate the group. Ctrl+click changes membership.");
                for (const auto& id : group) {
                    value("Owner", prkos::idText(id));
                }
                if (button("Select only current", "Leave group selection and inspect the active owner.")) {
                    group.clear();
                    dirtyCanvas = true;
                }
            } else if (kind == Kind::BuildingRoom) {
                inspectBuildingRoom(camera);
            } else if (kind == Kind::BuildingTunnel) {
                inspectBuildingTunnel(camera);
            } else if (kind == Kind::BuildingPlatform) {
                inspectBuildingPlatform(camera);
            } else {
                section("DOCUMENT");
                ImGui::Text("Rooms   %zu     Tunnels   %zu     Platforms   %zu", doc.buildingRooms.size(),
                            doc.buildingTunnels.size(), doc.buildingPlatforms.size());
                ImGui::Spacing();
                ImGui::TextWrapped("Select a room, a tunnel or a platform.");
                if (!doc.retainedFields().empty()) {
                    bool open = ImGui::CollapsingHeader("Preserved fields");
                    tip("Inspect document fields this version does not know, kept as they are when the level "
                        "is "
                        "saved.");
                    if (open) {
                        for (const auto& field : doc.retainedFields()) {
                            ImGui::TextWrapped("%s", field.c_str());
                        }
                    }
                }
            }
            // A slider let go ends its gesture: the next change is a new undo step.
            amending = amending && ImGui::IsAnyItemActive();
            ImGui::EndTabItem();
        }
        const bool terrainTab =
            ImGui::BeginTabItem("Terrain", nullptr, focusTerrain ? ImGuiTabItemFlags_SetSelected : 0);
        traceItem("Terrain");
        tip("The rock under the level: its lines, seed, shape and ground line.");
        if (terrainTab) {
            focusTerrain = false;
            inspectTerrain();
            ImGui::EndTabItem();
        }
        const bool buildingsTab =
            ImGui::BeginTabItem("Buildings", nullptr, focusBuildings ? ImGuiTabItemFlags_SetSelected : 0);
        traceItem("Buildings");
        tip("Rooms drawn with the Building tool, and how they are cast into buildings.");
        if (buildingsTab) {
            focusBuildings = false;
            inspectBuildings(camera);
            ImGui::EndTabItem();
        }
        bool display = ImGui::BeginTabItem("Display");
        traceItem("Display");
        tip("The level's view angle and sun; inspect materials, preview lights and guides.");
        if (display) {
            inspectView();
            if (!materialAvailable) {
                ImGui::TextWrapped("Material inspection requires a supported GPU.");
            }
            section("MATERIAL");
            ImGui::BeginDisabled(!materialAvailable);
            ImGui::SetNextItemWidth(-1);
            bool opened = ImGui::BeginCombo("##material", prkos::paint::viewName(appearance.view));
            if (opened) {
                for (int i = 0; i < int(prkos::paint::View::Count); ++i) {
                    auto v = static_cast<prkos::paint::View>(i);
                    if (option(prkos::paint::viewName(v), viewHints[i], appearance.view == v) &&
                        appearance.view != v) {
                        appearance.view = v;
                        dirtyCanvas = true;
                    }
                }
                ImGui::EndCombo();
            } else {
                tip(materialAvailable ? "Choose a material inspection channel. M cycles channels."
                                      : "Material channels require a supported GPU.");
            }
            section("LAMP");
            bool on = lampOn;
            if (ImGui::Checkbox("Lamp at the pointer", &on)) {
                action(SDLK_K, camera);
            }
            tip("A small light that follows the pointer in the plane characters move in, to see how the rock "
                "and the buildings answer to light. Both cast its shadows. K");
            ImGui::BeginDisabled(!lampOn);
            if (ImGui::SliderFloat("Lamp reach (m)", &lamp.reachM, .5f, 12.f, "%.1f")) {
                placeLamp();
            }
            tip("The lamp lights nothing further away; its light fades out towards here.");
            if (ImGui::SliderFloat("Lamp strength", &lamp.strength, .1f, 6.f, "%.1f")) {
                placeLamp();
            }
            tip("1 lights a surface facing the lamp from 1 m as brightly as the sun.");
            ImGui::EndDisabled();
            bool relief = appearance.relief != 0;
            if (ImGui::Checkbox("Normal and height relief", &relief)) {
                action(SDLK_H, camera);
            }
            tip(materialAvailable ? "Light the relief of buildings; off, their surfaces look smooth. H"
                                  : "Relief requires a supported GPU.");
            ImGui::EndDisabled();
            ImGui::Checkbox("Minimap", &showMinimap);
            tip("Show the whole level in a corner of the canvas. Click or drag in it to move the view "
                "there.");
            if (ImGui::Checkbox("Metric grid", &showGrid)) {
                dirtyCanvas = true;
            }
            tip("Show a metric reference grid at the current zoom.");
            ImGui::Checkbox("Snap to 0.25 m", &snapGrid);
            tip("Use a quarter-metre grid for group drags. Other drags use the toolbar's Snap control. "
                "Numeric "
                "edits retain full precision.");
            auto interval = roomGridM;
            if (toolkit::inputNumber("Room grid (m)", interval)) {
                if (std::isfinite(interval) && interval >= .025 && interval <= 100.) {
                    roomGridM = interval;
                } else {
                    message = "Enter a room grid interval between 0.025 and 100 metres.";
                }
            }
            traceItem("Room grid (m)");
            tip("Set the room grid interval in metres for this session. The edges of rooms nearby "
                "take priority.");
            if (ImGui::Checkbox("Guides", &overlays)) {
                dirtyCanvas = true;
            }
            tip("Show the outlines, openings and points of the buildings. G");
            section("DETAIL");
            for (int i = int(prkos::paint::Detail::Count) - 1; i >= 0; --i) {
                const auto detail = prkos::paint::Detail(i);
                if (ImGui::RadioButton(detailNames[i], appearance.detail == detail) &&
                    appearance.detail != detail) {
                    appearance.detail = detail;
                    dirtyCanvas = true;
                }
                tip(detailHints[i]);
                if (i > 0) {
                    ImGui::SameLine();
                }
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}
} // namespace foundry
