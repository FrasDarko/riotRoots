/// @file
/// @brief Internal: the surfaces of a lamp from its plan and its walls.
#pragma once
#include "placing.hpp"

namespace prkos::lightFixtures::detail {
/// @param plan In the level's plane, metres.
/// @param unitM How long one unit of the plan was: the fineness of everything follows from it.
buildings::FittingSurfaces surfacesOf(const LampPlan& plan, const Place& place, double unitM);
} // namespace prkos::lightFixtures::detail
