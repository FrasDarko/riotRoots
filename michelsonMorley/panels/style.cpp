#include "panels/style.hpp"

#include <algorithm>

namespace michelsonMorley::style {
ImVec4 toVec(ImU32 colour) {
    return ImGui::ColorConvertU32ToFloat4(colour);
}

bool splitter(const char* id, bool vertical, ImVec2 at, float thickness, float length, float& share,
              float total, float minShare, float maxShare, bool invert) {
    const ImVec2 size = vertical ? ImVec2{thickness, length} : ImVec2{length, thickness};
    ImGui::SetCursorScreenPos(at);
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    if (hovered || held) {
        ImGui::SetMouseCursor(vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 centreA =
        vertical ? ImVec2{at.x + thickness * .5f, at.y} : ImVec2{at.x, at.y + thickness * .5f};
    const ImVec2 centreB = vertical ? ImVec2{centreA.x, at.y + length} : ImVec2{at.x + length, centreA.y};
    draw->AddLine(centreA, centreB, held ? teal : hovered ? tealDim : separator, held ? 2.f : 1.f);
    if (!held || total <= 0) {
        return false;
    }
    const float delta = (vertical ? ImGui::GetIO().MouseDelta.x : ImGui::GetIO().MouseDelta.y) / total;
    if (delta == 0) {
        return false;
    }
    share = std::clamp(share + (invert ? -delta : delta), minShare, maxShare);
    return true;
}

void tip(const char* text) {
    // ForTooltip includes disabled items (the style's default), so a disabled control still says why.
    if (text && *text && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void tip(const std::string& text) {
    tip(text.c_str());
}

bool buttonOr(const char* label, bool enabled, const char* reason, ImVec2 size) {
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::Button(label, size);
    ImGui::EndDisabled();
    if (!enabled) {
        tip(reason);
    }
    return pressed && enabled;
}

bool checkboxOr(const char* label, bool* value, bool enabled, const char* reason) {
    ImGui::BeginDisabled(!enabled);
    const bool changed = ImGui::Checkbox(label, value);
    ImGui::EndDisabled();
    if (!enabled) {
        tip(reason);
    }
    return changed && enabled;
}

void heading(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, teal);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

void badge(const char* glyph, const std::string& text, ImU32 colour) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::Text("%s %s", glyph, text.c_str());
    ImGui::PopStyleColor();
}

void faintText(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, faint);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

void note(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, faint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

void copyable(const char* id, const std::string& text) {
    ImGui::PushID(id);
    ImGui::TextUnformatted(text.c_str());
    if (ImGui::BeginPopupContextItem("copy")) {
        if (ImGui::MenuItem("Copy")) {
            ImGui::SetClipboardText(text.c_str());
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

namespace {
int growString(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(std::size_t(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}
} // namespace

bool inputString(const char* label, std::string& text, ImGuiInputTextFlags flags, const char* hint) {
    flags |= ImGuiInputTextFlags_CallbackResize;
    return hint ? ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1, flags, growString,
                                           &text)
                : ImGui::InputText(label, text.data(), text.capacity() + 1, flags, growString, &text);
}

bool inputLines(const char* label, std::string& text, ImVec2 size, ImGuiInputTextFlags flags) {
    flags |= ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputTextMultiline(label, text.data(), text.capacity() + 1, size, flags, growString, &text);
}
} // namespace michelsonMorley::style
