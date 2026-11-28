#include "levelEditor.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
namespace {
constexpr ImVec4 brass{.94f, .73f, .40f, 1}, muted{.62f, .70f, .69f, 1};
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
struct ToolInfo {
    const char* name;
    const char* key;
    const char* hint;
};
constexpr ToolInfo tools[] = {
    {"Select", "V",
     "Select a deck, mount, reservation edge or functional space. Drag a deck vertex or room edge to "
     "reshape it. Shift+click cycles spaces under the pointer, including rear rooms. V"},
    {"Surface", "P",
     "Click two or more vertices from left to right for a flat or sloped gameplay surface. Enter commits. "
     "Escape cancels. P"},
    {"Mount", "A",
     "Click a physical bearing below a deck. Only reachable mounts can support construction. A"},
    {"Reserve", "R", "Drag two opposite corners to protect a rectangular metric area from construction. R"},
    {"Region", "B",
     "Drag opposite corners to define a functional room in metres. Select its interior to move it or drag "
     "its edges and corners to resize. B"}};
void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_NoNavOverride) ||
        (ImGui::GetIO().NavVisible && ImGui::IsItemFocused())) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}
bool button(const char* label, const char* hint, bool enabled = true, const char* disabled = nullptr) {
    ImGui::BeginDisabled(!enabled);
    bool clicked = ImGui::Button(label);
    ImGui::EndDisabled();
    tip(!enabled && disabled ? disabled : hint);
    return clicked;
}
void section(const char* title) {
    ImGui::Spacing();
    ImGui::TextColored(brass, "%s", title);
    ImGui::Separator();
}
void value(const char* label, const std::string& content) {
    ImGui::TextColored(muted, "%s", label);
    ImGui::SameLine();
    ImGui::TextWrapped("%s", content.c_str());
}
bool option(const char* label, const char* hint, bool selected = false) {
    bool picked = ImGui::Selectable(label, selected);
    tip(hint);
    return picked;
}
} // namespace
void LevelEditor::canvasInput(riot::Camera& camera, riot::PixelPoint cursor, float scale, bool hovered) {
    const auto& io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0) {
        camera.zoomAt(cursor, io.MouseWheel, canvasView);
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        panning = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        panning = false;
    }
    if (panning) {
        camera.pan(canvasView.toPixels(io.MouseDelta.x, io.MouseDelta.y), canvasView);
    }
    const auto point = camera.unproject(cursor, canvasView);
    if (dragging || (hovered && !draft.empty() && tool == Tool::Surface)) {
        dirtyCanvas |= pointer.x != point.x || pointer.y != point.y;
    }
    pointer = point;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        editStart = SDL_GetTicksNS();
        switch (tool) {
        case Tool::Select:
            cancelGesture();
            selectAt(point, 9 * scale / camera.pixelsPerMeter(canvasView), io.KeyShift);
            break;
        case Tool::Surface:
            if (draft.empty() || point.x - draft.back().x >= riot::minimumPointSpacingM) {
                draft.push_back(point);
                dirtyCanvas = true;
                message = "Enter finishes the surface.";
            } else {
                message = "Place the next vertex farther right.";
            }
            break;
        case Tool::Anchor:
            session.addAnchor(point);
            selected = session.document().authored.anchors.back().id;
            kind = Kind::Anchor;
            editName = "anchor";
            message = "Structural mount placed.";
            break;
        case Tool::Region:
        case Tool::Reserve:
            origin = point;
            dragging = true;
            dirtyCanvas = true;
            break;
        }
    }
    if (dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        // A gesture released over a panel never commits an edit behind the interface.
        dragging = false;
        dirtyCanvas = true;
        if (hovered) {
            editStart = SDL_GetTicksNS();
            if (tool == Tool::Select && std::hypot(pointer.x - origin.x, pointer.y - origin.y) > 1e-8) {
                if (kind == Kind::Surface) {
                    session.reshape(selected, preview());
                } else if (kind == Kind::Region) {
                    for (auto region : session.document().regions) {
                        if (region.id == selected) {
                            region.bounds = regionPreview(region.bounds);
                            session.updateRegion(std::move(region));
                            break;
                        }
                    }
                } else {
                    session.translate(selected, {pointer.x - origin.x, pointer.y - origin.y});
                }
                editName = "reshape";
                message = "Element updated.";
            } else if (tool == Tool::Region) {
                selected = session.addRegion({std::min(origin.x, point.x), std::max(origin.x, point.x),
                                              std::min(origin.y, point.y), std::max(origin.y, point.y)});
                kind = Kind::Region;
                fieldSelection.clear();
                focusSelection = true;
                inspector = true;
                editName = "region";
                message = "Functional region created.";
            } else if (tool == Tool::Reserve) {
                session.reserve({std::min(origin.x, point.x), std::max(origin.x, point.x),
                                 std::min(origin.y, point.y), std::max(origin.y, point.y)});
                selected = session.document().authored.reservations.back().id;
                kind = Kind::Reservation;
                editName = "reserve";
                message = "Reservation added.";
            }
        }
        cancelGesture();
    }
}
void LevelEditor::shortcuts(riot::Camera& camera, bool hovered) {
    // Text and modal navigation belong entirely to ImGui. Tab remains available for keyboard focus.
    if (ImGui::GetIO().WantTextInput || prompt != Prompt::None || help || !confirmation.empty() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        return;
    }
    const auto& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        action(SDLK_F2, camera, io.KeyShift);
        return;
    }
    if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        action(SDLK_Y, camera);
        return;
    }
    const std::pair<ImGuiKey, SDL_Keycode> keys[] = {
        {ImGuiKey_V, SDLK_V},           {ImGuiKey_P, SDLK_P},          {ImGuiKey_A, SDLK_A},
        {ImGuiKey_B, SDLK_B},           {ImGuiKey_R, SDLK_R},          {ImGuiKey_W, SDLK_W},
        {ImGuiKey_F1, SDLK_F1},         {ImGuiKey_N, SDLK_N},          {ImGuiKey_O, SDLK_O},
        {ImGuiKey_F2, SDLK_F2},         {ImGuiKey_S, SDLK_S},          {ImGuiKey_Z, SDLK_Z},
        {ImGuiKey_Y, SDLK_Y},           {ImGuiKey_M, SDLK_M},          {ImGuiKey_L, SDLK_L},
        {ImGuiKey_G, SDLK_G},           {ImGuiKey_H, SDLK_H},          {ImGuiKey_Home, SDLK_HOME},
        {ImGuiKey_Delete, SDLK_DELETE}, {ImGuiKey_Escape, SDLK_ESCAPE}};
    for (const auto& [key, command] : keys) {
        if (ImGui::IsKeyPressed(key, false)) {
            ImGui::SetNavCursorVisible(false);
            action(command, camera, io.KeyShift);
            return;
        }
    }
    if (hovered && !io.NavVisible && tool == Tool::Surface && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        action(SDLK_RETURN, camera);
    }
    if (hovered && !io.NavVisible) {
        auto dx =
            int(ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_RightArrow));
        auto dy = int(ImGui::IsKeyPressed(ImGuiKey_UpArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_DownArrow));
        if (dx || dy) {
            camera.pan(canvasView.toPixels(40 * dx, 40 * dy), canvasView);
        }
    }
}
void LevelEditor::inspectRegion(const riot::architecture::Region& region) {
    auto next = region;
    std::optional<std::pair<riot::organic::Id, std::string>> correction;
    section("FUNCTIONAL SPACE");
    value("ID", riot::idText(region.id));
    const auto b = region.bounds;
    ImGui::Text("Size   %.2f x %.2f m", b.right - b.left, b.bottom - b.top);
    struct Choice {
        const char* key;
        const char* label;
        const char* hint;
    };
    auto choices = [&](const char* label, std::string& current, const char* hint,
                       std::initializer_list<Choice> list) {
        const auto match =
            std::find_if(list.begin(), list.end(), [&](const auto& c) { return current == c.key; });
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4.5f);
        if (ImGui::BeginCombo(label, match == list.end() ? current.c_str() : match->label)) {
            for (const auto& c : list) {
                if (option(c.label, c.hint, current == c.key)) {
                    current = c.key;
                }
            }
            ImGui::EndCombo();
        } else {
            tip(hint);
        }
    };
    choices("Purpose", next.purpose, "Choose the function used to organize this metric region.",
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
             {Choice{"keep-open", "Keep sky open", "Protect the column of sky above the marked extent."},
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
                for (const auto& p : building.panels) {
                    if (p.room != region.id || p.id != fieldSelection) {
                        continue;
                    }
                    section("SELECTED FIELD");
                    value("Field", riot::idText(p.id));
                    value("Function", p.role);
                    value("Opening clearance", p.daylightEligible ? "At least 2.1 m wide and 3.2 m high"
                                                                  : "Below opening minimum");
                    value("Route crossing",
                          p.crossing ? "Entrance threshold found" : "No crossing at the field edges");
                    value("Attached to", riot::idText(p.mount));
                    value("Faces", riot::idText(p.target));
                    for (const auto& root : p.roots) {
                        value("Root", riot::idText(root));
                    }
                }
            }
        }
        if (!fieldSelection.empty()) {
            auto saved = session.document().fieldCorrections.find(fieldSelection);
            std::string original = saved == session.document().fieldCorrections.end() ? "" : saved->second,
                        role = original;
            const bool editable = session.document().canCorrectField(fieldSelection);
            if (!editable) {
                ImGui::TextWrapped("The source uses a different correction format for this field.");
            }
            ImGui::BeginDisabled(!editable);
            choices("Field", role,
                    "Override the selected field while respecting span and support requirements.",
                    {{"", "Auto", "Restore scored automatic selection."},
                     {"glass", "Glass", "Request a transmissive mounted window."},
                     {"solid", "Solid", "Request a supported wall."},
                     {"portal", "Portal", "Request a clear access opening."},
                     {"niche", "Niche", "Request a recessed closed seat."}});
            ImGui::EndDisabled();
            if (role != original) {
                correction.emplace(fieldSelection, role);
            }
            if (button("Show all fields",
                       "Clear the field filter and show decisions for the whole functional region.")) {
                fieldSelection.clear();
                dirtyCanvas = true;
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
        } else if (correction) {
            editStart = SDL_GetTicksNS();
            session.correctField(correction->first, correction->second);
            editName = "field-correction";
        }
    } catch (const std::exception& error) {
        message = error.what();
    }
}
void LevelEditor::inspect(riot::Camera& camera) {
    ImGui::PushFont(ui.title());
    ImGui::TextUnformatted("Inspector");
    ImGui::PopFont();
    ImGui::Spacing();
    bool remove = false;
    std::optional<riot::organic::Id> clearCorrection;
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
            if (region == doc.regions.end()) {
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
                        value("Plane",
                              setting != doc.settings.end() && setting->second.rear ? "Rear" : "Front");
                    } else if (mount != doc.authored.anchors.end()) {
                        ImGui::Text("Position   %.2f, %.2f m", mount->position.x, mount->position.y);
                    } else {
                        const auto layer = doc.reservationLayers.find(selected);
                        value("Layer", layer == doc.reservationLayers.end() ? "gameplay" : layer->second);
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
                if (!doc.fieldCorrections.empty()) {
                    bool show = ImGui::CollapsingHeader("Saved field corrections");
                    tip("Inspect persistent local field choices, including corrections whose original field "
                        "is absent.");
                    if (show) {
                        for (const auto& [id, role] : doc.fieldCorrections) {
                            ImGui::PushID(riot::idText(id).c_str());
                            value("Field", riot::idText(id));
                            value("Requested", role);
                            bool applied = false;
                            for (const auto& [key, site] : session.islands().architectureSites()) {
                                for (const auto& h : site.plan->buildings) {
                                    for (const auto& p : h.panels) {
                                        applied |= p.id == id && p.role == role;
                                    }
                                }
                            }
                            if (!applied) {
                                ImGui::TextWrapped("No eligible field matches this saved correction.");
                            }
                            if (button("Restore automatic",
                                       "Remove this saved local choice. Undo restores it.")) {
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
    if (clearCorrection) {
        editStart = SDL_GetTicksNS();
        session.correctField(*clearCorrection, "");
        editName = "field-correction";
    }
    if (remove) {
        action(SDLK_DELETE, camera);
    }
    focusSelection = false;
}
void LevelEditor::dialogs(riot::Camera& camera) {
    if (showConfirmation) {
        ImGui::OpenPopup("Unsaved changes");
        showConfirmation = false;
    }
    const auto center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(420.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Save your document before continuing, or discard its unsaved changes.");
        if (button("Keep editing", "Return to the current document and keep all edits.") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            confirmation.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (button("Discard changes",
                   "Continue with the requested action and discard this document's unsaved edits.")) {
            auto request = confirmation;
            ImGui::CloseCurrentPopup();
            if (request == "Close") {
                closeApproved = true;
                confirmation.clear();
            } else {
                action(request == "New" ? SDLK_N : SDLK_O, camera);
            }
        }
        ImGui::EndPopup();
    }
    const char* dialogTitle = prompt == Prompt::Open   ? "Open level###Document input"
                              : prompt == Prompt::Seed ? "Procedural seed###Document input"
                                                       : "Save level as###Document input";
    if (showPrompt) {
        ImGui::OpenPopup(dialogTitle);
        showPrompt = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(470.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (ImGui::BeginPopupModal(dialogTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool seed = prompt == Prompt::Seed;
        ImGui::TextUnformatted(seed ? "Unsigned 32-bit seed" : "Foundry document path");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        const bool enter =
            ImGui::InputText(seed ? "##seed" : "##path", &input,
                             ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        tip(seed ? "Enter a whole number from 0 to 4294967295. Enter applies it."
                 : "Enter the full or relative path of a Foundry JSON document. Enter confirms.");
        if (button(seed                     ? "Apply"
                   : prompt == Prompt::Open ? "Open"
                                            : "Save",
                   seed ? "Apply this generation seed." : "Confirm the current file path.", !input.empty(),
                   "Enter a value first.") ||
            (enter && !input.empty())) {
            try {
                editStart = SDL_GetTicksNS();
                accept(camera);
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& ex) {
                message = ex.what();
            }
        }
        ImGui::SameLine();
        if (button("Cancel", "Close this dialog and keep the document. Escape") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            prompt = Prompt::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::EndPopup();
    }
    if (help && !ImGui::IsPopupOpen("Foundry help")) {
        ImGui::OpenPopup("Foundry help");
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints(
        {0, 0}, {ImGui::GetIO().DisplaySize.x - 20.f, ImGui::GetIO().DisplaySize.y - 20.f});
    if (ImGui::BeginPopupModal("Foundry help", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25);
        for (const auto& t : tools) {
            ImGui::TextColored(brass, "%s   %s", t.key, t.name);
            ImGui::TextWrapped("%s", t.hint);
        }
        ImGui::TextWrapped(
            "Middle-drag or arrow keys over the canvas pan. Wheel zooms around the pointer. "
            "Home fits the document. Tab moves focus between controls and shows help; Space activates them.");
        ImGui::TextWrapped("Undo requires an earlier edit. Redo requires an undone edit. Finish requires two "
                           "surface vertices. Material and light options require supported GPU paint. A file "
                           "path or unsigned seed is required to confirm its dialog.");
        ImGui::PopTextWrapPos();
        if (button("Close help", "Return to the workspace. F1 or Escape") ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            (!ImGui::IsWindowAppearing() && ImGui::IsKeyPressed(ImGuiKey_F1, false))) {
            help = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
void LevelEditor::paintCanvas(Graphics& graphics, const riot::Camera& camera, float scale) {
    const auto revision = session.currentRevision();
    const bool mapsReady = renderStats.pending && graphics.materialRenderer()->hasReadyMaps();
    repainted = dirtyCanvas || mapsReady || paintedRevision != revision || lastScale != scale ||
                lastCamera.zoom != camera.zoom || lastCamera.center.x != camera.center.x ||
                lastCamera.center.y != camera.center.y;
    sceneMs = 0;
    if (!repainted) {
        return;
    }
    const auto start = SDL_GetTicksNS();
    auto* renderer = graphics.drawTarget();
    checkSdl(SDL_SetRenderTarget(renderer, canvas.get()), "Select cached editing canvas");
    drawCanvas(graphics, camera, canvasView, scale);
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore editor backbuffer");
    lastCamera = camera;
    lastScale = scale;
    paintedRevision = revision;
    dirtyCanvas = false;
    sceneMs = double(SDL_GetTicksNS() - start) / 1e6;
}
void LevelEditor::workspace(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view,
                            float scale) {
    auto& io = ImGui::GetIO();
    float u = ui.scale();
    materialAvailable = graphics.materialRenderer() && session.document().versions.assets == "slikarski-c-1";
    const bool compact = io.DisplaySize.x <= 690 * u;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("Foundry workspace", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(ui.title());
    ImGui::TextColored(brass, "Foundry");
    ImGui::PopFont();
    ImGui::SameLine(0, 17 * u);
    if (ImGui::Button("File")) {
        ImGui::OpenPopup("File actions");
    }
    tip("Create, open or save a version 3 level document.");
    if (ImGui::BeginPopup("File actions")) {
        if (option("New level    N", "Start an empty metric level. Unsaved work requires confirmation. N")) {
            action(SDLK_N, camera);
        }
        if (option("Open...    Ctrl+O", "Open a version 3 Foundry document. Ctrl+O")) {
            action(SDLK_O, camera);
        }
        if (option("Save    Ctrl+S",
                   "Write authored data and preserved fields to the current file. Ctrl+S")) {
            action(SDLK_F2, camera);
        }
        if (option("Save as...    Shift+F2", "Choose a new path for this document. Shift+F2")) {
            action(SDLK_F2, camera, true);
        }
        if (compact) {
            ImGui::Separator();
            if (button("Undo", "Restore the previous authored revision. Ctrl+Z", session.canUndo(),
                       "There is no earlier edit to undo.")) {
                action(SDLK_Z, camera);
            }
            if (button("Redo", "Restore the next undone revision. Ctrl+Shift+Z", session.canRedo(),
                       "There is no undone edit to restore.")) {
                action(SDLK_Y, camera);
            }
        }
        ImGui::EndPopup();
    }
    if (!compact) {
        ImGui::SameLine();
        if (button("Undo", "Restore the previous authored revision. Ctrl+Z", session.canUndo(),
                   "There is no earlier edit to undo.")) {
            action(SDLK_Z, camera);
        }
        ImGui::SameLine();
        if (button("Redo", "Restore the next undone revision. Ctrl+Shift+Z", session.canRedo(),
                   "There is no undone edit to restore.")) {
            action(SDLK_Y, camera);
        }
    }
    ImGui::SameLine(0, 14 * u);
    const auto filename = file.empty() ? std::string("Untitled level") : file.filename().string();
    const float end = io.DisplaySize.x - 120 * u;
    ImGui::PushClipRect(
        ImGui::GetCursorScreenPos(),
        {std::max(end, ImGui::GetCursorScreenPos().x), ImGui::GetCursorScreenPos().y + 28 * u}, true);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s%s", filename.c_str(), session.dirty() ? "  *" : "");
    ImGui::PopClipRect();
    ImGui::SameLine(end);
    if (button("Save", "Save this document. Choose a path on the first save. Ctrl+S")) {
        action(SDLK_F2, camera);
    }
    ImGui::SameLine();
    if (button("Help", "Open the tool and navigation guide. F1")) {
        help = true;
    }
    ImGui::Separator();
    for (int i = 0; i < int(std::size(tools)); ++i) {
        if (i) {
            ImGui::SameLine();
        }
        const bool active = int(tool) == i;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{.24f, .34f, .32f, 1});
            ImGui::PushStyleColor(ImGuiCol_Text, brass);
        }
        if (button(tools[i].name, tools[i].hint)) {
            constexpr SDL_Keycode keys[] = {SDLK_V, SDLK_P, SDLK_A, SDLK_R, SDLK_B};
            action(keys[i], camera);
        }
        if (active) {
            ImGui::PopStyleColor(2);
        }
    }
    if (ImGui::GetContentRegionAvail().x > 0 && io.DisplaySize.x >= 485 * u) {
        ImGui::SameLine();
    }
    if (tool == Tool::Surface) {
        if (button("Finish", "Commit the drafted surface. Enter", draft.size() >= 2,
                   "Place at least two vertices from left to right.")) {
            action(SDLK_RETURN, camera);
        }
        ImGui::SameLine();
    }
    if (button("Fit", "Fit all authored surfaces, mounts and reservations into the canvas. Home")) {
        action(SDLK_HOME, camera);
    }
    ImGui::SameLine();
    if (button("Inspector", "Show or hide authored properties, Why? decisions and display options.")) {
        inspector = !inspector;
    }
    const auto avail = ImGui::GetContentRegionAvail();
    const float sidebar = inspector ? std::min(255 * u, avail.x * .40f) : 0;
    const float width = std::max(1.f, avail.x - sidebar - (inspector ? ImGui::GetStyle().ItemSpacing.x : 0));
    const float height = std::max(1.f, avail.y - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.y);
    auto pos = ImGui::GetCursorScreenPos();
    const riot::Viewport next{std::max(1, int(std::lround(width))), std::max(1, int(std::lround(height))),
                              std::max(1, int(std::lround(width * view.pixelWidth / view.windowWidth))),
                              std::max(1, int(std::lround(height * view.pixelHeight / view.windowHeight)))};
    if (!canvas || canvasView.pixelWidth != next.pixelWidth || canvasView.pixelHeight != next.pixelHeight) {
        SdlOwner<SDL_Texture, SDL_DestroyTexture> replacement(
            SDL_CreateTexture(graphics.drawTarget(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                              next.pixelWidth, next.pixelHeight));
        checkSdl(bool(replacement), "Allocate editing canvas");
        canvas = std::move(replacement);
        dirtyCanvas = true;
    }
    canvasView = next;
    if (needsFit) {
        fit(camera, canvasView);
        needsFit = false;
    }
    // The ImGui item owns hit testing, including popup occlusion. Translate logical mouse
    // coordinates to this canvas's drawable pixels before applying any metric transform.
    ImGui::InvisibleButton("Metric authoring canvas", {width, height},
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    auto cursor = canvasView.toPixels(io.MousePos.x - pos.x, io.MousePos.y - pos.y);
    try {
        canvasInput(camera, cursor, scale, hovered);
        shortcuts(camera, hovered);
    } catch (const std::exception& ex) {
        cancelGesture();
        message = ex.what();
    }
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(canvas.get()), pos,
                                         {pos.x + width, pos.y + height});
    if (session.document().authored.paths.empty() && session.document().regions.empty() && draft.empty() &&
        tool == Tool::Select) {
        const char* hint = "Choose Surface to draw a level";
        const auto size = ImGui::CalcTextSize(hint);
        ImGui::GetWindowDrawList()->AddText({pos.x + (width - size.x) * .5f, pos.y + height * .44f},
                                            IM_COL32(174, 195, 190, 255), hint);
    }
    if (inspector) {
        ImGui::SameLine();
        ImGui::BeginChild("Context inspector", {sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        inspect(camera);
        ImGui::EndChild();
    }
    // The footer stays visible while the inspector scrolls. A live grid scale is useful for
    // placement even when material and guide overlays are disabled.
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(brass, "%s", session.dirty() ? "Modified" : file.empty() ? "Untitled" : "Saved");
    ImGui::SameLine();
    ImGui::TextDisabled("|  %.1f px/m", camera.pixelsPerMeter(canvasView));
    ImGui::SameLine();
    ImGui::TextUnformatted(message.c_str());
    dialogs(camera);
    paintCanvas(graphics, camera, scale);
    // ImGui composites text at the current font density. Cache only visible label positions
    // with the canvas so a tooltip refresh never revisits the procedural structures.
    auto* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(pos, {pos.x + width, pos.y + height}, true);
    for (const auto& [pixel, reason] : rejectionLabels) {
        const ImVec2 labelPosition{pos.x + float(pixel.x) * width / canvasView.pixelWidth,
                                   pos.y + float(pixel.y) * height / canvasView.pixelHeight + 5 * u};
        drawList->AddText(labelPosition, IM_COL32(255, 164, 138, 255), reason);
    }
    drawList->PopClipRect();
    ImGui::End();
}
void LevelEditor::draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& windowView,
                       float displayScale) {
    auto start = SDL_GetTicksNS();
    ui.begin(float(windowView.pixelHeight) / windowView.windowHeight, displayScale);
    workspace(graphics, camera, windowView, displayScale);
    color(graphics.drawTarget(), {22, 27, 29, 255});
    checkSdl(SDL_RenderClear(graphics.drawTarget()), "Clear workspace");
    ui.finish();
    uiMs = double(SDL_GetTicksNS() - start) / 1e6 - sceneMs;
}
} // namespace foundry
