#pragma once
#include "riot/organic.hpp"
namespace riot::organic {
/// @brief Build approved parts and support evidence before the more expensive contour union.
Structure planStructure(const Input& input, Timings* timings = nullptr);
} // namespace riot::organic
