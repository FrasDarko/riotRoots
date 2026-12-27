#include "pages/layersPage.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"
#include "workbench/playback.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace puppetworks {
namespace {
using prkos::layers::State;
using toolkit::SliderSpec;

constexpr SliderSpec riseSpec{.label = "Vertical speed",
                              .minimum = -1.5,
                              .maximum = 1.5,
                              .step = .01,
                              .hint = "up is positive; 1 is the speed a jump starts with"};
constexpr SliderSpec alongSpec{.label = "Speed along",
                               .minimum = -1,
                               .maximum = 1,
                               .step = .01,
                               .hint =
                                   "to the right is positive; 1 is a full run. A change of it throws her off "
                                   "balance"};
constexpr SliderSpec spinSpec{.label = "Turned over",
                              .minimum = 0,
                              .maximum = 360,
                              .step = 1,
                              .unit = "\u00b0",
                              .hint = "forward, the way she faces"};
constexpr SliderSpec leapSpec{.label = "Onto the wall",
                              .minimum = 0,
                              .maximum = 1,
                              .step = .01,
                              .hint = "0 where she begins to turn and to reach for it, 1 at the wall"};
constexpr SliderSpec phaseSpec{.label = "Phase of the stride", .minimum = 0, .maximum = 1, .step = .01};
constexpr SliderSpec speedSpec{.label = "Speed", .minimum = .5, .maximum = 9.6, .step = .1, .unit = "m/s"};
constexpr std::array<std::string_view, 2> facingLabels{"Right", "Left"};
constexpr SliderSpec strikeSpec{.label = "From the contact",
                                .minimum = LayerBench::firstMs,
                                .maximum = LayerBench::lastMs,
                                .step = 1,
                                .unit = "ms",
                                .hint = "0 is the contact; it starts with the press"};
} // namespace

LayersPage::LayersPage(PageContext& context)
    : playback_(*context.playback), animation_(context.tuning->session.batter.animation),
      panel_(*context.tuning), bench_(animation_),
      view_(context.renderer, context.painter, *context.wardrobe) {
    view_.display.limits = false;
    view_.defaults = view_.view;
    if (context.demo) { // a strike in the middle of a salto, over and over
        bench_.controls = {.state = State::Tuck, .strikes = true, .strikeMs = LayerBench::firstMs};
    }
    const std::string path =
        context.strip.empty() ? (std::filesystem::current_path() / "strip.png").string() : context.strip;
    std::snprintf(stripPath_, sizeof stripPath_, "%s", path.c_str());
    if (!context.strip.empty()) {
        strip_.emplace(animation_, bench_.controls);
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
                c.spinDeg = c.leap = 0;
            }
        }
        ImGui::EndCombo();
    }
    if (const auto picked = segment("facing", facingLabels, c.left ? 1 : 0)) {
        c.left = *picked == 1;
    }
    if (c.state == State::Run) {
        toolkit::paramSlider(speedSpec, c.speedMs, 9.6);
        if (double phase = c.runPhase; toolkit::paramSlider(phaseSpec, phase, 0)) {
            bench_.setRunPhase(phase);
            playback_.pause();
        }
    } else if (c.state == State::Leap) {
        if (toolkit::paramSlider(leapSpec, c.leap, 0)) {
            playback_.pause();
        }
    } else if (inAir(c.state) && !LayerBench::turnsOver(c.state)) {
        toolkit::paramSlider(riseSpec, c.risePerJump, .2);
        toolkit::paramSlider(alongSpec, c.alongPerRun, 0);
        if (toggleButton("From wall to wall", c.betweenWalls)) {
            c.betweenWalls = !c.betweenWalls;
        }
        ImGui::SameLine();
    }
    if (c.state == State::Leap || (inAir(c.state) && !LayerBench::turnsOver(c.state))) {
        if (toggleButton("Other arm and leg first", c.leapsOther)) {
            c.leapsOther = !c.leapsOther;
        }
    }
    if (toolkit::paramSlider(spinSpec, c.spinDeg, 0) && LayerBench::turnsOver(c.state)) {
        playback_.pause();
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
        playback_.pause();
    }
    if (ImGui::Button("At the contact")) {
        c.strikeMs = 0;
        playback_.pause();
    }
    hint("Drag the elbow, the hand or the bat's tip of a key over the picture.");
}

void LayersPage::strip() {
    if (!ImGui::CollapsingHeader("Strip")) {
        return;
    }
    ImGui::BeginDisabled(strip_.has_value());
    if (ImGui::Button("Save 12 pictures")) {
        strip_.emplace(animation_, bench_.controls);
    }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##strip path", stripPath_, sizeof stripPath_);
    hint(stripMessage_.empty() ? "Shaded, and below that as black silhouettes: a strike from its press on, "
                                 "a stride, a turn over, a jump by its vertical speed."
                               : stripMessage_);
}

void LayersPage::show(const LayerBench& shown, ImVec2 size, bool alone) {
    const prkos::biped::Solved& her = shown.solved();
    const double perMetre = her.unitsPerCm * 100;
    // Off the ground beside the wall she slides down; its top is out of the picture.
    std::vector<prkos::math::Vec2> outline;
    if (const auto wall = shown.wallX()) {
        constexpr double farM = 60, topM = -30, floorM = 3;
        const double at = *wall / perMetre;
        outline =
            at > 0 ? std::vector<prkos::math::Vec2>{{-farM, floorM}, {at, floorM}, {at, topM}, {farM, topM}}
                   : std::vector<prkos::math::Vec2>{{-farM, topM}, {at, topM}, {at, floorM}, {farM, floorM}};
    }
    view_.draw("##layers view", size,
               {.body = &shown.body(),
                .solved = &her,
                .bat = true,
                .pivotM = metresOf(her, her.bones[prkos::biped::Pelvis].start),
                .followM = {shown.walkedX() / perMetre, -1.0},
                .groundY = 0,
                .holdStill = bench_.controls.strikes && arcs_.holdsMouse(),
                .groundM = outline,
                .alone = alone});
}

/// The picture just drawn into the sheet; after the last one the file.
void LayersPage::takeStrip() {
    try {
        sheet_.set(strip_->picture(), LayerStrip::pictures, view_.photograph().get(),
                   strip_->bench().controls.strikes && strip_->picture() == LayerStrip::contactPicture);
        if (strip_->next()) {
            return;
        }
        sheet_.save(stripPath_);
        stripMessage_ = std::string("wrote ") + stripPath_;
        std::printf("%s\n", stripMessage_.c_str());
    } catch (const std::exception& error) {
        stripMessage_ = error.what();
        std::fprintf(stderr, "puppetworks: %s\n", error.what());
    }
    strip_.reset();
}

void LayersPage::frame(const PageFrame& frame) {
    if (frame.keyboardFree && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        playback_.toggle();
    }
    bench_.controls.playing = playback_.runs();
    bench_.frame(playback_.seconds());

    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float panel = std::min(460 * u, room.x * .45f);
    show(strip_ ? strip_->bench() : bench_, {room.x - panel - ImGui::GetStyle().ItemSpacing.x, room.y},
         strip_.has_value());
    const prkos::biped::Solved& her = bench_.solved();
    const double perMetre = her.unitsPerCm * 100;
    const prkos::math::Vec3 pivot = metresOf(her, her.bones[prkos::biped::Pelvis].start);
    if (strip_) {
        takeStrip();
    } else if (const LayerControls& c = bench_.controls; c.strikes) {
        arcs_.draw(view_, pivot,
                   arcHandles(bench_.body(), animation_, c.aim, c.left ? -1 : 1, bench_.batSide(),
                              {bench_.walkedX() / perMetre, 0}),
                   c.strikeMs / 1000, animation_);
    }
    ImGui::SameLine();
    ImGui::BeginChild("##layers controls", {panel, room.y});
    drivers();
    strike();
    strip();
    panel_.draw(&bench_.costs());
    panel_.numbers();
    view_.controls(bench_.body());
    ImGui::EndChild();
}

} // namespace puppetworks
