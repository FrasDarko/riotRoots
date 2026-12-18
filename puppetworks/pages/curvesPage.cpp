#include "pages/curvesPage.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;
using prkos::animator::Move;

constexpr toolkit::SliderSpec styleSpec{.label = "Style",
                                        .minimum = 0,
                                        .maximum = 1,
                                        .step = 0.05,
                                        .hint = "0 measured .. 1 cartoon: follow-through and exaggeration"};
constexpr std::array<std::string_view, 3> rateLabels{"1×", "¼×", "1/10×"};
constexpr std::array<double, 3> rates{1, 0.25, 0.1};
constexpr double demoSeconds = 8.5; // the demo's run, then it starts again

const char* moveName(Move move) {
    switch (move) {
    case Move::Idle:
        return "idle";
    case Move::Gait:
        return "walk / run";
    case Move::Air:
        return "air";
    case Move::Wall:
        return "wall";
    case Move::Slide:
        return "slide";
    case Move::Roll:
        return "roll";
    case Move::Cartwheel:
        return "cartwheel";
    case Move::Climb:
        return "climb";
    }
    return "?";
}

float chartHeight(float base) {
    return base * ImGui::GetFontSize() / 16;
}

} // namespace

CurvesPage::CurvesPage(PageContext& context)
    : model_(buildModel(tuning_)), speed_(CurveChart::Kind::Speed, tuning_),
      jump_(CurveChart::Kind::Jump, tuning_), climb_(tuning_),
      view_(context.renderer, context.painter, *context.wardrobe), ground_(play_.course().outlineMetres()),
      summary_(physicsSummary(model_, play_.tuning().roll.v)), scripted_(play_.actions().set),
      demo_(play_.demo()), demoPlaying_(context.demo) {
    view_.view.zoom = 0.5; // the hill and a jump's height in the picture
    view_.display.centreOfMass = false;
    view_.defaults = view_.view;
    play_.respawn(model_);
}

void CurvesPage::edited() {
    refreshModel(model_, tuning_);
    summary_ = physicsSummary(model_, play_.tuning().roll.v);
}

void CurvesPage::run(const PageFrame& frame) {
    static const prkos::input::Devices none{};
    const prkos::input::ActionFrame* actions = nullptr;
    if (demoPlaying_) {
        if (demoSeconds_ >= demoSeconds) {
            play_.respawn(model_);
            demoSeconds_ = 0;
        }
        actions = &scripted_.update(demo_.valuesAt(demoSeconds_));
        if (!paused_) {
            demoSeconds_ += frame.seconds * rate_;
        }
    } else {
        const bool keys = frame.keyboardFree && !ImGui::GetIO().WantTextInput && frame.devices;
        actions = &play_.controls().update(keys ? *frame.devices : none);
    }
    play_.advance(paused_ ? 0 : frame.seconds * rate_, *actions, model_);
}

bool CurvesPage::playback() {
    if (!ImGui::CollapsingHeader("Movement and playback", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    toolkit::paramSlider(styleSpec, play_.styleLevel, 0.5);
    if (toggleButton(paused_ ? "Play" : "Pause", !paused_)) {
        paused_ = !paused_;
    }
    ImGui::SameLine();
    int on = -1;
    for (int i = 0; i < int(rates.size()); ++i) {
        on = std::abs(rates[std::size_t(i)] - rate_) < 1e-9 ? i : on;
    }
    if (const auto picked = segment("rate", rateLabels, on)) {
        rate_ = rates[std::size_t(*picked)];
    }
    ImGui::SameLine();
    if (toggleButton("Demo", demoPlaying_)) {
        demoPlaying_ = !demoPlaying_;
        demoSeconds_ = 0;
        play_.respawn(model_);
    }
    ImGui::SameLine();
    if (ImGui::Button("Start again")) {
        demoSeconds_ = 0;
        play_.respawn(model_);
    }
    return false;
}

bool CurvesPage::curveEditor(CurveChart& chart, toolkit::Graph& graph, toolkit::GraphDrag& drag,
                             const char* id) {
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
    chart.describe(tuning_, model_, chart.live(play_.body(), model_), graph);
    const toolkit::GraphEvents events =
        toolkit::graphEditor("##chart", graph, drag, ImGui::GetContentRegionAvail().x, chartHeight(170));
    if (events.grabbed) {
        chart.grab(*events.grabbed);
    }
    if (events.dragged && chart.drag(*events.dragged, events.value, tuning_)) {
        changed = true;
    }
    if (events.released) {
        chart.release(tuning_);
    }
    const auto presets = chart.presets();
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        char label[48];
        std::snprintf(label, sizeof label, "%.*s##%zu", int(presets[i].label.size()), presets[i].label.data(),
                      i);
        if (ImGui::SmallButton(label)) {
            chart.applyPreset(i, tuning_);
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%.*s (on the %.*s)", int(presets[i].title.size()), presets[i].title.data(),
                              int(chart.partName().size()), chart.partName().data());
        }
    }
    const float width = ImGui::CalcTextSize("Defaults").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - width, ImGui::GetCursorPosX()));
    if (ImGui::SmallButton("Defaults")) {
        chart.defaults(tuning_);
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

bool CurvesPage::climbEditor() {
    bool changed = false;
    ImGui::PushID("climb");
    climb_.describe(tuning_, model_, play_.tuning().slope.handLead, climb_.live(play_.body(), tuning_),
                    climbGraph_);
    const toolkit::GraphEvents events = toolkit::graphEditor(
        "##chart", climbGraph_, climbDrag_, ImGui::GetContentRegionAvail().x, chartHeight(200));
    if (events.dragged && climb_.drag(*events.dragged, events.value, tuning_, model_)) {
        changed = true;
    }
    if (events.released) {
        climb_.release(tuning_);
    }
    const auto presets = pl::climbRhythmPresets();
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        char label[48];
        std::snprintf(label, sizeof label, "%.*s##%zu", int(presets[i].label.size()), presets[i].label.data(),
                      i);
        if (ImGui::SmallButton(label)) {
            climb_.applyPreset(i, tuning_);
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%.*s", int(presets[i].title.size()), presets[i].title.data());
        }
    }
    const float width = ImGui::CalcTextSize("Defaults").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - width, ImGui::GetCursorPosX()));
    if (ImGui::SmallButton("Defaults")) {
        climb_.defaults(tuning_);
        changed = true;
    }
    hint("The speed along the slope over one cycle (the average dashed), the feet's and the bat's swings "
         "below. Drag the average, the cycle's end, the push's peak and trough, the stance's end.");
    ImGui::PopID();
    return changed;
}

bool CurvesPage::physics() {
    if (!ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    bool changed = false;
    bool first = true;
    for (const ParamGroup& group : paramGroups()) {
        changed |= toolkit::paramGroup(group.title, tuning_.params, defaults_.params, group.sliders, first);
        first = false;
    }
    hint(summary_.jumps);
    hint(summary_.landings);
    return changed;
}

void CurvesPage::heads(ImVec2 at, ImVec2 size) {
    const prkos::animator::Frame* frame = play_.frame();
    if (!frame) {
        return;
    }
    const pl::Body& body = play_.body();
    const double perMetre = pl::unitsPerMetre;
    char line[160];
    char slope[32] = "";
    if (body.climb) {
        std::snprintf(slope, sizeof slope, " at %.0f°", body.climb->angleDeg);
    }
    std::snprintf(line, sizeof line, "%s%s   %.1f m/s   x %.1f m%s", moveName(frame->move), slope,
                  std::hypot(body.velocity.x, body.velocity.y) / perMetre, body.position.x / perMetre,
                  demoPlaying_ ? "   demo" : "");
    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 text = ImGui::CalcTextSize(line);
    const ImVec2 corner{at.x + size.x - text.x - 18 * u, at.y + 8 * u};
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({corner.x - 8 * u, corner.y - 5 * u},
                        {corner.x + text.x + 8 * u, corner.y + text.y + 5 * u}, IM_COL32(30, 42, 50, 232),
                        6 * u);
    list->AddText(corner, IM_COL32(207, 216, 220, 255), line);
}

void CurvesPage::frame(const PageFrame& frame) {
    run(frame);

    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float charts = std::min(450 * u, room.x * 0.34f);
    const float panel = std::min(390 * u, room.x * 0.28f);
    bool changed = false;

    ImGui::BeginChild("##charts", {charts, room.y});
    playback();
    if (ImGui::CollapsingHeader("Speed curve", ImGuiTreeNodeFlags_DefaultOpen)) {
        changed |= curveEditor(speed_, speedGraph_, speedDrag_, "speed");
    }
    if (ImGui::CollapsingHeader("Jump curve", ImGuiTreeNodeFlags_DefaultOpen)) {
        changed |= curveEditor(jump_, jumpGraph_, jumpDrag_, "jump");
    }
    if (ImGui::CollapsingHeader("Climb rhythm", ImGuiTreeNodeFlags_DefaultOpen)) {
        changed |= climbEditor();
    }
    ImGui::EndChild();

    ImGui::SameLine();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size{std::max(room.x - charts - panel - 2 * spacing, 8.f), room.y};
    if (const prkos::animator::Frame* f = play_.frame()) {
        const prkos::biped::Solved& solved = f->solved;
        const prkos::math::Vec3 pelvis = metresOf(solved, solved.bones[prkos::biped::Pelvis].start);
        // The view keeps the ground under her 0.8 m above its bottom edge, and follows her up when she is
        // higher than that shows.
        const double groundM = play_.course().topAt(play_.body().position.x) / pl::unitsPerMetre;
        const double target = std::min(groundM - 1.8, pelvis.y + 1.2);
        followY_ += (target - followY_) * (1 - std::exp(-5 * std::max(frame.seconds, 0.0)));
        view_.draw("##curves view", size,
                   {.body = &play_.rig(),
                    .solved = &solved,
                    .bat = true,
                    .pivotM = pelvis,
                    .followM = {pelvis.x, followY_},
                    .groundY = play_.course().topAt(play_.body().position.x),
                    .groundM = ground_});
        heads(at, size);
    } else {
        ImGui::Dummy(size);
    }

    ImGui::SameLine();
    ImGui::BeginChild("##physics", {panel, room.y});
    changed |= physics();
    view_.controls(play_.rig());
    if (ImGui::CollapsingHeader("Keys", ImGuiTreeNodeFlags_DefaultOpen)) {
        hint("Left / right or A D: run; hold Shift: walk; Space, Z, K or up / W: jump; hold down or S: "
             "crouch; "
             "C: front aerial; J or X: the bat swing (hold to wind up, release to strike; aim with up / "
             "down); "
             "R: back to the start. A gamepad's stick and buttons work too.");
        hint("Falling at the hill's face, press toward it: she climbs it on all fours; over its top she "
             "slides "
             "or rolls down the far side.");
    }
    ImGui::EndChild();

    if (changed) {
        edited();
    }
}

} // namespace puppetworks
