#include "pages/rigPage.hpp"

#include "pages/pageWidgets.hpp"
#include "toolkit/paramPanel.hpp"

#include "prkos/motion/rig/skeleton.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace {
namespace biped = prkos::biped;
using toolkit::SliderSpec;

constexpr SliderSpec exertionSpec{.label = "Exertion",
                                  .minimum = 0,
                                  .maximum = 1,
                                  .step = 0.05,
                                  .hint = "0 rested .. 1 right after a sprint (breathing)"};
constexpr SliderSpec speedSpec{.label = "Speed", .minimum = 0.3, .maximum = 10, .step = 0.1, .unit = "m/s"};
constexpr SliderSpec accelerationSpec{
    .label = "at", .minimum = 1, .maximum = 20, .step = 0.5, .unit = "m/s²", .hint = "Accelerate and Brake"};
constexpr SliderSpec turnSpec{.label = "Turn in", .minimum = 0.1, .maximum = 0.4, .step = 0.01, .unit = "s"};
constexpr SliderSpec facingSpec{.label = "Facing",
                                .minimum = -180,
                                .maximum = 0,
                                .step = 1,
                                .unit = "°",
                                .hint = "0 right, -90 toward the viewer, -180 left"};
constexpr SliderSpec styleSpec{
    .label = "Style", .minimum = 0, .maximum = 1, .step = 0.05, .hint = "0 measured .. 1 cartoon"};
constexpr SliderSpec pelvisSpec{.label = "pelvis", .minimum = 0, .maximum = 40, .step = 1, .unit = "°"};
constexpr SliderSpec chestSpec{.label = "chest", .minimum = 0, .maximum = 40, .step = 1, .unit = "°"};
constexpr SliderSpec headSpec{.label = "head", .minimum = 0, .maximum = 40, .step = 1, .unit = "°"};
constexpr SliderSpec lookAheadSpec{.label = "ahead", .minimum = -2, .maximum = 6, .step = 0.1, .unit = "m"};
constexpr SliderSpec lookUpSpec{
    .label = "above the ground", .minimum = 0, .maximum = 4, .step = 0.1, .unit = "m"};

constexpr std::array<std::string_view, 3> modeLabels{"Pose", "Idle", "Walk / run"};
constexpr std::array<std::string_view, 4> speedLabels{"Walk", "Jog", "Run", "Sprint"};
constexpr std::array<double, 4> speeds{1.4, 3.5, 6, 9};
constexpr std::array<std::string_view, 3> facingLabels{"Right", "Camera", "Left"};
constexpr std::array<double, 3> facings{0, -90, -180};
constexpr std::array<std::string_view, 3> styleLabels{"Measured", "Action", "Cartoon"};
constexpr std::array<double, 3> styles{0, 0.5, 1};
constexpr std::array<std::string_view, 3> rateLabels{"1×", "¼×", "1/10×"};
constexpr std::array<double, 3> rates{1, 0.25, 0.1};

template <std::size_t n> int indexOf(const std::array<double, n>& values, double value) {
    for (std::size_t i = 0; i < n; ++i) {
        if (std::abs(values[i] - value) < 1e-6) {
            return int(i);
        }
    }
    return -1;
}

/// A slider row over a member, the default given.
bool slider(const SliderSpec& spec, double& value, double fallback) {
    return toolkit::paramSlider(spec, value, fallback);
}

} // namespace

RigPage::RigPage(PageContext& context)
    : view_(context.renderer, context.painter, *context.wardrobe), poses_(biped::poseNames()),
      checks_(bodyChecks()) {
    view_.display.limits = false;
    view_.defaults = view_.view;
    // The gait's quality over five terrains takes a fraction of a second: a worker's, not the frame's.
    quality_ = std::async(std::launch::async, [body = bench_.body(), tuning = bench_.tuning()] {
        return qualityChecks(body, tuning);
    });
}

void RigPage::keys(const PageFrame& frame) {
    if (!frame.keyboardFree || ImGui::GetIO().WantTextInput) {
        return;
    }
    RigControls& c = bench_.controls;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        c.playing = !c.playing;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Period)) {
        bench_.step();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) {
        bench_.turn();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        bench_.setSpeed(std::min(10.0, std::round((bench_.currentSpeedMs() + 0.5) * 10) / 10));
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        bench_.setSpeed(std::max(0.3, std::round((bench_.currentSpeedMs() - 0.5) * 10) / 10));
    }
    const std::array<std::pair<ImGuiKey, RigMode>, 3> modes{
        {{ImGuiKey_1, RigMode::Pose}, {ImGuiKey_2, RigMode::Idle}, {ImGuiKey_3, RigMode::Gait}}};
    for (const auto& [key, mode] : modes) {
        if (ImGui::IsKeyPressed(key, false)) {
            bench_.setMode(mode);
        }
    }
}

bool RigPage::animation() {
    if (!ImGui::CollapsingHeader("Animation", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    RigControls& c = bench_.controls;
    bool edited = false;
    if (const auto picked = segment("mode", modeLabels, int(c.mode))) {
        bench_.setMode(RigMode(*picked));
    }
    switch (c.mode) {
    case RigMode::Pose: {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
        if (ImGui::BeginCombo("Pose", c.poseName.c_str())) {
            for (const std::string& p : poses_) {
                if (ImGui::Selectable(p.c_str(), p == c.poseName)) {
                    bench_.loadPose(p);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset joints")) {
            bench_.resetJoints();
        }
        hint("The joint editor below changes the pose.");
        break;
    }
    case RigMode::Idle:
        edited |= slider(exertionSpec, c.exertion, 0);
        break;
    case RigMode::Gait: {
        if (const auto picked = segment("speed", speedLabels, indexOf(speeds, c.speedMs))) {
            bench_.setSpeed(speeds[std::size_t(*picked)]);
        }
        double speed = c.speedMs;
        if (slider(speedSpec, speed, 1.4)) {
            bench_.setSpeed(speed);
        }
        if (ImGui::Button("Accelerate to speed")) {
            bench_.accelerate();
        }
        ImGui::SameLine();
        if (ImGui::Button("Brake")) {
            bench_.brake();
        }
        slider(accelerationSpec, c.accelerationMs2, 6);
        break;
    }
    }
    return edited;
}

bool RigPage::facingAndStyle() {
    if (!ImGui::CollapsingHeader("Facing and style", ImGuiTreeNodeFlags_DefaultOpen)) {
        return false;
    }
    RigControls& c = bench_.controls;
    bool edited = false;
    if (const auto picked = segment("facing", facingLabels,
                                    bench_.turning() ? -1 : indexOf(facings, std::round(c.facingDeg)))) {
        bench_.setFacing(facings[std::size_t(*picked)]);
    }
    ImGui::SameLine();
    if (ImGui::Button("Turn")) {
        bench_.turn();
    }
    slider(turnSpec, c.turnSeconds, 0.2);
    double facing = c.facingDeg;
    if (slider(facingSpec, facing, 0)) {
        bench_.setFacing(facing);
    }
    if (const auto picked = segment("style", styleLabels, indexOf(styles, c.style))) {
        c.style = styles[std::size_t(*picked)];
        edited = true;
    }
    edited |= slider(styleSpec, c.style, 0.5);
    hint("Style: follow-through, succession and exaggeration of the upper body; the feet stay exact.");
    return edited;
}

void RigPage::playback() {
    if (!ImGui::CollapsingHeader("Playback", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    RigControls& c = bench_.controls;
    if (toggleButton(c.playing ? "Pause" : "Play", c.playing)) {
        c.playing = !c.playing;
    }
    ImGui::SameLine();
    if (ImGui::Button("Step >")) {
        bench_.step();
    }
    ImGui::SameLine();
    if (const auto picked = segment("rate", rateLabels, indexOf(rates, c.rate))) {
        c.rate = rates[std::size_t(*picked)];
    }
    for (const std::string& line : bench_.status()) {
        ImGui::TextUnformatted(line.c_str());
    }
    hint("Keys: Space pause, . step, Up / Down speed, T turn, 1 2 3 animation.");
}

bool RigPage::advanced() {
    if (!ImGui::CollapsingHeader("Advanced: camera cheat, limits, look")) {
        return false;
    }
    RigControls& c = bench_.controls;
    bool edited = false;
    hint("Body turned toward the camera:");
    edited |= slider(pelvisSpec, c.cheat.pelvis, 10);
    edited |= slider(chestSpec, c.cheat.chest, 20);
    edited |= slider(headSpec, c.cheat.head, 25);
    edited |= ImGui::Checkbox("joint limits", &c.limits);
    ImGui::SameLine();
    edited |= ImGui::Checkbox("clavicle rhythm", &c.rhythm);
    ImGui::SameLine();
    edited |= ImGui::Checkbox("look at a point", &c.look);
    if (c.look) {
        edited |= slider(lookAheadSpec, c.lookAtM.x, 1.5);
        edited |= slider(lookUpSpec, c.lookAtM.y, 1.6);
    }
    return edited;
}

void RigPage::selfTests() {
    using namespace std::chrono_literals;
    if (quality_.valid() && quality_.wait_for(0s) == std::future_status::ready) {
        for (Check& c : quality_.get()) {
            checks_.push_back(std::move(c));
        }
    }
    int passed = 0, judged = 0, measured = 0;
    for (const Check& c : checks_) {
        if (c.measure) {
            ++measured;
        } else {
            ++judged;
            passed += c.ok ? 1 : 0;
        }
    }
    char title[128];
    std::snprintf(title, sizeof title, "Self test: %d / %d pass, %d measured%s###selftest", passed, judged,
                  measured, quality_.valid() ? " (measuring the gait...)" : "");
    if (!ImGui::CollapsingHeader(title)) {
        return;
    }
    ImGui::PushTextWrapPos(0);
    for (const Check& c : checks_) {
        const ImVec4 colour = c.measure ? ImVec4{.6f, .8f, .95f, 1}
                              : c.ok    ? ImVec4{.61f, .89f, .61f, 1}
                                        : ImVec4{1, .48f, .42f, 1};
        ImGui::TextColored(colour, "%s", c.measure ? "MEAS" : c.ok ? "OK  " : "FAIL");
        ImGui::SameLine();
        ImGui::Text("%s  %s", c.name.c_str(), c.info.c_str());
    }
    ImGui::PopTextWrapPos();
}

bool RigPage::jointEditor() {
    if (!ImGui::CollapsingHeader("Joint editor (pose)")) {
        return false;
    }
    hint("A change puts the animation into Pose. Click a joint's name to show its range in the view.");
    const prkos::rig::Skeleton& skeleton = bench_.body().skeleton();
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg;
    if (!ImGui::BeginTable("joints", 4, flags)) {
        return false;
    }
    ImGui::TableSetupColumn("joint", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 1);
    ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch, 1);
    ImGui::TableSetupColumn("t", ImGuiTableColumnFlags_WidthStretch, 1);
    ImGui::TableHeadersRow();
    for (const prkos::rig::Bone& b : skeleton.bones()) {
        if (!b.dof || b.free) {
            continue;
        }
        ImGui::PushID(b.index);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable(b.id.c_str(), view_.display.selectedBone == b.index && view_.display.limits)) {
            view_.display.selectedBone = b.index;
            view_.display.limits = true;
        }
        const prkos::rig::Dof& d = *b.dof;
        const std::array<std::pair<double, double>, 3> ranges{
            {{d.a.minDeg, d.a.maxDeg}, {d.b.minDeg, d.b.maxDeg}, {d.t.minDeg, d.t.maxDeg}}};
        const prkos::rig::JointParams p = bench_.joints()[std::size_t(b.index)];
        const std::array<double, 3> values{p.x, p.y, p.z};
        for (int i = 0; i < 3; ++i) {
            ImGui::TableNextColumn();
            const auto [low, high] = ranges[std::size_t(i)];
            if (low == high) {
                continue;
            }
            double value = values[std::size_t(i)];
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::SliderScalar("##v", ImGuiDataType_Double, &value, &low, &high, "%.0f°")) {
                bench_.setJoint(b.index, i, std::round(value));
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::SetTooltip("%s %c (%.0f .. %.0f)", b.id.c_str(), "abt"[i], low, high);
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    return false;
}

void RigPage::frame(const PageFrame& frame) {
    keys(frame);
    bench_.frame(frame.seconds);

    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float panel = std::min(440 * u, room.x * 0.45f);

    const biped::Solved& solved = bench_.solved();
    const double perMetre = solved.unitsPerCm * 100;
    const prkos::math::Vec3 pelvis = metresOf(solved, solved.bones[biped::Pelvis].start);
    view_.draw("##rig view", {room.x - panel - spacing, room.y},
               {.body = &bench_.body(),
                .solved = &solved,
                .bat = true,
                .pivotM = pelvis,
                .followM = {bench_.walkedX() / perMetre, -1.0},
                .groundY = 0});
    ImGui::SameLine();
    ImGui::BeginChild("##rig controls", {panel, room.y});
    bool edited = animation();
    edited |= facingAndStyle();
    playback();
    edited |= advanced();
    view_.controls(bench_.body());
    selfTests();
    edited |= jointEditor();
    ImGui::EndChild();
    if (edited) {
        bench_.changed();
    }
}

} // namespace puppetworks
