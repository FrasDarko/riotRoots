#include "levelEditor.hpp"
#include "workspaceControls.hpp"
#include <algorithm>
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
void LevelEditor::choosePurpose(std::string& purpose) {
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
    if (why) {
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
    choosePurpose(next.purpose);
    choices("Shelter", next.openness, "Override the functional profile's normal exposure.",
            {{"auto", "Automatic", "Inherit the enclosing exposure or use the purpose default."},
             {"open", "Open", "Suppress enclosure and preserve sky above this span."},
             {"covered", "Covered", "Request a supported roof with open sides."},
             {"semi-enclosed", "Semi-open", "Close the occupied working side while exposing its frontage."},
             {"enclosed", "Enclosed", "Request enclosure and allow supported facade fields."}});
    choices("Plane", next.layer, "Set the planning depth while preserving metric gameplay geometry.",
            {{"", "Inherit", "Use the enclosing plane, or the gameplay plane at the root."},
             {"gameplay", "Gameplay", "Organize the near architectural volume behind the playable surfaces."},
             {"background-architecture", "Rear architecture",
              "Place architectural planes five metres farther back."},
             {"background", "Background", "Place architectural planes ten metres farther back."},
             {"foreground", "Foreground intent",
              "Retain a foreground mark and report its unsupported enclosure."}});
    if (ImGui::CollapsingHeader("Space constraints")) {
        tip("Control fitting and reserved space attached to this region.");
        ImGui::Checkbox("Fit nearby edges", &next.snap);
        tip("Fit each edge to a front authored surface within half a metre.");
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
    tip("Show recorded room, opening, mounting and rejection decisions. Click a field to inspect it. W");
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
                    value("Roof", riot::idText(building.id));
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
        }
    } catch (const std::exception& error) {
        message = error.what();
    }
}
} // namespace foundry
