#include "pages/layersPage.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>

namespace puppetworks {
namespace {
using prkos::layers::State;
using toolkit::SliderSpec;

constexpr SliderSpec riseSpec{.label = "Vertical speed",
                              .minimum = -1.5,
                              .maximum = 1.5,
                              .step = .01,
                              .hint = "up is positive; 1 is the speed a jump starts with"};
constexpr SliderSpec spinSpec{.label = "Turned over",
                              .minimum = 0,
                              .maximum = 360,
                              .step = 1,
                              .unit = "\u00b0",
                              .hint = "forward, the way she faces"};
constexpr SliderSpec phaseSpec{.label = "Phase of the stride", .minimum = 0, .maximum = 1, .step = .01};
constexpr SliderSpec speedSpec{.label = "Speed", .minimum = .5, .maximum = 9.6, .step = .1, .unit = "m/s"};
constexpr std::array<std::string_view, 3> rateLabels{"1×", "¼×", "1/10×"};
constexpr std::array<double, 3> rates{1, .25, .1};
constexpr std::array<std::string_view, 2> facingLabels{"Right", "Left"};
constexpr SliderSpec strikeSpec{.label = "From the contact",
                                .minimum = LayerBench::firstMs,
                                .maximum = LayerBench::lastMs,
                                .step = 1,
                                .unit = "ms",
                                .hint = "0 is the contact; it starts with the press"};
} // namespace

LayersPage::LayersPage(PageContext& context)
    : animation_(context.tuning->session.batter.animation), panel_(*context.tuning), bench_(animation_),
      view_(context.renderer, context.painter, *context.wardrobe) {
    view_.display.limits = false;
    view_.defaults = view_.view;
    if (context.demo) { // a strike in the middle of a salto, over and over
        bench_.controls = {
            .state = State::Tuck, .strikes = true, .strikeMs = LayerBench::firstMs, .rate = .25};
    }
}

void LayersPage::keys(const PageFrame& frame) {
    if (!frame.keyboardFree || ImGui::GetIO().WantTextInput) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        bench_.controls.playing = !bench_.controls.playing;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Period)) {
        bench_.controls.playing = true;
        bench_.frame(1. / 60 / bench_.controls.rate);
        bench_.controls.playing = false;
    }
}

void LayersPage::drivers() {
    if (!ImGui::CollapsingHeader("What she does", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    LayerControls& c = bench_.controls;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .6f);
    if (ImGui::BeginCombo("State", prkos::layers::labelOf(c.state).data())) {
        for (const State state : LayerBench::states()) {
            if (ImGui::Selectable(prkos::layers::labelOf(state).data(), state == c.state)) {
                c.state = state;
                c.spinDeg = 0;
            }
        }
        ImGui::EndCombo();
    }
    if (const auto picked = segment("facing", facingLabels, c.left ? 1 : 0)) {
        c.left = *picked == 1;
    }
    if (toggleButton(c.playing ? "Pause" : "Play", c.playing)) {
        c.playing = !c.playing;
    }
    ImGui::SameLine();
    if (const auto picked =
            segment("rate", rateLabels, int(std::ranges::find(rates, c.rate) - rates.begin()))) {
        c.rate = rates[std::size_t(*picked)];
    }
    if (c.state == State::Run) {
        toolkit::paramSlider(speedSpec, c.speedMs, 9.6);
        if (double phase = c.runPhase; toolkit::paramSlider(phaseSpec, phase, 0)) {
            bench_.setRunPhase(phase);
        }
    } else if (inAir(c.state) && !LayerBench::turnsOver(c.state)) {
        toolkit::paramSlider(riseSpec, c.risePerJump, .2);
    }
    if (toolkit::paramSlider(spinSpec, c.spinDeg, 0) && LayerBench::turnsOver(c.state)) {
        c.playing = false;
    }
}

void LayersPage::strike() {
    LayerControls& c = bench_.controls;
    if (!ImGui::CollapsingHeader("Strike", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (toggleButton("Strikes", c.strikes)) {
        c.strikes = !c.strikes;
    }
    if (!c.strikes) {
        return;
    }
    ImGui::SameLine();
    std::array<std::string_view, prkos::layers::aimCount> labels;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        labels[i] = prkos::layers::labelOf(prkos::layers::Aim(i));
    }
    if (const auto picked = segment("aim", labels, int(c.aim))) {
        c.aim = prkos::layers::Aim(*picked);
    }
    if (toolkit::paramSlider(strikeSpec, c.strikeMs, 0)) {
        c.playing = false;
    }
    if (ImGui::Button("At the contact")) {
        c.strikeMs = 0;
        c.playing = false;
    }
    hint("Drag the elbow, the hand or the bat's tip of a key over the picture.");
}

void LayersPage::frame(const PageFrame& frame) {
    keys(frame);
    bench_.frame(frame.seconds);

    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float panel = std::min(460 * u, room.x * .45f);
    const prkos::biped::Solved& her = bench_.solved();
    const double perMetre = her.unitsPerCm * 100;
    const prkos::math::Vec3 pivot = metresOf(her, her.bones[prkos::biped::Pelvis].start);
    view_.draw("##layers view", {room.x - panel - ImGui::GetStyle().ItemSpacing.x, room.y},
               {.body = &bench_.body(),
                .solved = &her,
                .bat = true,
                .pivotM = pivot,
                .followM = {bench_.walkedX() / perMetre, -1.0},
                .groundY = 0,
                .holdStill = bench_.controls.strikes && arcs_.holdsMouse()});
    if (const LayerControls& c = bench_.controls; c.strikes) {
        arcs_.draw(view_, pivot,
                   arcHandles(bench_.body(), animation_, c.aim, c.left ? -1 : 1, bench_.batSide(),
                              {bench_.walkedX() / perMetre, 0}),
                   c.strikeMs / 1000, animation_);
    }
    ImGui::SameLine();
    ImGui::BeginChild("##layers controls", {panel, room.y});
    drivers();
    strike();
    panel_.draw();
    panel_.numbers();
    view_.controls(bench_.body());
    ImGui::EndChild();
}

} // namespace puppetworks
