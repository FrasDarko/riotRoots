#include "levelEditor.hpp"
#include "ui/numericInput.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "editing/roomPlacement.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
struct Choice {
    const char* key;
    const char* label;
    const char* hint;
};
void choices(const char* label, std::string& current, const char* hint, std::initializer_list<Choice> list) {
    const auto match =
        std::find_if(list.begin(), list.end(), [&](const auto& c) { return current == c.key; });
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.f);
    if (ImGui::BeginCombo(label, match == list.end() ? current.c_str() : match->label,
                          ImGuiComboFlags_HeightLarge)) {
        for (const auto& c : list) {
            if (option(c.label, c.hint, current == c.key)) {
                current = c.key;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem(label);
        tip(hint);
    }
}
} // namespace
void LevelEditor::choosePurpose(std::string& purpose, bool envelope) {
    if (envelope) {
        choices(
            "Purpose", purpose, "Choose how this space encloses activities and admits light.",
            {{"auto", "Automatic", "Fit a general occupied room to its surrounding walking surfaces."},
             {"workshop", "Workshop",
              "Build a continuous working enclosure with an optional daylight window."},
             {"room", "Room", "Enclose a general-purpose interior."},
             {"storage", "Storage", "Favor a solid rear wall and protect authored access."},
             {"hall", "Hall", "Use one broad volume around multiple platforms and a large rear opening."},
             {"service", "Service bay",
              "Keep the east working frontage open and place rear daylight above the working area."},
             {"passage", "Passage", "Shelter the walking surface and open the sides for through travel."},
             {"wing", "Asymmetric wing", "Lean a side wall and follow the roof crown with the rear light."},
             {"exterior", "Exterior", "Keep the region as open space."}});
        return;
    }
    choices("Purpose", purpose, "Choose the function used to organize this metric region.",
            {{"auto", "Automatic", "Use the default exposed industrial site."},
             {"inherit", "Inherit", "Use the enclosing room's function, or exterior at the root."},
             {"exterior", "Exterior", "Preserve an open-to-sky span."},
             {"passage", "Passage", "Shelter the route while leaving its sides open."},
             {"service", "Service bay", "Enclose the occupied side and preserve the working frontage."},
             {"workshop", "Workshop", "Use a supported enclosure, or borrow a parent hall's columns."},
             {"room", "Room", "Enclose a supported general-purpose workshop."},
             {"hall", "Hall", "Span multiple gallery levels with a common arched roof."},
             {"storage", "Storage", "Favor solid walls unless a crossing calls for an entrance."},
             {"tower", "Tower", "Follow an occupied upper landing and keep lower spans open."},
             {"wing", "Wing", "Fit an asymmetric crown to the highest occupied landing."},
             {"atrium", "Atrium", "Keep the central 42 percent of the footprint open to the sky."}});
}
void LevelEditor::inspectField() {
    const auto& doc = session.document();
    const auto saved = doc.fieldCorrections.find(fieldSelection);
    std::string role = saved == doc.fieldCorrections.end() ? "" : saved->second;
    const auto local = doc.fieldChoices.find(fieldSelection);
    riot::architecture::FieldChoice choice;
    if (local != doc.fieldChoices.end()) {
        choice = local->second;
    }
    const riot::architecture::Decision* evidence = nullptr;
    const riot::architecture::Panel* panel = nullptr;
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& d : site.plan->decisions) {
            if (d.field == fieldSelection && !d.alternatives.empty()) {
                evidence = &d;
            }
        }
        for (const auto& building : site.plan->buildings) {
            for (const auto& candidate : building.panels) {
                if (candidate.id == fieldSelection) {
                    panel = &candidate;
                }
            }
        }
    }
    section("ARCHITECTURAL FIELD");
    if (button("Back to region", "Inspect the owner, load path and other fields in this room.")) {
        fieldSelection.clear();
        dirtyCanvas = true;
        return;
    }
    value("Owner", riot::idText(selected));
    value("State", choice.suppressOpening       ? "Suppressed opening"
                   : !choice.lockedRole.empty() ? "Locked role"
                   : !role.empty()              ? "Overridden"
                   : choice.variation           ? "Local variation"
                                                : "Automatic");
    if (!role.empty() || !choice.lockedRole.empty()) {
        value("Requested role", role.empty() ? choice.lockedRole : role);
    }
    if (choice.variation) {
        value("Opening seed", std::to_string(*choice.variation));
    }
    const bool editable = doc.canEditChoice(fieldSelection);
    bool changed = false;
    const std::string actual = panel                                             ? panel->role
                               : evidence && evidence->reason == "covered-sides" ? "open"
                                                                                 : "";
    if (evidence) {
        value("Decision", riot::architecture::explanation(evidence->reason));
        std::string alternatives;
        for (const auto& treatment : evidence->alternatives) {
            if (!alternatives.empty()) {
                alternatives += ", ";
            }
            alternatives += treatment;
        }
        value("Eligible treatments", alternatives);
        if (panel && !panel->daylightEligible) {
            value("Opening rejected", "The bay needs 2.1 m of width and 3.2 m of clear height.");
        }
        if (panel && panel->crossing) {
            value("Crossing", "The threshold must stay open to the route.");
        }
        if (choice.variation && panel && panel->rim.empty()) {
            value("Opening seed", "Retained until the bay has an eligible opening.");
        }
    }
    if (actual.empty()) {
        value("Unresolved",
              evidence ? "The requested role cannot be built here." : "The original field no longer exists.");
    } else {
        value("Result", actual);
    }
    ImGui::BeginDisabled(!editable);
    if (evidence && ImGui::BeginCombo("Override", actual.empty() ? "Choose role" : actual.c_str())) {
        for (const auto& candidate : evidence->alternatives) {
            const char* hint = candidate == "solid"    ? "Close this mounted bay with a wall."
                               : candidate == "glass"  ? "Admit light through a mounted window."
                               : candidate == "portal" ? "Preserve a clear access threshold."
                               : candidate == "open"   ? "Keep this covered side open."
                                                       : "Create a recessed closed seat.";
            if (option(candidate.c_str(), hint, role == candidate)) {
                role = candidate;
                choice.lockedRole.clear();
                choice.suppressOpening = false;
                changed = true;
            }
        }
        ImGui::EndCombo();
    } else if (evidence) {
        traceItem("Override");
        tip("Choose a treatment that satisfies this exact bay's measured clearance and route constraints.");
    }
    if (button("Lock current role",
               "Keep the current role across seed changes while the same field remains eligible.",
               !actual.empty() && choice.lockedRole.empty() && !choice.suppressOpening,
               "Select a resolved, unlocked field.")) {
        choice.lockedRole = actual;
        role.clear();
        changed = true;
    }
    if (button("Regenerate opening",
               "Change only the deterministic aperture variation; the roof keeps its seed.",
               panel && !panel->rim.empty(), "Only a field with an opening has an aperture variation.")) {
        choice.variation = choice.variation.value_or(doc.authored.seed) + 1;
        changed = true;
    }
    if (button("Suppress opening", "Omit this optional opening and keep the attached wall.",
               panel && !panel->rim.empty() && evidence && evidence->optionalOpening,
               "Requires an optional opening away from a protected crossing.")) {
        role.clear();
        choice = {};
        choice.suppressOpening = true;
        changed = true;
    }
    if (button("Reset to Auto", "Remove all local decisions on this field. Undo restores them.",
               saved != doc.fieldCorrections.end() || local != doc.fieldChoices.end(),
               "This field already uses automatic selection.")) {
        role.clear();
        choice = {};
        changed = true;
    }
    ImGui::EndDisabled();
    if (!editable) {
        ImGui::TextWrapped("An unsupported source record protects this field from editing.");
    }
    if (panel) {
        value("Mount", riot::idText(panel->mount));
        value("Faces", riot::idText(panel->target));
        ImGui::Text("Plane   %.2f m behind gameplay", panel->depth);
        for (const auto& root : panel->roots) {
            value("Root", riot::idText(root));
        }
    }
    value("Stable field", riot::idText(fieldSelection));
    if (changed) {
        editStart = SDL_GetTicksNS();
        try {
            session.setFieldChoice(fieldSelection, role, choice);
            editName = "field-correction";
        } catch (const std::exception& error) {
            message = error.what();
        }
    }
}
void LevelEditor::inspectRegion(const riot::architecture::Region& region) {
    if (why && !fieldSelection.empty()) {
        inspectField();
        return;
    }
    auto next = region;
    section("FUNCTIONAL SPACE");
    value("ID", riot::idText(region.id));
    if (why && !region.envelope) {
        if (ImGui::BeginCombo("Inspect bay", "Choose field")) {
            for (const auto& [key, site] : session.islands().architectureSites()) {
                for (const auto& d : site.plan->decisions) {
                    if (d.owner == region.id && !d.alternatives.empty() &&
                        option(riot::idText(d.field).c_str(), riot::architecture::explanation(d.reason))) {
                        fieldSelection = d.field;
                        dirtyCanvas = true;
                    }
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem("Inspect bay");
            tip("Inspect a generated field by its stable bounding axes, including open sides.");
        }
    }
    const auto b = region.bounds;
    ImGui::Text("Size   %.2f x %.2f m", b.right - b.left, b.bottom - b.top);
    if (region.envelope) {
        if (const auto* issue = session.roomPlacementIssue(region.id)) {
            ImGui::TextWrapped("%s", riot::architecture::explanation(issue->reason));
        }
    }
    choosePurpose(next.purpose, next.envelope.has_value());
    if (next.envelope) {
        choices("Shelter", next.openness, "Select which side walls enclose the gameplay space.",
                {{"auto", "Automatic", "Use the working frontage of this room's purpose."},
                 {"open", "Open hall", "Use an open front and an apertured rear load-bearing wall."},
                 {"covered", "Covered", "Retain the roof, with open sides below."},
                 {"semi-enclosed", "Partial", "Leave the east working frontage open."},
                 {"enclosed", "Enclosed", "Plan both side walls with measured access."}});
    } else {
        choices(
            "Shelter", next.openness, "Override the functional profile's normal exposure.",
            {{"auto", "Automatic", "Inherit the enclosing exposure or use the purpose default."},
             {"open", "Open", "Suppress enclosure and preserve sky above this span."},
             {"covered", "Covered", "Request a supported roof with open sides."},
             {"semi-enclosed", "Semi-open", "Close the occupied working side while exposing its frontage."},
             {"enclosed", "Enclosed", "Request enclosure and allow supported facade fields."}});
        choices(
            "Plane", next.layer, "Set the planning depth while preserving metric gameplay geometry.",
            {{"", "Inherit", "Use the enclosing plane, or the gameplay plane at the root."},
             {"gameplay", "Gameplay", "Organize the near architectural volume behind the playable surfaces."},
             {"background-architecture", "Rear architecture",
              "Place architectural planes five metres farther back."},
             {"background", "Background", "Place architectural planes ten metres farther back."},
             {"foreground", "Foreground intent",
              "Retain a foreground mark and report its unsupported enclosure."}});
    }
    if (next.envelope) {
        section("ROOM BOUNDARIES");
        auto& design = *next.envelope;
        ImGui::Checkbox("Organic contours", &design.organicContours);
        traceItem("Organic contours");
        tip("Shape selected bearing junctions in this building. Passages, shared slabs, local "
            "profile edits and walking surfaces take precedence.");
        if (design.organicContours) {
            inputNumber("Organic strength", design.organicStrength);
            tip("Scale local cast relief from zero to one. Walking surfaces and openings keep their "
                "coordinates.");
        }
        inputNumber("Rear depth (m)", design.depthM, std::optional<double>{0.});
        tip("Enter the optical depth of the rear metal face in metres. Zero follows the connected building.");
        ImGui::Checkbox("Excavate local rock", &design.excavate);
        tip("Cut a local chamber only where solid footing remains and authored walking paths stay clear. "
            "Removing this intent restores the rock.");
        auto previousBoundary = roomBoundary;
        choices("Boundary", roomBoundary, "Choose the room boundary to adjust.",
                {{"floor", "Floor", "Edit the walking line and shared vertical aperture."},
                 {"roof", "Roof", "Edit the ceiling profile and accessible roof."},
                 {"left", "Left wall", "Edit the west side, its inclination and clear opening."},
                 {"right", "Right wall", "Edit the east side or shared partition."},
                 {"rear", "Rear wall", "Adjust the integrated rear window and its glazing."}});
        dirtyCanvas |= previousBoundary != roomBoundary;
        auto saved = design.boundaries.find(roomBoundary);
        auto edit = saved == design.boundaries.end()
                        ? riot::architecture::automaticBoundary(region, roomBoundary)
                        : saved->second;
        const auto evidence =
            inspectBoundary(session.document(), session.islands(), region, roomBoundary, false);
        value("Boundary role", evidence.role);
        value("Connection", evidence.connection);
        for (const auto& warning : evidence.unmet) {
            ImGui::TextWrapped("%s", warning.c_str());
        }
        if (ImGui::IsKeyDown(ImGuiKey_F12)) {
            SDL_Log("room-boundary %s %s %s", riot::idText(region.id).c_str(), roomBoundary.c_str(),
                    evidence.connection.c_str());
        }
        auto measured = [&](const char* label, std::optional<double> amount) {
            if (amount) {
                ImGui::Text("%s   %.2f m", label, *amount);
            } else {
                value(label, "Unavailable");
            }
        };
        measured("Resolved rear depth", evidence.rearDepth);
        if (roomBoundary != "rear") {
            measured("Resolved thickness", evidence.thickness);
        }
        measured("Clear opening", evidence.apertureSize);
        const bool advanced = ImGui::CollapsingHeader("Boundary editing", ImGuiTreeNodeFlags_DefaultOpen);
        tip("Edit this section's shape, openings and profile lock.");
        if (advanced) {
            auto prior = edit;
            const bool rear = roomBoundary == "rear",
                       side = roomBoundary == "left" || roomBoundary == "right";
            if (!rear) {
                inputNumber("Rise (m)", edit.riseM);
                traceItem("Rise (m)");
                tip("End displacement in metres. Positive values incline a wall inward or lift the right end "
                    "of "
                    "a deck.");
                inputNumber("Bow (m)", edit.bowM);
                traceItem("Bow (m)");
                tip("Midspan curvature in metres, measured inward on sides and upward on a deck.");
                inputNumber("Thickness (m)", edit.thicknessM, std::optional<double>{0.});
                tip("Structural cross-section in metres. Zero chooses thickness from span and role.");
            }
            if (side) {
                if (button("Next wall profile",
                           "Fit another local inclination and curvature while retaining supported routes and "
                           "openings.",
                           edit.lockedProfile.empty(), "Unlock this boundary to fit an alternative.")) {
                    if (auto profile = nextWallProfile(session.document(), session.islands(), region,
                                                       roomBoundary, edit)) {
                        edit = std::move(*profile);
                    } else {
                        message = "No other wall profile fits the current connections and footing.";
                    }
                }
                if (design.organicContours) {
                    inputNumber("Expansion (m)", edit.expansionM, std::optional<double>{-1.});
                    tip("Maximum extra wall relief in metres (0 to 3). Use -1 for automatic sizing. "
                        "Clearances "
                        "limit the result.");
                    inputNumber("Junction (m)", edit.junctionM, std::optional<double>{-1.});
                    tip("Height of the cast return in metres (0 to 64). Use -1 to fit the available wall "
                        "interval.");
                }
                choices("Opening", edit.opening, "Choose how this side admits passage or light.",
                        {{"auto", "Automatic", "Use room adjacency, headroom and external approaches."},
                         {"absent", "No wall",
                          "Omit this side over its whole height, including any common interval."},
                         {"closed", "Closed",
                          "Keep metal across optional openings. Authored walks retain clearance."},
                         {"passage", "Passage", "Cut a clear passage above the adjoining floor."},
                         {"open-window", "Open window", "Cut a raised physical opening."},
                         {"glazed", "Glazed window",
                          "Insert a physical glass barrier within the raised opening."}});
            } else if (rear) {
                choices("Opening", edit.opening, "Choose how the rear face admits light.",
                        {{"auto", "Automatic", "Use available exposed wall and room function."},
                         {"closed", "Solid", "Keep a continuous metal sheet."},
                         {"open-window", "Uncovered", "Open the rear surface to the environment."},
                         {"glazed", "Glazed", "Fit a recessed nonphysical pane in the rear face."}});
            } else {
                choices("Opening", edit.opening, "Control the aperture in a shared horizontal slab.",
                        {{"auto", "Automatic",
                          "Keep the shared floor continuous. Choose Shaft to request a vertical opening."},
                         {"closed", "Continuous", "Close the optional shaft."},
                         {"shaft", "Shaft", "Request a vertical connection in the available shared span."}});
            }
            inputNumber("Opening size (m)", edit.openingSizeM, std::optional<double>{0.});
            tip("Clear height on side walls, width on rear walls or shared floors. Zero uses the automatic "
                "size.");
            inputNumber("Opening offset (m)", edit.openingOffsetM);
            tip("Move a side opening upward or a horizontal aperture rightward, within its available span.");
            if (!rear) {
                if (!edit.lockedProfile.empty()) {
                    if (button("Unlock profile",
                               "Release these sampled coordinates and resume automatic fitting.")) {
                        edit.lockedProfile.clear();
                        edit.lockOrigin.reset();
                    }
                } else {
                    for (const auto& [key, assembly] : session.islands().architectureSites()) {
                        for (const auto& building : assembly.plan->buildings) {
                            if (building.owner != region.id || !building.profiles.contains(roomBoundary)) {
                                continue;
                            }
                            if (button("Lock profile",
                                       "Keep these metric boundary samples relative to the room origin.")) {
                                edit.lockedProfile = building.profiles.at(roomBoundary);
                                edit.lockOrigin = riot::WorldPoint{region.bounds.left, region.bounds.top};
                            }
                        }
                    }
                }
            }
            if (button("Restore automatic boundary",
                       "Discard this boundary's shape, aperture and lock overrides.")) {
                design.boundaries.erase(roomBoundary);
            } else if (edit != prior) {
                design.boundaries[roomBoundary] = std::move(edit);
            }
        }
    }
    if (ImGui::CollapsingHeader("Space constraints")) {
        tip("Control fitting and reserved space attached to this region.");
        if (!next.envelope) {
            ImGui::Checkbox("Fit nearby edges", &next.snap);
            tip("Fit each edge to a front authored surface within half a metre.");
        }
        ImGui::Checkbox("Reservation only", &next.reservationOnly);
        tip("Apply only the checked constraints and suppress a functional room.");
        for (const Choice c :
             {Choice{"no-vegetation", "Exclude vegetation",
                     "Reserve this area against future growth. Records a spatial exclusion."},
              Choice{"no-decoration", "Exclude decoration",
                     "Reserve this area against decorative placements."},
              Choice{"keep-open", "Keep sky open", "Protect the column of sky above the marked extent."},
              Choice{"keep-empty", "Keep empty",
                     "Exclude secondary architectural framing in the marked envelope."},
              Choice{"route", "Gameplay route",
                     "Record a clear travel corridor. A rear-plane corridor also cuts rear architecture."},
              Choice{"mechanism", "Mechanism clearance",
                     "Preserve the indicated clearance for machinery. Rear clearance excludes facade "
                     "framing."}}) {
            bool enabled =
                std::find(next.constraints.begin(), next.constraints.end(), c.key) != next.constraints.end();
            if (ImGui::Checkbox(c.label, &enabled)) {
                if (enabled) {
                    next.constraints.emplace_back(c.key);
                } else {
                    std::erase(next.constraints, std::string(c.key));
                }
            }
            tip(c.hint);
        }
    } else {
        tip("Inspect region fitting, roof exclusions and clearance intent.");
    }
    bool remove =
        button("Remove region", "Delete this functional space. Undo restores its settings and position.");
    ImGui::SameLine();
    if (ImGui::Checkbox("Why?", &why)) {
        dirtyCanvas = true;
    }
    tip("Show decisions. Click an opening to edit its boundary or a used wall socket to inspect the "
        "supported platform. W");
    if (why) {
        section("PLANNING DECISIONS");
        for (const auto& [siteKey, assembly] : session.islands().architectureSites()) {
            for (const auto& space : assembly.plan->spaces) {
                if (space.owner != region.id) {
                    continue;
                }
                value("Effective function", space.profile);
                value("Effective plane", space.layer);
                if (!space.parent.empty()) {
                    value("Enclosing space", riot::idText(space.parent));
                }
                for (const auto& route : space.routes) {
                    value("Occupied route", riot::idText(route));
                }
            }
            for (const auto& d : assembly.plan->decisions) {
                if (d.owner != region.id ||
                    (!fieldSelection.empty() && !d.field.empty() && d.field != fieldSelection)) {
                    continue;
                }
                ImGui::TextWrapped("%s", riot::architecture::explanation(d.reason));
                value("Decision", d.reason);
                if (!d.source.empty()) {
                    value("Source", riot::idText(d.source));
                }
                if (!d.field.empty() && button(("Inspect field##" + riot::idText(d.field)).c_str(),
                                               "Select this exact generated field and inspect its roots, "
                                               "sightline and local correction.")) {
                    fieldSelection = d.field;
                    dirtyCanvas = true;
                }
            }
            for (const auto& building : assembly.plan->buildings) {
                if (building.owner == region.id) {
                    value("Assembly", riot::idText(building.id));
                    if (region.envelope) {
                        ImGui::Text("Rear plane: %.2f m", building.wallDepth);
                        for (const auto& piece : building.shell) {
                            if (piece.boundary != roomBoundary) {
                                continue;
                            }
                            const auto& flags = piece.properties;
                            ImGui::TextWrapped("%s: %s, %s%s", piece.boundary.c_str(),
                                               flags.structural ? "load-bearing" : "non-bearing",
                                               flags.physical ? "physical section" : "optical plane",
                                               flags.traversable ? ", walking surface" : "");
                            if (!piece.peer.empty()) {
                                value("Shared with", riot::idText(piece.peer));
                            }
                        }
                    }
                    for (const auto& aperture : building.openings) {
                        ImGui::TextWrapped(
                            "%s: %.2f m, %s (%s)", aperture.boundary.c_str(),
                            std::hypot(aperture.b.x - aperture.a.x, aperture.b.y - aperture.a.y),
                            aperture.glazed ? "glazed" : "open", riot::idText(aperture.peer).c_str());
                    }
                    for (const auto& contact : building.entrances) {
                        value("Connecting route", riot::idText(contact.route));
                        value("Shared physical root", riot::idText(contact.root));
                        if (!contact.receiver.empty()) {
                            value("Receiving landing", riot::idText(contact.receiver));
                        }
                    }
                    for (const auto& root : building.roots) {
                        value("Bearing", riot::idText(root.id));
                    }
                }
            }
        }
    }
    // Publish after visiting all borrowed panels and room decisions. Rebuilding can invalidate them.
    try {
        if (remove) {
            session.erase(region.id);
            selected.clear();
            fieldSelection.clear();
            kind = Kind::None;
            editName = "delete-region";
        } else if (next != region) {
            editStart = SDL_GetTicksNS();
            session.updateRegion(std::move(next));
            editName = "region-properties";
            const auto issue = roomClearanceIssue(session.document(), session.islands(), selected);
            if (!issue.empty()) {
                message = issue;
            }
        }
    } catch (const std::exception& error) {
        message = error.what();
    }
}
void LevelEditor::inspectSkins(riot::paint::PainterlyRenderer& painter) {
    const auto& library = painter.skins();
    const auto& doc = session.document();
    auto select = [&](const char* label, riot::SkinScope scope, const riot::organic::Id& owner,
                      const char* helpText) {
        const std::string name(doc.skins.local(scope, owner));
        auto current = library.skins.find(name);
        auto display = name.empty()
                           ? (scope == riot::SkinScope::Document ? "Foundry steel (default)" : "Inherit")
                       : current == library.skins.end() ? name.c_str()
                                                        : current->second.label.c_str();
        if (ImGui::BeginCombo(label, display)) {
            if (option("Inherit", "Clear this assignment. More specific choices are preserved.",
                       name.empty())) {
                session.assignSkin(scope, owner, {});
            }
            for (const auto& [id, skin] : library.skins) {
                if (option(skin.label.c_str(), "Use this registered set of finishes at the indicated scope.",
                           name == id)) {
                    session.assignSkin(scope, owner, id);
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem(label);
            tip(helpText);
        }
        if (!name.empty() && current == library.skins.end()) {
            ImGui::TextWrapped("Missing skin %s. Showing Foundry steel until the asset is restored.",
                               name.c_str());
        }
    };
    select("Document default", riot::SkinScope::Document, {},
           "Default finish across this level. Local assignments take precedence.");
    const riot::architecture::Building* room = nullptr;
    const riot::architecture::Plan* plan = nullptr;
    if (ImGui::BeginCombo("Room to inspect",
                          skinRoom.empty() ? "Choose a room" : riot::idText(skinRoom).c_str())) {
        for (const auto& [key, site] : session.islands().architectureSites()) {
            for (const auto& b : site.plan->buildings) {
                if (!b.shell.empty() &&
                    option(riot::idText(b.owner).c_str(),
                           "Inspect this supported room and its connected building.", skinRoom == b.owner)) {
                    skinRoom = b.owner;
                    skinElement.clear();
                }
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Room to inspect");
        tip("Choose a supported industrial room to inspect its inherited finishes.");
    }
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& b : site.plan->buildings) {
            if (!b.shell.empty() && (b.owner == skinRoom || (skinRoom.empty() && b.owner == selected))) {
                room = &b;
                plan = site.plan.get();
                skinRoom = b.owner;
            }
        }
    }
    if (room) {
        const auto groupOwner = riot::buildingOwners(*plan, doc.regions).at(room->owner);
        value("Building owner", riot::idText(groupOwner));
        select("Building finish", riot::SkinScope::Building, groupOwner,
               "Applies to physically adjoining rooms with no local finish.");
        select("Room finish", riot::SkinScope::Room, room->owner,
               "Override this room while preserving its element assignments.");
        auto piece = std::ranges::find(room->shell, skinElement, &riot::architecture::RoomPiece::id);
        if (ImGui::BeginCombo("Element",
                              piece == room->shell.end() ? "Choose an element" : piece->boundary.c_str())) {
            for (const auto& p : room->shell) {
                auto label = p.boundary + " (" + std::to_string(&p - room->shell.data() + 1) + ")";
                if (option(label.c_str(), "Select this individual wall interval, slab, window or lining.",
                           skinElement == p.id)) {
                    skinElement = p.id;
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem("Element");
            tip("Choose a single generated piece by boundary and section index.");
        }
        if (piece != room->shell.end()) {
            select("Element finish", riot::SkinScope::Element, piece->id,
                   "Highest priority. This override follows the stable element ID.");
            value("Effective finish", doc.skins.resolve(groupOwner, room->owner, piece->id));
        }
    }
    if (button("Reload skin assets", "Read JSON definitions and changed industrial PNGs from the active "
                                     "materials directory.")) {
        painter.reloadSkins();
        paintedRevision.reset();
        dirtyCanvas = true;
        message = painter.skins().diagnostics.empty() ? "Skin assets reloaded."
                                                      : "Reloaded with material diagnostics.";
    }
    for (const auto& diagnostic : painter.skins().diagnostics) {
        ImGui::TextWrapped("%s", diagnostic.c_str());
    }
}
} // namespace foundry
