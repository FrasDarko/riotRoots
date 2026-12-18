#include "toolkit/paramPanel.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace toolkit {
namespace {

constexpr ImU32 changedColour = IM_COL32(232, 163, 58, 255); // the interface's accent, #e8a33a

/// @brief The slider's printf format: "%.2f m/s", a '%' of the unit escaped.
void sliderFormat(char (&out)[48], const SliderSpec& spec) {
    int n = std::snprintf(out, sizeof out, "%%.%df", std::clamp(decimalsOf(spec), 0, 9));
    if (spec.unit.empty()) {
        return;
    }
    const bool tight = spec.unit.starts_with("°") || spec.unit.starts_with('%');
    if (!tight && n + 1 < int(sizeof out)) {
        out[n++] = ' ';
    }
    for (const char c : spec.unit) {
        if (n + 2 >= int(sizeof out)) {
            break;
        }
        if (c == '%') {
            out[n++] = '%';
        }
        out[n++] = c;
    }
    out[n] = 0;
}

/// @brief A circular arrow, the reset button's face.
void drawResetIcon(ImDrawList* draw, ImVec2 centre, float radius, ImU32 colour, float thickness) {
    constexpr float pi = std::numbers::pi_v<float>;
    const float from = -0.35f * pi;
    const float to = 1.25f * pi;
    draw->PathArcTo(centre, radius, from, to, 16);
    draw->PathStroke(colour, 0, thickness);
    // The arrowhead at the arc's start, pointing along the arc backwards (anticlockwise on screen).
    const ImVec2 tip{centre.x + radius * std::cos(from), centre.y + radius * std::sin(from)};
    const ImVec2 along{-std::sin(from), std::cos(from)};
    const ImVec2 out{std::cos(from), std::sin(from)};
    const float size = radius * 0.75f;
    draw->AddTriangleFilled({tip.x - along.x * size, tip.y - along.y * size},
                            {tip.x + out.x * size * 0.6f + along.x * size * 0.2f,
                             tip.y + out.y * size * 0.6f + along.y * size * 0.2f},
                            {tip.x - out.x * size * 0.6f + along.x * size * 0.2f,
                             tip.y - out.y * size * 0.6f + along.y * size * 0.2f},
                            colour);
}

} // namespace

bool paramSlider(const SliderSpec& spec, double& shown, double shownDefault) {
    ImGui::PushID(spec.label.data(), spec.label.data() + spec.label.size());
    const ImGuiStyle& style = ImGui::GetStyle();
    const float scale = ImGui::GetFontSize() / 16.f;
    const float frame = ImGui::GetFrameHeight();
    const float available = ImGui::GetContentRegionAvail().x;
    const float markWidth = 10 * scale;
    const float resetWidth = frame;
    const float labelWidth = std::clamp(available * 0.38f, 60 * scale, 170 * scale);
    const float sliderWidth =
        std::max(available - markWidth - labelWidth - resetWidth - 2 * style.ItemInnerSpacing.x, 40 * scale);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const bool changed = differs(spec, shown, shownDefault);

    if (changed) {
        draw->AddCircleFilled({start.x + markWidth * 0.45f, start.y + frame * 0.5f}, 2.6f * scale,
                              changedColour);
    }
    ImGui::SetCursorScreenPos({start.x + markWidth, start.y});
    ImGui::AlignTextToFramePadding();
    ImGui::PushClipRect({start.x + markWidth, start.y},
                        {start.x + markWidth + labelWidth - style.ItemInnerSpacing.x, start.y + frame}, true);
    ImGui::TextUnformatted(spec.label.data(), spec.label.data() + spec.label.size());
    ImGui::PopClipRect();
    if (!spec.hint.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%.*s", int(spec.hint.size()), spec.hint.data());
    }

    ImGui::SameLine();
    ImGui::SetCursorScreenPos({start.x + markWidth + labelWidth, start.y});
    ImGui::SetNextItemWidth(sliderWidth);
    char format[48];
    sliderFormat(format, spec);
    const double low = std::min(spec.minimum, spec.maximum);
    const double high = std::max(spec.minimum, spec.maximum);
    double value = shown;
    bool result = false;
    if (ImGui::SliderScalar("##value", ImGuiDataType_Double, &value, &low, &high, format,
                            ImGuiSliderFlags_AlwaysClamp)) {
        value = stepped(spec, value);
        if (value != shown) {
            shown = value;
            result = true;
        }
    }

    ImGui::SameLine(0, style.ItemInnerSpacing.x);
    if (changed) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##reset", {resetWidth, frame})) {
            shown = shownDefault;
            result = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        drawResetIcon(draw, {at.x + resetWidth * 0.5f, at.y + frame * 0.5f}, 5.f * scale,
                      hovered ? ImGui::GetColorU32(ImGuiCol_Text) : changedColour, 1.6f * scale);
        if (hovered) {
            const std::string text = formatValue(spec, shownDefault);
            ImGui::SetTooltip("Reset to %s", text.c_str());
        }
    } else {
        ImGui::Dummy({resetWidth, frame});
    }
    ImGui::PopID();
    return result;
}

bool beginParamGroup(std::string_view title, int changed, bool defaultOpen) {
    char text[160];
    if (changed > 0) {
        std::snprintf(text, sizeof text, "%.*s  ·  %d changed###%.*s", int(title.size()), title.data(),
                      changed, int(title.size()), title.data());
    } else {
        std::snprintf(text, sizeof text, "%.*s###%.*s", int(title.size()), title.data(), int(title.size()),
                      title.data());
    }
    const bool open = ImGui::CollapsingHeader(text, defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    if (open) {
        ImGui::PushID(title.data(), title.data() + title.size());
    }
    return open;
}

bool paramGroupDefaults(int changed) {
    const float width = ImGui::CalcTextSize("Defaults").x + 2 * ImGui::GetStyle().FramePadding.x;
    const float available = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(available - width, 0.f));
    ImGui::BeginDisabled(changed == 0);
    const bool pressed = ImGui::SmallButton("Defaults");
    ImGui::EndDisabled();
    return pressed;
}

void endParamGroup() {
    ImGui::PopID();
    ImGui::Spacing();
}

} // namespace toolkit
