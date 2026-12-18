/// @file
/// @brief Small widgets the pages share: a row of buttons of which one is on (the prototype's segmented
/// buttons), a hint line, and a card heading.
///
/// @code
///   static constexpr std::array<std::string_view, 3> modes{"Pose", "Idle", "Walk / run"};
///   if (const auto picked = puppetworks::segment("mode", modes, current)) setMode(*picked);
///   puppetworks::hint("Style: follow-through, succession and exaggeration of the upper body.");
/// @endcode
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"

#include <optional>
#include <span>
#include <string_view>

namespace puppetworks {

/// @brief Buttons side by side, the one at `on` drawn in the accent colour (none when out of range).
/// @return The button pressed this frame.
std::optional<int> segment(const char* id, std::span<const std::string_view> labels, int on);
/// @brief One button drawn on (accent) or off. @return Whether it was pressed.
bool toggleButton(const char* label, bool on);
/// @return The name of a generator for a status line: "idle", "walk / run", "air" ...
const char* moveName(prkos::animator::Move move);
/// @brief A dim, wrapped line of explanation.
void hint(std::string_view text);

} // namespace puppetworks
