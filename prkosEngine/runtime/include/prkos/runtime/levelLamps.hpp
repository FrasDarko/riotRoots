/// @file
/// @brief The lamps of a level as the renderer takes them.
///
/// @code
///   look.lamps = prkos::paint::levelLamps(document.atmosphere.lamps, document.perspective);
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <span>
#include <vector>

namespace prkos::paint {
/// @brief Every lamp of a level, in its order: drawn where its depth puts it in `view`, its light seen, and
/// told apart by a number that stays the same while its Id does, in a range no other source of light uses.
std::vector<Lamp> levelLamps(std::span<const LevelLamp> lamps, const Perspective& view);
} // namespace prkos::paint
