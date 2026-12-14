#pragma once
/// @file
/// @brief Section depths of room boundaries, shared by the generator, the excavation and Foundry's
/// inspector.
/// @code
///   const double wall = riot::architecture::roomThickness(0., 4.5, true, false); // automatic
/// @endcode
#include "riot/procgen/architecture/architecture.hpp"

namespace riot::architecture {
/// @return Physical section depth in metres for a resolved bearing, partition or slab.
double roomThickness(double specified, double span, bool vertical, bool partition);
} // namespace riot::architecture
