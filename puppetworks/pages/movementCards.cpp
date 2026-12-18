#include "pages/movementCards.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;

float chartHeight(float base) {
    return base * ImGui::GetFontSize() / 16;
}

/// The row of preset buttons of a chart and its "Defaults"; each returns what was pressed.
template <class Presets, class Apply, class Reset>
bool presetRow(const Presets& presets, const char* tooltipPart, Apply&& apply, Reset&& reset) {
    bool changed = false;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        char label[48];
        std::snprintf(label, sizeof label, "%.*s##%zu", int(presets[i].label.size()), presets[i].label.data(),
                      i);
        if (ImGui::SmallButton(label)) {
            apply(i);
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            if (tooltipPart[0]) {
                ImGui::SetTooltip("%.*s (on the %s)", int(presets[i].title.size()), presets[i].title.data(),
                                  tooltipPart);
            } else {
                ImGui::SetTooltip("%.*s", int(presets[i].title.size()), presets[i].title.data());
            }
        }
    }
    const float width = ImGui::CalcTextSize("Defaults").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - width, ImGui::GetCursorPosX()));
    if (ImGui::SmallButton("Defaults")) {
        reset();
        changed = true;
    }
    return changed;
}
} // namespace

MovementCards::MovementCards(SharedTuning& shared)
    : shared_(shared), speed_(CurveChart::Kind::Speed, shared.movement),
      jump_(CurveChart::Kind::Jump, shared.movement), climb_(shared.movement) {}

void MovementCards::edited() {
    refreshModel(shared_.model(), shared_.movement);
    ++shared_.movementRevision;
}

bool MovementCards::curveEditor(CurveChart& chart, toolkit::Graph& graph, toolkit::GraphDrag& drag,
                                const char* id, const pl::Body* live) {
    MovementTuning& tuning = shared_.movement;
    bool changed = false;
    ImGui::PushID(id);
    const auto tabs = chart.tabs();
    for (int i = 0; i < int(tabs.size()); ++i) {
        if (i > 0) {
            ImGui::SameLine(0, 1);
        }
        char label[48];
        std::snprintf(label, sizeof label, "%.*s", int(tabs[std::size_t(i)].label.size()),
                      tabs[std::size_t(i)].label.data());
        if (toggleButton(label, i == chart.tab())) {
            chart.selectTab(i);
        }
    }
    {
        char shape[64];
        std::snprintf(shape, sizeof shape, "shape: %.*s", int(chart.partName().size()),
                      chart.partName().data());
        const float width = ImGui::CalcTextSize(shape).x;
        ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - width, ImGui::GetCursorPosX()));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", shape);
    }
    chart.describe(tuning, shared_.model(), live ? chart.live(*live, shared_.model()) : std::nullopt, graph);
    const toolkit::GraphEvents events =
        toolkit::graphEditor("##chart", graph, drag, ImGui::GetContentRegionAvail().x, chartHeight(170));
    if (events.grabbed) {
        chart.grab(*events.grabbed);
    }
    if (events.dragged && chart.drag(*events.dragged, events.value, tuning)) {
        changed = true;
    }
    if (events.released) {
        chart.release(tuning);
    }
    std::string part(chart.partName());
    changed |= presetRow(
        chart.presets(), part.c_str(), [&](std::size_t i) { chart.applyPreset(i, tuning); },
        [&] { chart.defaults(tuning); });
    ImGui::PopID();
    if (changed) {
        edited();
    }
    return changed;
}

bool MovementCards::speedCurve(const pl::Body* live) {
    if (!ImGui::CollapsingHeader("Speed curve", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    return curveEditor(speed_, speedGraph_, speedDrag_, "speed", live);
}

bool MovementCards::jumpCurve(const pl::Body* live) {
    if (!ImGui::CollapsingHeader("Jump curve", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    return curveEditor(jump_, jumpGraph_, jumpDrag_, "jump", live);
}

bool MovementCards::climbRhythm(const pl::Body* live, double handLead) {
    if (!ImGui::CollapsingHeader("Climb rhythm", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    MovementTuning& tuning = shared_.movement;
    bool changed = false;
    ImGui::PushID("climb");
    climb_.describe(tuning, shared_.model(), handLead, live ? climb_.live(*live, tuning) : std::nullopt,
                    climbGraph_);
    const toolkit::GraphEvents events = toolkit::graphEditor(
        "##chart", climbGraph_, climbDrag_, ImGui::GetContentRegionAvail().x, chartHeight(200));
    if (events.dragged && climb_.drag(*events.dragged, events.value, tuning, shared_.model())) {
        changed = true;
    }
    if (events.released) {
        climb_.release(tuning);
    }
    changed |= presetRow(
        pl::climbRhythmPresets(), "", [&](std::size_t i) { climb_.applyPreset(i, tuning); },
        [&] { climb_.defaults(tuning); });
    hint("The speed along the slope over one cycle (the average dashed), the feet's and the bat's swings "
         "below. Drag the average, the cycle's end, the push's peak and trough, the stance's end.");
    ImGui::PopID();
    if (changed) {
        edited();
    }
    return changed;
}

bool MovementCards::physics(double rollSpeedMs) {
    if (!ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    bool changed = false;
    bool first = true;
    for (const ParamGroup& group : paramGroups()) {
        changed |= toolkit::paramGroup(group.title, shared_.movement.params, shared_.movementDefaults.params,
                                       group.sliders, first);
        first = false;
    }
    if (changed) {
        edited();
    }
    if (summaryOf_ != shared_.movementRevision) {
        summary_ = physicsSummary(shared_.model(), rollSpeedMs);
        summaryOf_ = shared_.movementRevision;
    }
    hint(summary_.jumps);
    hint(summary_.landings);
    return changed;
}

} // namespace puppetworks
