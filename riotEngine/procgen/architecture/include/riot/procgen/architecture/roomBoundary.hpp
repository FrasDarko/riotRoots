#pragma once
/// @file
/// @brief Unedited room profiles shared by the generator and Foundry's local boundary inspector.
#include "riot/procgen/architecture/architecture.hpp"

namespace riot::architecture {
/// @return Physical section depth in metres for a resolved bearing, partition or slab.
double roomThickness(double specified, double span, bool vertical, bool partition);
/// @return Initial metric controls for an unedited boundary of this room. Materializing a local
/// relief or opening edit with these values preserves its existing pitch and curvature.
BoundaryEdit automaticBoundary(const Region& room, std::string_view side);
} // namespace riot::architecture
