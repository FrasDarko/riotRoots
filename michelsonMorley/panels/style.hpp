/// @file
/// @brief The window's look and the small widgets every panel uses: colours (teal for selection and time,
/// amber for warnings, red for errors, always with a glyph or text beside them), a splitter bar, a
/// button that is disabled with its reason, headings, badges and tabular numbers.
/// @details Colours follow the work order (01.2): a dark graphite ground (the toolkit's style), thin
/// separators, teal (#2ec4b6) for the active selection and the time marker. No cue is colour alone: a
/// badge carries a glyph ("!", "x", "*", "~") and its word. The interface font covers Latin-1 and general
/// punctuation only, so glyphs are plain characters.
///
/// @code
///   using namespace michelsonMorley::style;
///   heading("Parameters");
///   badge("!", "3 problems", warning);
///   if (buttonOr("Save Effect", canSave, "read only: another file uses this id")) { save(); }
///   splitter("left|centre", true, {x, y}, height, layout.left, windowWidth, .08f, .4f);
/// @endcode
#pragma once
#include <imgui.h>

#include <string>

namespace michelsonMorley::style {
inline constexpr ImU32 teal = IM_COL32(46, 196, 182, 255);
inline constexpr ImU32 tealDim = IM_COL32(46, 196, 182, 90);
inline constexpr ImU32 warning = IM_COL32(232, 163, 58, 255);
inline constexpr ImU32 error = IM_COL32(232, 82, 63, 255);
inline constexpr ImU32 good = IM_COL32(120, 200, 120, 255);
inline constexpr ImU32 faint = IM_COL32(150, 165, 170, 255);
inline constexpr ImU32 separator = IM_COL32(40, 50, 56, 255);
inline constexpr ImU32 panelGround = IM_COL32(22, 27, 30, 255);

/// @return A packed colour as ImGui's float colour.
ImVec4 toVec(ImU32 colour);

/// @brief A splitter bar at `at` (screen position), `thickness` across and `length` along. Dragging it
/// moves `share` (of `total`), held within [minShare, maxShare]; `invert` for a bar whose region lies
/// after it (dragging right or down makes the share smaller). @return Whether it moved.
bool splitter(const char* id, bool vertical, ImVec2 at, float thickness, float length, float& share,
              float total, float minShare, float maxShare, bool invert = false);
/// @brief A button that is drawn disabled, with `reason` as its tooltip, when not `enabled`.
bool buttonOr(const char* label, bool enabled, const char* reason, ImVec2 size = {0, 0});
/// @brief A checkbox likewise.
bool checkboxOr(const char* label, bool* value, bool enabled, const char* reason);
/// @brief A tooltip for the last item, also while it is disabled.
void tip(const char* text);
void tip(const std::string& text);
/// @brief A small teal heading.
void heading(const char* text);
/// @brief "glyph text" in a colour (e.g. "! 3 problems").
void badge(const char* glyph, const std::string& text, ImU32 colour);
/// @brief Text in the faint colour.
void faintText(const std::string& text);
/// @brief A wrapped line in the faint colour (explanations, reasons).
void note(const std::string& text);
/// @brief Selectable text that copies itself to the clipboard on a right click menu ("Copy").
void copyable(const char* id, const std::string& text);
/// @brief An InputText over a std::string (grows as typed). @return What ImGui::InputText returns.
bool inputString(const char* label, std::string& text, ImGuiInputTextFlags flags = 0,
                 const char* hint = nullptr);
/// @brief The same, many lines, `size` big (-1: the room left).
bool inputLines(const char* label, std::string& text, ImVec2 size, ImGuiInputTextFlags flags = 0);
} // namespace michelsonMorley::style
