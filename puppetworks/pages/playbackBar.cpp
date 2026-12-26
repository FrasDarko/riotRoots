#include "pages/playbackBar.hpp"

#include "pages/pageWidgets.hpp"
#include "workbench/playback.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace puppetworks {
namespace {
constexpr std::array<std::string_view, Playback::speeds.size()> labels{"1/20×", "1/10×", "¼×",
                                                                       "½×",    "1×",    "2×"};

int speedShown(const Playback& playback) {
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (std::abs(Playback::speeds[i] - playback.speed()) < 1e-6) {
            return int(i);
        }
    }
    return -1;
}

void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", text);
    }
}
} // namespace

void playbackKeys(Playback& playback) {
    if (ImGui::GetIO().WantTextInput) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        playback.toggle();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Period)) {
        playback.step();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) {
        playback.slower();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) {
        playback.faster();
    }
}

float playbackBarHeight() {
    const ImGuiStyle& style = ImGui::GetStyle();
    return ImGui::GetFrameHeight() + 2 * style.WindowPadding.y + style.ItemSpacing.y;
}

void playbackBar(Playback& playback) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float u = ImGui::GetFontSize() / 16;
    if (ImGui::BeginChild("##playback", {0, playbackBarHeight() - style.ItemSpacing.y},
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // (one width for both words: nothing beside it moves)
        const float width = std::max(ImGui::CalcTextSize("Pause").x, ImGui::CalcTextSize("Play").x) +
                            2 * style.FramePadding.x;
        const bool paused = playback.paused();
        if (paused) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        if (ImGui::Button(paused ? "Play###pause" : "Pause###pause", {width, 0})) {
            playback.toggle();
        }
        if (paused) {
            ImGui::PopStyleColor();
        }
        tip("P");
        ImGui::SameLine();
        if (ImGui::Button("One frame")) {
            playback.step();
        }
        tip(". (1/60 s of play)");
        ImGui::SameLine(0, 24 * u);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Speed");
        ImGui::SameLine();
        const char* keys = "P pause   . one frame   Page Down / Page Up slower / faster";
        float buttons = 0;
        for (const std::string_view label : labels) {
            buttons += ImGui::CalcTextSize(label.data()).x + 2 * style.FramePadding.x + style.ItemSpacing.x;
        }
        const float room = ImGui::GetContentRegionAvail().x - buttons;
        const float words = ImGui::CalcTextSize(keys).x + 24 * u, least = 160 * u;
        const bool tells = room - words > least;
        ImGui::SetNextItemWidth(std::max(least, std::min(520 * u, tells ? room - words : room)));
        float speed = float(playback.speed());
        if (ImGui::SliderFloat("##speed", &speed, float(Playback::slowest), float(Playback::fastest), "%.2f×",
                               ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
            playback.setSpeed(std::round(double(speed) * 100) / 100);
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            playback.setSpeed(1);
        }
        tip("of every page; double click: 1×, Ctrl+click: a number");
        ImGui::SameLine();
        if (const auto picked = segment("speeds", labels, speedShown(playback))) {
            playback.setSpeed(Playback::speeds[std::size_t(*picked)]);
        }
        if (tells) {
            ImGui::SameLine(0, 24 * u);
            ImGui::TextDisabled("%s", keys);
        }
    }
    ImGui::EndChild();
}

} // namespace puppetworks
