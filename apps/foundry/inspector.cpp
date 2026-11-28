#include "levelEditor.hpp"
#include "workspaceControls.hpp"
#include <algorithm>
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
                                     "Inspect the exposed brass material mask."};
constexpr const char* lightNames[] = {"Upper left", "Upper right", "Grazing left"};
constexpr const char* lightHints[] = {
    "Light the Lit view from above and to the left. L cycles lights.",
    "Light the Lit view from above and to the right. L cycles lights.",
    "Light relief and profile steps at a shallow angle in the Lit view. L cycles lights."};
} // namespace
void LevelEditor::inspect(riot::Camera& camera) {
    ImGui::PushFont(ui.title());
    ImGui::TextUnformatted("Inspector");
    ImGui::PopFont();
    ImGui::Spacing();
    bool remove = false;
    std::optional<riot::organic::Id> clearCorrection;
    std::function<void()> apply;
    const auto& doc = session.document();
    const auto idMatches = [&](const auto& item) { return item.id == selected; };
    const auto surface = std::find_if(doc.authored.paths.begin(), doc.authored.paths.end(), idMatches);
    const auto mount = std::find_if(doc.authored.anchors.begin(), doc.authored.anchors.end(), idMatches);
    const auto space =
        std::find_if(doc.authored.reservations.begin(), doc.authored.reservations.end(), idMatches);
    const bool hasSelection = surface != doc.authored.paths.end() || mount != doc.authored.anchors.end() ||
                              space != doc.authored.reservations.end();
    if (ImGui::BeginTabBar("Inspector tabs")) {
        bool selectedTab =
            ImGui::BeginTabItem("Selection", nullptr, focusSelection ? ImGuiTabItemFlags_SetSelected : 0);
        tip("Inspect authored dimensions, structural decisions and unresolved elements.");
        if (selectedTab) {
            const auto region = std::find_if(doc.regions.begin(), doc.regions.end(), idMatches);
            if (group.size() > 1) {
                section("MOVE GROUP");
                ImGui::Text("%zu authored owners", group.size());
                ImGui::TextWrapped("Drag any member to translate the group. Ctrl+click changes membership.");
                for (const auto& id : group) {
                    value("Owner", riot::idText(id));
                }
                if (button("Select only current", "Leave group selection and inspect the active owner.")) {
                    group.clear();
                    dirtyCanvas = true;
                }
            } else if (region == doc.regions.end()) {
                if (hasSelection) {
                    section(surface != doc.authored.paths.end()   ? "GAMEPLAY SURFACE"
                            : mount != doc.authored.anchors.end() ? "STRUCTURAL MOUNT"
                                                                  : "SPATIAL RESERVATION");
                    value("ID", riot::idText(selected));
                    if (surface != doc.authored.paths.end()) {
                        const auto& a = surface->points.front();
                        const auto& b = surface->points.back();
                        ImGui::Text("Horizontal span   %.2f m", b.x - a.x);
                        ImGui::Text("Start   %.2f, %.2f m", a.x, a.y);
                        ImGui::Text("End     %.2f, %.2f m", b.x, b.y);
                        ImGui::Text("Vertices   %zu", surface->points.size());
                        const auto setting = doc.settings.find(selected);
                        auto settings =
                            setting != doc.settings.end() ? setting->second : riot::SurfaceSettings{};
                        bool changed = ImGui::Checkbox("Rear plane", &settings.rear);
                        tip("Group this route with structural paths in the rear plane. Front routes can "
                            "support occupied spaces.");
                        float radius = static_cast<float>(settings.roundingM);
                        const bool enteredRadius = ImGui::InputFloat("Rounding (m)", &radius, 0, 0, "%.3f",
                                                                     ImGuiInputTextFlags_EnterReturnsTrue);
                        tip("Enter a corner rounding radius in metres, from 0 to 6. Press Enter to commit.");
                        if (enteredRadius) {
                            settings.roundingM = radius;
                            changed = true;
                        }
                        value("Local variant",
                              settings.variant ? std::to_string(*settings.variant) : "Automatic");
                        if (button("Regenerate structure",
                                   "Change the local variant for this connected structural assembly.",
                                   doc.canVarySurface(selected),
                                   "An unsupported structural override is preserved for this route.")) {
                            settings.variant = settings.variant.value_or(0) + 1;
                            changed = true;
                        }
                        if (button("Automatic variant", "Restore the automatic structural seed derivation.",
                                   settings.variant.has_value() || settings.seed.has_value(),
                                   "Already automatic.")) {
                            settings.seed.reset();
                            settings.variant.reset();
                            changed = true;
                        }
                        if (ImGui::BeginCombo("Bearing",
                                              settings.requiredAnchor.empty()
                                                  ? "Automatic"
                                                  : riot::idText(settings.requiredAnchor).c_str())) {
                            if (option("Automatic",
                                       "Accept the bearing chain chosen by the structural generator.")) {
                                settings.requiredAnchor.clear();
                                changed = true;
                            }
                            for (const auto& [key, island] : session.islands().assemblies()) {
                                for (const auto& decision : island.world->decisions) {
                                    if (decision.pathId != selected) {
                                        continue;
                                    }
                                    for (const auto& root : decision.anchors) {
                                        if (option(riot::idText(root).c_str(),
                                                   "Require this physical support. If it disappears, "
                                                   "preserve the request and diagnose the rejected route.")) {
                                            settings.requiredAnchor = root;
                                            changed = true;
                                        }
                                    }
                                }
                            }
                            ImGui::EndCombo();
                        } else {
                            tip("Pin one of the actual bearings recorded for this route.");
                        }
                        if (changed) {
                            apply = [&, settings] { session.configureSurface(selected, settings); };
                        }
                        if (selectedVertex && *selectedVertex < surface->points.size()) {
                            auto index = *selectedVertex;
                            ImGui::Text("Vertex %zu of %zu", index + 1, surface->points.size());
                            const size_t right = std::min(index + 1, surface->points.size() - 1);
                            const auto leftPoint = surface->points[right - 1],
                                       rightPoint = surface->points[right];
                            if (button("Insert midpoint",
                                       "Split the adjacent segment at its metric midpoint.",
                                       rightPoint.x - leftPoint.x >= 2 * riot::minimumPointSpacingM,
                                       "The span is shorter than two minimum vertex steps.")) {
                                apply = [&, right, leftPoint, rightPoint] {
                                    session.editVertex(selected, right,
                                                       riot::WorldPoint{(leftPoint.x + rightPoint.x) / 2,
                                                                        (leftPoint.y + rightPoint.y) / 2});
                                    selectedVertex = right;
                                };
                            }
                            if (button("Remove vertex", "Remove this vertex and join its neighbours.",
                                       surface->points.size() > 2,
                                       "A gameplay surface needs two vertices.")) {
                                apply = [&, index] {
                                    session.editVertex(selected, index, std::nullopt);
                                    selectedVertex.reset();
                                };
                            }
                        }
                    } else if (mount != doc.authored.anchors.end()) {
                        ImGui::Text("Position   %.2f, %.2f m", mount->position.x, mount->position.y);
                    } else {
                        const auto layer = doc.reservationLayers.find(selected);
                        if (ImGui::BeginCombo("Layer", layer == doc.reservationLayers.end()
                                                           ? "gameplay"
                                                           : layer->second.c_str())) {
                            for (const auto* name : {"gameplay", "background-architecture", "foreground"}) {
                                if (option(name, name[0] == 'g' ? "Protect gameplay clearance."
                                                 : name[0] == 'b'
                                                     ? "Exclude overlapping architectural roof spans."
                                                     : "Preserve foreground reservation intent.")) {
                                    apply = [&, name] { session.setReservationLayer(selected, name); };
                                }
                            }
                            ImGui::EndCombo();
                        } else {
                            tip("Choose which depth layer this reservation protects.");
                        }
                        const auto b = space->bounds;
                        ImGui::Text("Origin   %.2f, %.2f m", b.left, b.top);
                        ImGui::Text("Size   %.2f x %.2f m", b.right - b.left, b.bottom - b.top);
                    }
                    if (button("Remove", "Delete this authored element. Undo restores it. Delete")) {
                        remove = true;
                    }
                    if (surface != doc.authored.paths.end()) {
                        if (ImGui::Checkbox("Why?", &why)) {
                            dirtyCanvas = true;
                        }
                        tip("Show the selected surface's planner decision, physical bearings and support "
                            "graph. "
                            "With guides enabled, the graph is drawn on the canvas. W");
                        if (why) {
                            bool found = false;
                            for (const auto& [key, island] : session.islands().assemblies()) {
                                for (const auto& d : island.world->decisions) {
                                    if (d.pathId != selected) {
                                        continue;
                                    }
                                    found = true;
                                    ImGui::TextWrapped("%s", d.rejection.empty()
                                                                 ? "Built on a verified support chain."
                                                                 : reasonText(d.rejection));
                                    if (!d.rejection.empty()) {
                                        value("Reason", d.rejection);
                                    }
                                    ImGui::Text("Deck bearings   %d", d.contacts);
                                    ImGui::Text("Arches   %d      Branches   %d", d.arches, d.branches);
                                    for (const auto& id : d.anchors) {
                                        value("Mount", riot::idText(id));
                                    }
                                    value("Assembly", riot::idText(key));
                                }
                            }
                            for (const auto& d : session.islands().openRoutes()) {
                                if (d.owner == selected) {
                                    ImGui::TextWrapped("%s", riot::architecture::explanation(d.reason));
                                }
                            }
                            if (!found) {
                                ImGui::TextWrapped("No planner decision is available for this surface.");
                            }
                        }
                    }
                } else {
                    section("DOCUMENT");
                    ImGui::Text("Surfaces   %zu     Mounts   %zu", doc.authored.paths.size(),
                                doc.authored.anchors.size());
                    ImGui::Text("Reservations   %zu", doc.authored.reservations.size());
                    ImGui::Spacing();
                    ImGui::TextWrapped("Select a surface, mount, reservation edge or functional space. "
                                       "Shift+click cycles overlapping spaces.");
                }
                section("CONSTRUCTION");
                size_t rejected = 0, built = 0;
                bool mountInUse = false;
                for (const auto& [key, island] : session.islands().assemblies()) {
                    built += island.world->built.size();
                    for (const auto& d : island.world->decisions) {
                        if (mount != doc.authored.anchors.end() && d.rejection.empty() &&
                            std::find(d.anchors.begin(), d.anchors.end(), selected) != d.anchors.end()) {
                            value("Supports", riot::idText(d.pathId));
                            mountInUse = true;
                        }
                        if (!d.rejection.empty()) {
                            ++rejected;
                            ImGui::PushID(riot::idText(d.pathId).c_str());
                            if (option(riot::idText(d.pathId).c_str(),
                                       "Select the unresolved surface and inspect its actual rejection.")) {
                                cancelGesture();
                                selected = d.pathId;
                                kind = Kind::Surface;
                                why = true;
                                dirtyCanvas = true;
                            }
                            ImGui::TextWrapped("%s", reasonText(d.rejection));
                            ImGui::PopID();
                        }
                    }
                }
                if (mount != doc.authored.anchors.end() && !mountInUse) {
                    ImGui::TextWrapped("No deck currently uses this mount.");
                }
                ImGui::Text("%zu built   /   %zu unresolved", built, rejected);
                ImGui::Text("Seed   %u", doc.authored.seed);
                ImGui::SameLine();
                if (button("Change",
                           "Set the global unsigned 32-bit seed and regenerate affected geometry. S")) {
                    action(SDLK_S, camera);
                }
                if (!doc.fieldCorrections.empty() || !doc.fieldChoices.empty()) {
                    bool show = ImGui::CollapsingHeader("Saved field corrections");
                    tip("Inspect persistent local field choices, including corrections whose original field "
                        "is absent.");
                    if (show) {
                        auto records = doc.fieldCorrections;
                        for (const auto& [id, choice] : doc.fieldChoices) {
                            records[id] = choice.suppressOpening       ? "solid"
                                          : !choice.lockedRole.empty() ? choice.lockedRole
                                                                       : records[id];
                        }
                        for (const auto& [id, role] : records) {
                            ImGui::PushID(riot::idText(id).c_str());
                            value("Field", riot::idText(id));
                            value("Requested", role.empty() ? "Opening variation" : role);
                            const auto local = doc.fieldChoices.find(id);
                            if (local != doc.fieldChoices.end()) {
                                if (local->second.suppressOpening) {
                                    value("Mode", "Suppressed opening");
                                }
                                if (!local->second.lockedRole.empty()) {
                                    value("Mode", "Locked role");
                                }
                                if (local->second.variation) {
                                    value("Opening seed", std::to_string(*local->second.variation));
                                }
                            }
                            bool applied = false;
                            const char* reason =
                                "The original room, roof section or bounding axes no longer form this field.";
                            for (const auto& [key, site] : session.islands().architectureSites()) {
                                for (const auto& d : site.plan->decisions) {
                                    if (d.field != id) {
                                        continue;
                                    }
                                    if (!d.alternatives.empty()) {
                                        applied |= role == "open" && d.reason == "covered-sides";
                                        reason = riot::architecture::explanation(d.reason);
                                    }
                                }
                                for (const auto& h : site.plan->buildings) {
                                    for (const auto& p : h.panels) {
                                        applied |=
                                            p.id == id && (role.empty() ? !p.rim.empty() : p.role == role);
                                    }
                                }
                            }
                            if (!applied) {
                                value("Unresolved", reason);
                            }
                            if (button("Restore automatic",
                                       "Remove this saved local choice. Undo restores it.",
                                       doc.canEditChoice(id),
                                       "An unsupported source record protects this field.")) {
                                clearCorrection = id;
                            }
                            ImGui::PopID();
                        }
                    }
                }
                if (!doc.retainedFields().empty()) {
                    bool open = ImGui::CollapsingHeader("Preserved fields");
                    tip("Inspect imported document fields retained for round-trip compatibility.");
                    if (open) {
                        for (const auto& field : doc.retainedFields()) {
                            ImGui::TextWrapped("%s", field.c_str());
                        }
                    }
                }
            } else {
                inspectRegion(*region);
            }
            if (why) {
                section("LAST COMMITTED EDIT");
                const auto& stats = session.stats();
                ImGui::Text("Structures %zu rebuilt, %zu reused", stats.generated, stats.reused);
                for (const auto& id : stats.changedStructures) {
                    value("Changed structure", riot::idText(id));
                }
                ImGui::Text("Sites %zu rebuilt, %zu reused", stats.architecture.generated,
                            stats.architecture.reused);
                for (const auto& id : stats.changedSites) {
                    value("Changed site", riot::idText(id));
                }
            }
            ImGui::EndTabItem();
        }
        bool display = ImGui::BeginTabItem("Display");
        tip("Inspect the view's materials, directional light and structural guides.");
        if (display) {
            if (!materialAvailable) {
                ImGui::TextWrapped("Structural silhouette only. Material inspection requires a supported GPU "
                                   "and the registered material set.");
            }
            section("MATERIAL");
            ImGui::BeginDisabled(!materialAvailable);
            ImGui::SetNextItemWidth(-1);
            bool opened = ImGui::BeginCombo("##material", riot::paint::viewName(appearance.view));
            if (opened) {
                for (int i = 0; i < int(riot::paint::View::Count); ++i) {
                    auto v = static_cast<riot::paint::View>(i);
                    if (option(riot::paint::viewName(v), viewHints[i], appearance.view == v) &&
                        appearance.view != v) {
                        appearance.view = v;
                        dirtyCanvas = true;
                    }
                }
                ImGui::EndCombo();
            } else {
                tip(materialAvailable ? "Choose a material inspection channel. M cycles channels."
                                      : "Material channels require a supported GPU and material version.");
            }
            section("PREVIEW LIGHT");
            for (size_t i = 0; i < std::size(lightNames); ++i) {
                if (ImGui::RadioButton(lightNames[i], lightIndex == i) && lightIndex != i) {
                    lightIndex = i;
                    appearance.light = lightDirections[i];
                    dirtyCanvas = true;
                }
                tip(materialAvailable ? lightHints[i]
                                      : "Preview lighting requires a supported GPU and material version.");
            }
            bool relief = appearance.relief != 0;
            if (ImGui::Checkbox("Normal and height relief", &relief)) {
                action(SDLK_H, camera);
            }
            tip(materialAvailable ? "Apply the registered normal and height maps to the lighting preview. H"
                                  : "Relief requires a supported GPU and material version.");
            ImGui::EndDisabled();
            if (ImGui::Checkbox("Structural guides", &overlays)) {
                dirtyCanvas = true;
            }
            tip("Show authored lines, mounts and protected spaces. Rejections remain visible. G");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (apply) {
        try {
            editStart = SDL_GetTicksNS();
            apply();
            editName = "owner-properties";
        } catch (const std::exception& e) {
            message = e.what();
        }
    }
    if (clearCorrection) {
        editStart = SDL_GetTicksNS();
        try {
            session.correctField(*clearCorrection, "");
            editName = "field-correction";
        } catch (const std::exception& error) {
            message = error.what();
        }
    }
    if (remove) {
        action(SDLK_DELETE, camera);
    }
    focusSelection = false;
}
} // namespace foundry
