/// @file
/// @brief Internal stage boundary for comparing the structural planner before contour extraction.
#pragma once
#include "prkos/procgen/structure/organic.hpp"
namespace prkos::organic {
/// @brief Validate input, decide supports and build the rooted graph and casting geometries.
/// @return Owned result with empty contours. Optional exclusive timings are overwritten.
/// @see generate
Structure planStructure(const Input& input, Timings* timings = nullptr);
} // namespace prkos::organic
