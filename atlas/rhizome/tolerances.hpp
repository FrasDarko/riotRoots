/// @file
/// @brief How far things may be off, by name: one place, each with a version and the reason it is what it is.
/// @details The plan's own numbers are shares of the heroine's height H and were a start. Where one was
/// changed, `version` counts up and `reason` says what was measured. Reports carry them along, so that two
/// runs are compared by the same measure.
///
/// @code
///   t.atMost("off the cast", found.distanceM, tolerance("shell.rib"), "m");
/// @endcode
#pragma once
#include <span>
#include <string_view>

namespace atlas::rhizome {
struct Tolerance {
    std::string_view name;
    double value{};
    std::string_view unit;
    int version = 1;
    std::string_view reason;
};
std::span<const Tolerance> tolerances();
/// @throws std::invalid_argument for a name there is none of: a misspelt one must not pass.
double tolerance(std::string_view name);
} // namespace atlas::rhizome
