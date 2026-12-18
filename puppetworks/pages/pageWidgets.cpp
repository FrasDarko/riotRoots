#include "pages/pageWidgets.hpp"

#include <imgui.h>

namespace puppetworks {
namespace {
constexpr ImVec4 accent{0.91f, 0.64f, 0.23f, 1}; // #e8a33a, the prototype's accent
constexpr ImVec4 accentHovered{0.96f, 0.72f, 0.33f, 1};
constexpr ImVec4 onText{0.11f, 0.11f, 0.11f, 1};
} // namespace

bool toggleButton(const char* label, bool on) {
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accentHovered);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, accent);
        ImGui::PushStyleColor(ImGuiCol_Text, onText);
    }
    const bool pressed = ImGui::Button(label);
    if (on) {
        ImGui::PopStyleColor(4);
    }
    return pressed;
}

std::optional<int> segment(const char* id, std::span<const std::string_view> labels, int on) {
    std::optional<int> picked;
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {1, ImGui::GetStyle().ItemSpacing.y});
    for (int i = 0; i < int(labels.size()); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        ImGui::PushID(i);
        char label[64];
        const std::string_view text = labels[std::size_t(i)];
        const int n = int(text.size() < sizeof label - 1 ? text.size() : sizeof label - 1);
        text.copy(label, std::size_t(n));
        label[n] = 0;
        if (toggleButton(label, i == on)) {
            picked = i;
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return picked;
}

const char* moveName(prkos::animator::Move move) {
    switch (move) {
    case prkos::animator::Move::Idle:
        return "idle";
    case prkos::animator::Move::Gait:
        return "walk / run";
    case prkos::animator::Move::Air:
        return "air";
    case prkos::animator::Move::Wall:
        return "wall";
    case prkos::animator::Move::Slide:
        return "slide";
    case prkos::animator::Move::Roll:
        return "roll";
    case prkos::animator::Move::Cartwheel:
        return "cartwheel";
    case prkos::animator::Move::Climb:
        return "climb";
    }
    return "?";
}

void hint(std::string_view text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

} // namespace puppetworks
