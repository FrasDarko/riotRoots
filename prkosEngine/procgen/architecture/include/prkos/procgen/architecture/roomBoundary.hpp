#pragma once
/// @file
/// @brief Section depths of room boundaries, shared by the generator, the excavation and Foundry's
/// inspector.
/// @code
///   const double wall = prkos::architecture::roomThickness(0., 4.5, true, false); // automatic
/// @endcode
#include "prkos/procgen/architecture/architecture.hpp"

namespace prkos::architecture {
/// @return Physical section depth in metres for a resolved bearing, partition or slab.
double roomThickness(double specified, double span, bool vertical, bool partition);
} // namespace prkos::architecture
