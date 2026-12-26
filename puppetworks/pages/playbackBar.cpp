#include "pages/playbackBar.hpp"

#include "pages/pageWidgets.hpp"
#include "workbench/movementExporter.hpp"
#include "workbench/playback.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace puppetworks {
namespace {
constexpr ImVec4 good{0.91f, 0.64f, 0.23f, 1}, bad{1, .6f, .48f, 1};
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

void playbackBar(Playback& playback, MovementExporter& exporter, const SharedTuning& tuning) {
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
        // At the right end, whatever the page: the export, and what became of it in place of the keys.
        const char* exports = "Export as default";
        const float exportWidth = ImGui::CalcTextSize(exports).x + 2 * style.FramePadding.x;
        const bool told = !exporter.message().empty();
        const char* keys =
            told ? exporter.message().c_str() : "P pause   . one frame   Page Down / Page Up slower / faster";
        float buttons = 0;
        for (const std::string_view label : labels) {
            buttons += ImGui::CalcTextSize(label.data()).x + 2 * style.FramePadding.x + style.ItemSpacing.x;
        }
        const float room = ImGui::GetContentRegionAvail().x - buttons - exportWidth - 24 * u;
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
            if (told) {
                ImGui::TextColored(exporter.failed() ? bad : good, "%s", keys);
            } else {
                ImGui::TextDisabled("%s", keys);
            }
        }
        ImGui::SameLine(ImGui::GetWindowWidth() - style.WindowPadding.x - exportWidth);
        ImGui::BeginDisabled(exporter.running());
        if (ImGui::Button(exports)) {
            exporter.start(tuning);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip(
                "Her movement, swing and animation as they are now, on all pages, become what the "
                "game, Foundry and Puppetworks start with.\n%s\nThe former default is kept in "
                "backups there. Not in it: the seed kinds and the Crawler's body.%s%s",
                exporter.folder().string().c_str(), told ? "\n\n" : "", exporter.message().c_str());
        }
    }
    ImGui::EndChild();
}

} // namespace puppetworks
