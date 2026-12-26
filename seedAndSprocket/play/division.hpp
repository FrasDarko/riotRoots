/// @file
/// @brief How enemies multiply: one becomes two, which fly apart and stop.
/// @details The numbers only, for the tools and the tuning file; enemies/ goes by them. One divides when it
/// has been left alone for about `meanSeconds`, unless its room has `mostInRoom` already. The two part like
/// things that ran into each other, evenly slower, until they stop `apart` from each other.
///
/// @code
///   foes.step(seconds, things, hits, flight, session.tuning().division);
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/sliders.hpp"

#include <span>

namespace seedAndSprocket::play {
struct DivisionTuning {
    double meanSeconds = 20; ///< From one division of an enemy to its next, on average. 0: none divides.
    int mostInRoom = 6;      ///< With so many in its room none divides.
    double speed = 4 * unitsPerMetre; ///< Of each as they part, units/s.
    double apart = 4 * unitsPerMetre; ///< Between the two where they stop, if the room lets them, units.
    bool operator==(const DivisionTuning&) const = default;
};
std::span<const Slider<DivisionTuning>> divisionSliders();
} // namespace seedAndSprocket::play
