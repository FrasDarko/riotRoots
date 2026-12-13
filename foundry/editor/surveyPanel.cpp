#include "levelEditor.hpp"
#include "ui/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <imgui.h>
namespace foundry {
void LevelEditor::refreshSurvey() {
    if (surveyRevision != session.currentRevision()) {
        survey = riot::SpatialSurvey::measure(session.document(), session.islands());
        surveyRevision = session.currentRevision();
    }
}
void LevelEditor::surveyPanel(riot::Camera& camera) {
    refreshSurvey();
    const auto& doc = session.document();
    double datum = doc.foundationY;
    if (inputNumber("Datum (m)", datum)) {
        try {
            session.setFoundationY(datum);
        } catch (const std::exception& error) {
            message = error.what();
        }
    }
    tip("Set the lower survey reference elevation. Physical bearings still require explicit ground.");
    const char* layers[] = {"Regions and openness", "Mounting surfaces", "Growth candidates",
                            "Reserved and free",    "Design regions",    "Architectural decisions"};
    const char* hints[] = {"Inspect free volumes bounded by built front treads or surveyed solids.",
                           "Inspect exposed segments, outward normals and clear reach up to six metres.",
                           "Inspect soil-rooted envelopes after clearance and exclusion checks.",
                           "Inspect protected envelopes and their depth planes.",
                           "Inspect fitted design regions and effective purposes.",
                           "Inspect accepted room and infill planning decisions."};
    if (ImGui::BeginCombo("Evidence", layers[surveyLayer])) {
        for (int i = 0; i < int(std::size(layers)); ++i) {
            if (option(layers[i], hints[i], surveyLayer == i)) {
                surveyLayer = i;
                dirtyCanvas = true;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Evidence");
        tip("Choose the measured evidence drawn on the canvas.");
    }
    if (surveyLayer == 3 || surveyLayer == 4) {
        const auto& marks = surveyLayer == 3 ? survey.zones : survey.design;
        if (marks.empty()) {
            ImGui::TextWrapped("No authored envelopes in this layer.");
        }
        for (const auto& mark : marks) {
            value(riot::idText(mark.id).c_str(), mark.kind + " / " + mark.layer);
        }
        if (surveyLayer == 3) {
            ImGui::TextWrapped("Tread outlines show the first metre of clearance above built surfaces.");
            section("CONFLICTS");
            for (size_t i = 0; i < survey.conflicts.size(); ++i) {
                const auto& c = survey.conflicts[i];
                ImGui::PushID(int(i));
                value(c.planned ? "Planned conflict" : "Conflict",
                      c.effect + " / " + riot::idText(c.object) + " / " + riot::idText(c.reservation));
                if (button("Inspect reservation",
                           "Select the owning reservation or design region and focus its bounds.")) {
                    selected = c.reservation;
                    kind = std::any_of(doc.regions.begin(), doc.regions.end(),
                                       [&](const auto& r) { return r.id == selected; })
                               ? Kind::Region
                           : std::any_of(doc.authored.reservations.begin(), doc.authored.reservations.end(),
                                         [&](const auto& r) { return r.id == selected; })
                               ? Kind::Reservation
                               : Kind::None;
                    group.clear();
                    fieldSelection.clear();
                    selectedVertex.reset();
                    // File-supplied growth and mounting envelopes remain inspectable in this survey.
                    focusSelection = kind != Kind::None;
                    dirtyCanvas = true;
                    why = true;
                    fit(camera, canvasView, true);
                }
                ImGui::PopID();
            }
            for (const auto& [id, reason] : survey.unsupported) {
                value(riot::idText(id).c_str(), reason);
            }
        }
        return;
    }
    if (surveyLayer == 5) {
        for (const auto& transition : survey.transitions) {
            value("Possible transition", riot::idText(transition.from) + " / " + riot::idText(transition.to) +
                                             " (" + std::to_string(transition.openings.size()) +
                                             " clear intervals)");
        }
        for (const auto& volume : survey.groups) {
            value(volume.kind.c_str(), std::to_string(volume.members.size()) + " connected members");
        }
        for (const auto& [key, site] : session.islands().architectureSites()) {
            for (const auto& decision : site.plan->decisions) {
                value(riot::idText(decision.owner).c_str(), riot::architecture::explanation(decision.reason));
            }
        }
        return;
    }
    if (surveyLayer == 1) {
        ImGui::Text("%zu exposed faces", survey.faces.size());
        ImGuiListClipper clip;
        clip.Begin(int(survey.faces.size()), ImGui::GetTextLineHeightWithSpacing());
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& f = survey.faces[size_t(i)];
                if (f.layer == "gameplay") {
                    ImGui::Text("%s / %s   %.2f m", f.owner.c_str(), f.use.c_str(), f.clearance);
                } else {
                    ImGui::Text("%s / %s   %s", f.owner.c_str(), f.use.c_str(), f.layer.c_str());
                }
            }
        }
        return;
    }
    if (surveyLayer == 2) {
        ImGui::Text("%zu soil-rooted envelopes", survey.growth.size());
        for (const auto& g : survey.growth) {
            std::string names;
            for (const auto& type : g.compatible) {
                if (!names.empty()) {
                    names += ", ";
                }
                names += type;
            }
            value(g.owner.c_str(), names);
        }
        return;
    }
    ImGui::Text("%zu measured spaces", survey.spaces.size());
    auto current = std::find_if(survey.spaces.begin(), survey.spaces.end(),
                                [&](const auto& s) { return s.key == measuredKey; });
    if (ImGui::BeginCombo("Volume",
                          current == survey.spaces.end() ? "All" : current->classification.c_str())) {
        if (option("All", "Outline every physical free volume.")) {
            measuredKey.clear();
            dirtyCanvas = true;
        }
        size_t index = 0;
        for (const auto& s : survey.spaces) {
            const auto label = std::to_string(++index) + ". " + s.classification + " / " +
                               (s.floor.empty() ? "open below" : s.floor);
            if (option(label.c_str(),
                       "Inspect this volume's physical floor, ceiling, side openings and classification.",
                       s.key == measuredKey)) {
                measuredKey = s.key;
                dirtyCanvas = true;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Volume");
        tip("Choose a volume, or click it on the canvas with Select.");
    }
    if (current != survey.spaces.end()) {
        const auto& s = *current;
        value("Floor", s.floor.empty() ? "None" : s.floor);
        value("Ceiling", s.ceiling.empty() ? "None" : s.ceiling);
        value("Inferred", s.inferred);
        value("Sky / rain", s.sky + " / " + s.rain);
        value("Wind / daylight", s.wind + " / " + s.daylight);
        value("Visual openness", s.visual);
        value("Shelter", s.shelter);
        ImGui::Text("Minimum headroom %.2f m", s.headroom);
        ImGui::Text("Open left / right %.2f / %.2f m", s.leftOpening, s.rightOpening);
        ImGui::BeginDisabled(s.ambiguous || !doc.canClassify(s.key));
        if (ImGui::BeginCombo("Classification", s.classification.c_str())) {
            if (option("Automatic", "Remove the manual label and follow measured geometry.")) {
                session.classifySpace(s.key, "");
            }
            for (const auto& [type, hint] :
                 {std::pair{"OpenArea", "Mark this volume open to its surroundings."},
                  {"CoveredArea", "Identify a covered volume."},
                  {"SemiEnclosedArea", "Identify partial lateral enclosure."},
                  {"EnclosedArea", "Identify an enclosed volume."},
                  {"Corridor", "Identify a circulation corridor."},
                  {"VerticalShaft", "Identify a vertical shaft."},
                  {"Understructure", "Identify free space beneath a structure."},
                  {"ServiceArea", "Identify a maintenance or service space."},
                  {"TransitionArea", "Identify a transition between covers."},
                  {"UndefinedArea", "Explicitly leave this volume unclassified."}}) {
                if (option(type, hint, s.classification == type)) {
                    session.classifySpace(s.key, type);
                }
            }
            ImGui::EndCombo();
        } else {
            tip(s.ambiguous ? "This boundary identity is ambiguous."
                            : "Override the label while retaining the physical measurements.");
        }
        ImGui::EndDisabled();
    }
    for (const auto& key : survey.unresolved) {
        ImGui::PushID(key.c_str());
        value("Unresolved classification", doc.spatialOverrides.at(key));
        if (button("Release", "Remove this unresolved manual label. Undo restores it.")) {
            session.classifySpace(key, "");
        }
        if (button("Reconnect", "Assign this unresolved label to the selected measured space.",
                   current != survey.spaces.end() && !current->ambiguous && doc.canClassify(measuredKey) &&
                       !doc.spatialOverrides.contains(measuredKey),
                   "Select a uniquely identified automatic volume.")) {
            session.rebindSpace(key, measuredKey);
        }
        ImGui::PopID();
    }
}
} // namespace foundry
