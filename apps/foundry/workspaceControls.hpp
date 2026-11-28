/// @file
/// @brief Shared contextual Foundry controls. Call inside an active ImGui window on the editor thread.
#pragma once
#include <string>
namespace foundry {
/// @brief Expose the last visible item's window coordinates to the F12 interaction trace.
void traceItem(const char* label);
/// @brief Explain the preceding item on pointer hover or keyboard focus, including disabled controls.
void tip(const char* text);
/// @return Whether a contextual button was activated. The optional disabled message explains its
/// prerequisite.
bool button(const char* label, const char* hint, bool enabled = true, const char* disabled = nullptr);
/// @brief Start an inspector section within the current panel.
void section(const char* title);
/// @brief Display a read-only property and its wrapped value.
void value(const char* label, const std::string& content);
/// @return Whether a selectable option with its own contextual explanation was activated.
bool option(const char* label, const char* hint, bool selected = false);
} // namespace foundry
