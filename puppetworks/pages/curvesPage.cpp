#include "pages/curvesPage.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"
#include "workbench/playback.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;
using prkos::animator::Move;

constexpr toolkit::SliderSpec styleSpec{
    .label = "Style",
    .minimum = 0,
    .maximum = 1,
    .step = 0.05,
    .hint = "0 measured .. 1 cartoon. Stride, climb, bat swing and follow-through."};
constexpr double demoSeconds = 8.5; // the demo's run, then it starts again

} // namespace

CurvesPage::CurvesPage(PageContext& context)
    : playback_(*context.playback), shared_(*context.tuning), cards_(shared_),
      view_(context.renderer, context.painter, *context.wardrobe), ground_(play_.course().outlineMetres()),
      scripted_(play_.actions().set), demo_(play_.demo()), demoPlaying_(context.demo) {
    view_.view.zoom = 0.5; // the hill and a jump's height in the picture
    view_.display.centreOfMass = false;
    view_.defaults = view_.view;
    play_.respawn(shared_.model());
}

void CurvesPage::run(const PageFrame& frame) {
    static const prkos::input::Devices none{};
    const prkos::input::ActionFrame* actions = nullptr;
    if (demoPlaying_) {
        if (demoSeconds_ >= demoSeconds) {
            play_.respawn(shared_.model());
            demoSeconds_ = 0;
        }
        actions = &scripted_.update(demo_.valuesAt(demoSeconds_));
        demoSeconds_ += playback_.seconds();
    } else {
        const bool keys = frame.keyboardFree && !ImGui::GetIO().WantTextInput && frame.devices;
        actions = &play_.controls().update(keys ? *frame.devices : none);
    }
    play_.advance(playback_.seconds(), *actions, shared_.model());
}

void CurvesPage::movement() {
    if (!ImGui::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    toolkit::paramSlider(styleSpec, play_.styleLevel, 0.5);
    if (toggleButton("Demo", demoPlaying_)) {
        demoPlaying_ = !demoPlaying_;
        demoSeconds_ = 0;
        play_.respawn(shared_.model());
    }
    ImGui::SameLine();
    if (ImGui::Button("Start again")) {
        demoSeconds_ = 0;
        play_.respawn(shared_.model());
    }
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

    ImGui::BeginChild("##charts", {charts, room.y});
    movement();
    cards_.speedCurve(&play_.body());
    cards_.jumpCurve(&play_.body());
    cards_.climbRhythm(&play_.body(), play_.tuning().slope.handLead);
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
    cards_.physics(play_.tuning().roll.v);
    view_.controls(play_.rig());
    if (ImGui::CollapsingHeader("Keys", ImGuiTreeNodeFlags_DefaultOpen)) {
        hint("Left / right or A D: run; hold Shift: walk; Space, Z, K or up / W: jump; hold down or S: "
             "crouch; "
             "C: front aerial; J or X: the bat swing (aim with up / down); "
             "R: back to the start. A gamepad's stick and buttons work too.");
        hint("Falling at the hill's face, press toward it: she climbs it on all fours; over its top she "
             "slides "
             "or rolls down the far side.");
    }
    ImGui::EndChild();
}

} // namespace puppetworks
