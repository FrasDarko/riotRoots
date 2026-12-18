/// @file
/// @brief An Enter-to-commit numeric field: typing does not change the value until the number is complete.
/// @details For values where every intermediate keystroke would cost a regeneration or an undo step (a
/// level's datum, a seed). The text is locale-independent (`std::from_chars`). Call inside an ImGui
/// window on the interface thread.
///
/// @code
///   double datum = session.datum();
///   if (toolkit::inputNumber("Datum (m)", datum)) { session.setDatum(datum); }
///   double thickness = edit.thicknessM;                     // 0 shows "Auto"
///   toolkit::inputNumber("Thickness (m)", thickness, std::optional<double>{0.});
/// @endcode
#pragma once
#include <imgui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace toolkit {

/// @brief Edit a locale-independent decimal number without committing intermediate keystrokes.
/// @param label Visible label or unique ImGui ID. Keyboard focus owns the editing buffer.
/// @param value Current number, replaced only after Enter and a complete representable parse.
/// @param automatic A value shown as the word "Auto"; typing "Auto" selects it.
/// @return True when the user submits a different valid number.
template <class Number>
bool inputNumber(const char* label, Number& value, std::optional<Number> automatic = {}) {
    std::array<char, 64> buffer{};
    const auto end = buffer.data() + buffer.size() - 1;
    if (automatic && value == *automatic) {
        std::copy_n("Auto", 4, buffer.data());
    } else {
        std::to_chars(buffer.data(), end, value);
    }
    if (!ImGui::InputText(label, buffer.data(), buffer.size(),
                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
        return false;
    }
    const auto length = std::char_traits<char>::length(buffer.data());
    if (automatic && std::string_view(buffer.data(), length) == "Auto" && value != *automatic) {
        value = *automatic;
        return true;
    }
    Number next{};
    const auto [last, error] = std::from_chars(buffer.data(), buffer.data() + length, next);
    if (error != std::errc{} || last != buffer.data() + length || next == value) {
        return false;
    }
    value = next;
    return true;
}

} // namespace toolkit
