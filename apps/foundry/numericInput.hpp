/// @file
/// @brief Enter-to-commit numeric fields shared by the Foundry inspectors.
#pragma once
#include <array>
#include <charconv>
#include <imgui.h>
#include <string>
namespace foundry {
/// @brief Edit a locale-independent decimal number without committing intermediate keystrokes.
/// @param label Visible label or unique ImGui ID. Keyboard focus owns the editing buffer.
/// @param value Current number, replaced only after Enter and a complete representable parse.
/// @return True when the user submits a different valid number.
template <class Number> bool inputNumber(const char* label, Number& value) {
    std::array<char, 64> buffer{};
    const auto end = buffer.data() + buffer.size() - 1;
    std::to_chars(buffer.data(), end, value);
    if (!ImGui::InputText(label, buffer.data(), buffer.size(),
                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
        return false;
    }
    const auto length = std::char_traits<char>::length(buffer.data());
    Number next{};
    const auto [last, error] = std::from_chars(buffer.data(), buffer.data() + length, next);
    if (error != std::errc{} || last != buffer.data() + length || next == value) {
        return false;
    }
    value = next;
    return true;
}
} // namespace foundry
