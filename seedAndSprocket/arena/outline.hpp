/// @file
/// @brief The rock's outline as characters meet it: the drawn one made plain.
/// @details The terrain's collision outline follows every chip and notch the rock is drawn with. A floor
/// must (feet stand on what is drawn), but down a wall they are ledges a few centimetres deep, where a box
/// catches and lets go from one step to the next. `playOutline` keeps the floors and draws the rest with
/// long straight lines:
///
/// - a floor (at most 35 degrees, at least 0.6 m of it in one run) within 4 cm;
/// - slopes up to the steepest that is climbed (70 degrees) within 10 cm;
/// - walls, overhangs, ceilings and the small ledges on them within 20 cm.
///
/// @code
///   const prkos::Ring plain = arena::playOutline(region->exterior, arena::Encloses::Rock);
///   const prkos::Ring cave = arena::playOutline(region->holes[0], arena::Encloses::Air);
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"

namespace seedAndSprocket::arena {

/// The furthest `playOutline` goes from the outline it is given, metres.
inline constexpr double outlineToleranceM = 0.2;

/// @brief What lies inside a ring: says which of its edges face up.
enum class Encloses { Rock, Air };

/// @param ring A closed outline, metres, wound either way.
/// @return Some of its points, in their order.
prkos::Ring playOutline(const prkos::Ring& ring, Encloses inside);

} // namespace seedAndSprocket::arena
