#include "levelEditor.hpp"
#include "ui/numericInput.hpp"
#include "riot/core/localSeed.hpp"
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
constexpr const char* lightNames[] = {"Upper left", "Upper right", "Grazing left"};
constexpr const char* lightHints[] = {
    "Illuminate from above left to reveal right-facing fracture shadows. L cycles lights.",
    "Illuminate from above right to inspect the opposite rock faces. L cycles lights.",
    "Light relief and profile steps at a shallow angle in the Lit view. L cycles lights."};
} // namespace
void LevelEditor::inspect(riot::Camera& camera, riot::paint::PainterlyRenderer* painter) {
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .49f);
    ImGui::PushFont(ui.title());
    ImGui::TextUnformatted("Inspector");
    ImGui::PopFont();
    ImGui::Spacing();
    bool remove = false;
    std::optional<riot::organic::Id> clearCorrection;
    std::function<void()> apply;
    const auto& doc = session.document();
    const auto idMatches = [&](const auto& item) { return item.id == selected; };
    if (ImGui::BeginTabBar("Inspector tabs", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        bool selectedTab =
            ImGui::BeginTabItem("Selection", nullptr, focusSelection ? ImGuiTabItemFlags_SetSelected : 0);
        traceItem("Selection");
        tip("Inspect authored dimensions, structural decisions and unresolved elements.");
        if (selectedTab) {
            focusSelection = false;
            if (ImGui::BeginCombo("Find owner",
                                  selected.empty() ? "Choose..." : riot::idText(selected).c_str())) {
                auto list = [&](const auto& items, Kind ownerKind, const char* hint) {
                    for (const auto& item : items) {
                        if (option((doc.ownerName(item.id) + "###" + riot::idText(item.id)).c_str(), hint,
                                   item.id == selected)) {
                            selected = item.id;
                            kind = ownerKind;
                            group.clear();
                            fieldSelection.clear();
                            selectedVertex.reset();
                            cancelGesture();
                            dirtyCanvas = true;
                        }
                    }
                };
                list(doc.authored.paths, Kind::Surface,
                     "Select this authored surface by its stable identifier.");
                list(doc.regions, Kind::Region,
                     "Select this authored functional space, including overlapping depths.");
                list(doc.authored.anchors, Kind::Anchor, "Select this explicit physical mounting point.");
                list(doc.authored.reservations, Kind::Reservation, "Select this protected metric rectangle.");
                ImGui::EndCombo();
            } else {
                traceItem("Find owner");
                tip("Find and inspect an authored object even when it is hidden behind another.");
            }
            if (button("Focus selection", "Fit the selected object or group in the canvas.",
                       !selected.empty(), "Select an authored object first.")) {
                fit(camera, canvasView, true);
            }
            const auto surface =
                std::find_if(doc.authored.paths.begin(), doc.authored.paths.end(), idMatches);
            const auto mount =
                std::find_if(doc.authored.anchors.begin(), doc.authored.anchors.end(), idMatches);
            const auto space =
                std::find_if(doc.authored.reservations.begin(), doc.authored.reservations.end(), idMatches);
            const bool hasSelection = surface != doc.authored.paths.end() ||
                                      mount != doc.authored.anchors.end() ||
                                      space != doc.authored.reservations.end();
            const auto region = std::find_if(doc.regions.begin(), doc.regions.end(), idMatches);
            if (surface != doc.authored.paths.end() || group.size() > 1) {
                bool geological = false, industrial = false;
                for (const auto& path : doc.authored.paths) {
                    if (path.id == selected || group.contains(path.id)) {
                        if (doc.generatorFor(path.id) == riot::SurfaceGenerator::Geological) {
                            geological = true;
                        } else {
                            industrial = true;
                        }
                    }
                }
                if (geological || industrial) {
                    section("SURFACE GENERATOR");
                    auto choice = [&](const char* label, riot::SurfaceGenerator type, bool active,
                                      const char* hint) {
                        if (ImGui::RadioButton(label, active) && !active) {
                            auto ids = group;
                            ids.insert(selected);
                            apply = [&, ids, type] { session.assignGenerator(ids, type); };
                        }
                        traceItem(label);
                        tip(hint);
                    };
                    choice("Industrial", riot::SurfaceGenerator::Industrial, industrial && !geological,
                           "Build the selected walks with industrial castings. One undo restores all "
                           "selected walks.");
                    ImGui::SameLine();
                    choice("Geological", riot::SurfaceGenerator::Geological, geological && !industrial,
                           "Ground the selected walks with geological formations. Other walks retain their "
                           "assigned generator.");
                }
            }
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
                        if (const auto* profile = session.walkProfile(selected)) {
                            double length = 0;
                            for (size_t i = 1; i < profile->size(); ++i) {
                                const auto from = (*profile)[i - 1], to = (*profile)[i];
                                length += std::hypot(to.x - from.x, to.y - from.y);
                            }
                            ImGui::Text("Tread length   %.2f m", length);
                            if (measureScale) {
                                // The pointer chooses an authored span. Intersect each curved
                                // sub-segment with its X interval before summing metric length.
                                const auto& controls = surface->points;
                                const auto right =
                                    std::clamp(std::lower_bound(controls.begin(), controls.end(), pointer.x,
                                                                [](auto p, double x) { return p.x < x; }),
                                               controls.begin() + 1, controls.end() - 1);
                                const double leftX = (right - 1)->x, rightX = right->x;
                                double arc = 0;
                                for (size_t j = 1; j < profile->size(); ++j) {
                                    const auto p = (*profile)[j - 1], q = (*profile)[j];
                                    const double dx = std::min(q.x, rightX) - std::max(p.x, leftX);
                                    if (dx > 0) {
                                        arc += dx * std::hypot(1., (q.y - p.y) / (q.x - p.x));
                                    }
                                }
                                const auto rise = *riot::sampleSurface(*profile, leftX) -
                                                  *riot::sampleSurface(*profile, rightX);
                                ImGui::Text("Span %zu   %.2f m long", size_t(right - controls.begin()), arc);
                                ImGui::Text("Width %.2f m   Rise %+.2f m", rightX - leftX, rise);
                            }
                        }
                        const auto setting = doc.settings.find(selected);
                        auto settings =
                            setting != doc.settings.end() ? setting->second : riot::SurfaceSettings{};
                        bool changed = false;
                        if (doc.generatorFor(selected) == riot::SurfaceGenerator::Geological) {
                            changed = ImGui::Checkbox("Separate stem", &settings.separateStem);
                            traceItem("Separate stem");
                            tip("Give this walk its own bearing instead of sharing a fork with a "
                                "neighbouring walk. Clear to restore automatic grouping.");
                        } else {
                            changed = ImGui::Checkbox("Rear plane", &settings.rear);
                            tip("Group this route with structural paths in the rear plane. Front routes can "
                                "support occupied spaces.");
                        }
                        float radius = static_cast<float>(roundingPreview.value_or(settings.roundingM));
                        if (ImGui::SliderFloat("Rounding (m)", &radius, 0.f, 6.f, "%.3f",
                                               ImGuiSliderFlags_AlwaysClamp)) {
                            roundingPreview = std::round(double(radius) * 40.) / 40.;
                            dirtyCanvas = true;
                        }
                        traceItem("Rounding (m)");
                        tip("Preview corner trim in 0.025 m steps. Release to rebuild. Explicit terrain "
                            "morphology scales "
                            "the trim by guide slack. Maximum guide adherence retains every authored "
                            "vertex.");
                        if (ImGui::IsItemDeactivatedAfterEdit() && roundingPreview) {
                            settings.roundingM = *roundingPreview;
                            roundingPreview.reset();
                            changed = true;
                            dirtyCanvas = true;
                        }
                        std::uint32_t routeSeed = settings.seed.value_or(
                            riot::localSeed(doc.authored.seed, {selected, u"terrain"}) % 1000000);
                        if (inputNumber("Route seed", routeSeed)) {
                            settings.seed = routeSeed;
                            settings.variant.reset();
                            changed = true;
                        }
                        tip("Enter a route seed from 0 to 999999. Automatic variant clears both seed and "
                            "reroll.");
                        value("Local variant",
                              settings.variant ? std::to_string(*settings.variant) : "Automatic");
                        if (button("Regenerate structure",
                                   doc.generatorFor(selected) == riot::SurfaceGenerator::Geological
                                       ? "Reroll this rock owner, including any shared fork."
                                       : "Change the local variant for this connected structural assembly.",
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
                        if (doc.generatorFor(selected) != riot::SurfaceGenerator::Geological) {
                            if (ImGui::BeginCombo("Bearing",
                                                  settings.requiredAnchor.empty()
                                                      ? (settings.columnsOnly ? "Columns only" : "Automatic")
                                                      : riot::idText(settings.requiredAnchor).c_str())) {
                                if (option("Automatic",
                                           "Accept the bearing chain chosen by the structural generator.")) {
                                    settings.columnsOnly = false;
                                    settings.requiredAnchor.clear();
                                    changed = true;
                                }
                                if (option("Columns only",
                                           "Use a grounded column chain for this route even when a nearby "
                                           "wall could carry it.",
                                           settings.columnsOnly)) {
                                    settings.columnsOnly = true;
                                    settings.requiredAnchor.clear();
                                    changed = true;
                                }
                                std::set<riot::organic::Id> bearings;
                                std::map<riot::organic::Id, std::string> faceNames;
                                for (const auto& anchor : doc.authored.anchors) {
                                    bearings.insert(anchor.id);
                                }
                                for (const auto& [key, island] : session.islands().assemblies()) {
                                    if (std::ranges::find(island.input.paths, selected,
                                                          &riot::organic::Path::id) ==
                                        island.input.paths.end()) {
                                        continue;
                                    }
                                    for (const auto& socket : island.input.sockets) {
                                        if (socket.path == selected) {
                                            bearings.insert(socket.root.id);
                                            const bool stone =
                                                session.geology().surfaces().contains(socket.owner);
                                            faceNames[socket.root.id] =
                                                std::string(stone ? "Rock: " : "Wall: ") +
                                                riot::idText(socket.owner) +
                                                (socket.inward > 0 ? " (left end)" : " (right end)");
                                        }
                                    }
                                    for (const auto& candidate : island.input.anchors) {
                                        bearings.insert(candidate.id);
                                    }
                                    for (const auto& decision : island.world->decisions) {
                                        if (decision.pathId != selected) {
                                            continue;
                                        }
                                        for (const auto& root : decision.anchors) {
                                            bearings.insert(root);
                                        }
                                    }
                                }
                                for (const auto& root : bearings) {
                                    const auto label = faceNames.contains(root)
                                                           ? faceNames.at(root) + "###" + riot::idText(root)
                                                           : riot::idText(root);
                                    if (option(label.c_str(),
                                               "Require this mount. Why? explains a missing or unreachable "
                                               "bearing.",
                                               root == settings.requiredAnchor)) {
                                        settings.columnsOnly = false;
                                        settings.requiredAnchor = root;
                                        changed = true;
                                    }
                                }
                                ImGui::EndCombo();
                            } else {
                                traceItem("Support receiver");
                                tip("Choose automatic support, columns only, or pin this route to a measured "
                                    "receiver.");
                            }
                            if (button("Place required mount", "Click below this surface to create and pin a "
                                                               "bearing in one undo step.")) {
                                action(SDLK_A, camera);
                                pinMount = true;
                            }
                        }
                        if (changed) {
                            apply = [&, settings] { session.configureSurface(selected, settings); };
                        }
                        if (selectedVertex && *selectedVertex < surface->points.size()) {
                            auto index = *selectedVertex;
                            ImGui::Text("Vertex %zu of %zu", index + 1, surface->points.size());
                            const auto position = surface->points[index];
                            auto coordinate = position;
                            bool moved = inputNumber("Vertex X (m)", coordinate.x);
                            tip("Set the horizontal metric coordinate. Enter commits.");
                            moved |= inputNumber("Vertex Y (m)", coordinate.y);
                            if (moved) {
                                auto points = surface->points;
                                points[index] = coordinate;
                                apply = [&, points = std::move(points)] {
                                    session.reshape(selected, points);
                                };
                            }
                            tip("Edit the selected authored vertex in metres, X right and Y down. Enter "
                                "commits.");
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
                        tip(doc.generatorFor(selected) == riot::SurfaceGenerator::Geological
                                ? "Inspect the actual geological receiver, root interval and "
                                  "openings, or the reason this walk is unresolved. W"
                                : "Show the selected surface's planner decision, physical "
                                  "bearings and support "
                                  "graph. "
                                  "With guides enabled, the graph is drawn on the canvas. W");
                        if (why && doc.generatorFor(selected) == riot::SurfaceGenerator::Geological) {
                            const auto& plan = session.geology();
                            if (auto it = plan.rejections().find(selected); it != plan.rejections().end()) {
                                ImGui::TextWrapped("%s", it->second.c_str());
                            }
                            for (const auto& part : plan.parts()) {
                                if (std::ranges::find(part.walks, selected) == part.walks.end()) {
                                    continue;
                                }
                                value("Rock owner", riot::idText(part.id));
                                value("Receiver",
                                      part.onWorldBedrock
                                          ? "World bedrock at " + std::to_string(doc.bedrockY) + " m"
                                          : riot::idText(part.receiver));
                                ImGui::Text("Bearing %.2f to %.2f m", part.leftRootX, part.rightRootX);
                                ImGui::Text("%zu walks, %zu arches, %zu enclosed openings", part.walks.size(),
                                            part.mouths.size(), part.cells.size());
                            }
                        } else if (why) {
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
                                    if (auto reasons = island.faceEvidence.find(selected);
                                        reasons != island.faceEvidence.end()) {
                                        for (const auto& reason : reasons->second) {
                                            value("Rejected", reason);
                                        }
                                    }
                                    size_t sideCount = 0;
                                    for (const auto& socket : island.input.sockets) {
                                        if (socket.path != selected) {
                                            continue;
                                        }
                                        const bool used =
                                            std::ranges::find(d.anchors, socket.root.id) != d.anchors.end();
                                        sideCount += used;
                                        value(used ? "Bearing face" : "Alternative face",
                                              riot::idText(socket.owner));
                                        if (!used) {
                                            if (island.columnsOnly.contains(selected)) {
                                                ImGui::TextWrapped("Columns only is enabled for this route.");
                                            } else if (island.withdrawn.contains(socket.root.id)) {
                                                ImGui::TextWrapped(
                                                    "The final room opening removed this bearing interval.");
                                            } else if (island.required.contains(selected) &&
                                                       island.required.at(selected) != socket.root.id) {
                                                ImGui::TextWrapped(
                                                    "This route requires a different pinned bearing.");
                                            } else if (std::ranges::any_of(
                                                           island.input.sockets, [&](const auto& other) {
                                                               return other.inward == socket.inward &&
                                                                      std::ranges::find(d.anchors,
                                                                                        other.root.id) !=
                                                                          d.anchors.end();
                                                           })) {
                                                ImGui::TextWrapped("A closer valid face carries this end.");
                                            } else {
                                                ImGui::TextWrapped(
                                                    "This face could not carry a complete span within the "
                                                    "available casting clearance.");
                                            }
                                        }
                                    }
                                    if (sideCount) {
                                        value("Support", sideCount < d.anchors.size() ? "Wall and column"
                                                         : sideCount == 2             ? "Opposing faces"
                                                         : d.branches                 ? "Wall cantilever"
                                                                                      : "Direct wall seat");
                                    } else if (d.rejection.empty()) {
                                        ImGui::TextWrapped(
                                            "Column retained. No eligible side face supplied a complete "
                                            "clear span with the current bearing choice.");
                                    }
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
                rejected += session.geology().rejections().size();
                for (const auto& part : session.geology().parts()) {
                    built += part.walks.size();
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
            if (doc.generatorFor(selected) == riot::SurfaceGenerator::Geological) {
                if (!doc.versions.contextualGeology &&
                    button("Upgrade geology", "Replan this saved landscape with spatially related banks, "
                                              "ledges and openings. Undo restores the previous generator.")) {
                    apply = [&] { session.setGeology(doc.geological, doc.bedrockY, true); };
                }
                double bedrock = doc.bedrockY;
                if (inputNumber("Bedrock Y (m)", bedrock)) {
                    apply = [&, bedrock] { session.setGeology(doc.geological, bedrock); };
                }
                tip("World elevation of the continuous buried geological substrate, positive down. Enter "
                    "commits an undoable change.");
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
        traceItem("Display");
        tip("Inspect the view's materials, directional light and structural guides.");
        if (display) {
            if (!materialAvailable) {
                ImGui::TextWrapped(
                    "Material inspection requires a supported GPU and the registered material set.");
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
            if (ImGui::Checkbox("Human scale (1.75 m)", &measureScale)) {
                dirtyCanvas = true;
            }
            tip("Show span length, width and rise in Selection. Place a 1.75 m figure along the selected "
                "tread at the pointer X, or at the canvas "
                "centre.");
            ImGui::Checkbox("Level overview", &overview);
            tip("Open the overview map. Click a position to centre the main camera there.");
            if (overview) {
                const int width = std::max(1, int(ImGui::GetContentRegionAvail().x));
                const int height = std::max(1, width / 2);
                const riot::Viewport mini{width, height, width, height};
                riot::Camera map;
                fit(map, mini);
                const auto pos = ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("Overview map", {float(width), float(height)});
                if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    auto mouse = ImGui::GetMousePos();
                    camera.center = map.unproject({mouse.x - pos.x, mouse.y - pos.y}, mini);
                }
                tip("Click or drag to centre the camera at a world position. Arrow keys over the main canvas "
                    "pan.");
                auto pixel = [&](const auto point) {
                    const auto p = map.project(point, mini);
                    return ImVec2{pos.x + float(p.x), pos.y + float(p.y)};
                };
                auto* draw = ImGui::GetWindowDrawList();
                draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, IM_COL32(24, 34, 38, 255));
                draw->PushClipRect(pos, {pos.x + width, pos.y + height}, true);
                for (const auto& route : doc.authored.paths) {
                    for (size_t i = 1; i < route.points.size(); ++i) {
                        draw->AddLine(pixel(route.points[i - 1]), pixel(route.points[i]),
                                      IM_COL32(173, 213, 184, 255));
                    }
                }
                for (const auto& region : doc.regions) {
                    const auto b = region.bounds;
                    draw->AddRect(pixel(riot::WorldPoint{b.left, b.top}),
                                  pixel(riot::WorldPoint{b.right, b.bottom}), IM_COL32(114, 151, 160, 255));
                }
                draw->AddRect(
                    pixel(camera.unproject({0, 0}, canvasView)),
                    pixel(camera.unproject({double(canvasView.pixelWidth), double(canvasView.pixelHeight)},
                                           canvasView)),
                    IM_COL32(244, 195, 115, 255));
                draw->PopClipRect();
            }
            if (button("Zoom in", "Increase the camera scale around the canvas centre.")) {
                camera.zoomAt({canvasView.pixelWidth * .5, canvasView.pixelHeight * .5}, 1, canvasView);
            }
            ImGui::SameLine();
            if (button("Zoom out", "Decrease the camera scale around the canvas centre.")) {
                camera.zoomAt({canvasView.pixelWidth * .5, canvasView.pixelHeight * .5}, -1, canvasView);
            }
            if (ImGui::Checkbox("Metric grid", &showGrid)) {
                dirtyCanvas = true;
            }
            tip("Show a metric reference grid at the current zoom.");
            ImGui::Checkbox("Snap to 0.25 m", &snapGrid);
            tip("Use a quarter-metre grid for other tools and group drags. Individual rooms use the toolbar "
                "Snap control. Numeric edits retain full precision.");
            auto interval = roomGridM;
            if (inputNumber("Room grid (m)", interval)) {
                if (std::isfinite(interval) && interval >= .025 && interval <= 100.) {
                    roomGridM = interval;
                } else {
                    message = "Enter a room grid interval between 0.025 and 100 metres.";
                }
            }
            traceItem("Room grid (m)");
            tip("Set the room grid interval in metres for this session. Nearby structural seams take "
                "priority.");
            if (ImGui::Checkbox("Structural guides", &overlays)) {
                dirtyCanvas = true;
            }
            tip("Show authored lines, mounts and protected spaces. Rejections remain visible. G");
            ImGui::EndTabItem();
        }
        const bool terrainTab = ImGui::BeginTabItem("Terrain");
        traceItem("Terrain");
        tip("Inspect terrain morphology for the document, Surface brush or selected geological formation.");
        if (terrainTab) {
            section("TERRAIN MORPHOLOGY");
            try {
                inspectMorphology();
            } catch (const std::exception& error) {
                message = error.what();
            }
            ImGui::EndTabItem();
        } else {
            clearMorphologyPreview();
        }
        const bool surveyTab = ImGui::BeginTabItem("Survey");
        traceItem("Survey");
        tip("Inspect physical free space, openings, mounting faces and soil-rooted growth candidates.");
        if (surveyTab) {
            surveyPanel(camera);
            ImGui::EndTabItem();
        }
        if (surveyVisible != surveyTab) {
            surveyVisible = surveyTab;
            dirtyCanvas = true;
        }
        if (painter) {
            const bool showSkins = ImGui::BeginTabItem("Skins");
            traceItem("Skins");
            tip("Choose architectural finishes and reload edited material images.");
            if (showSkins) {
                inspectSkins(*painter);
                ImGui::EndTabItem();
            }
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
    ImGui::PopItemWidth();
}
} // namespace foundry
