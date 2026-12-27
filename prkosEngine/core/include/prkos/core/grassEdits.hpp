/// @file
/// @brief Authored grass in local arc length and depth, in metres. Shared by level IO and generation.
/// @code
///   prkos::grass::Bed bed;
///   bed.gaps.push_back({1, 2, 0, .75});
/// @endcode
#pragma once
#include "prkos/core/meadowRegion.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace prkos::grass {
/// One brush snapshot. Angle in degrees, width across the walk.
struct Brush {
    double length = 2.4, width = .95, angle = 8, irregularity = .22;
    int lobes = 4;
    std::uint32_t brushSeed = 7123;
    bool operator==(const Brush&) const = default;
};
/// A pressure sample scales the captured brush and adds a local twist.
struct Point {
    double s{}, d{}, scale = 1, twist = 0;
    bool operator==(const Point&) const = default;
};
/// A one-point stamp, swept brush or closed even-odd polygon.
struct Stroke {
    std::uint32_t id{};
    Brush brush;
    std::array<double, 3> phases{};
    std::vector<Point> path;
    bool erase = false, polygon = false;
    bool operator==(const Stroke&) const = default;
};
/// An exclusion in the local frame.
struct Gap {
    double start{}, end{}, front{}, back{};
    bool operator==(const Gap&) const = default;
};
/// One independent planting surface, anchored at left on the named surviving walk.
/// Depth keys are (s, width). The first and last widths extend to the ends.
struct Bed {
    std::string id, walk, style = "meadow.grass.json", plane = "ground";
    std::string palette; ///< Another colouring of the blades, a .palette.json. Empty: the style's own.
    double left{}, right{}, depth = 1.5;
    double front =
        0; ///< Metres that the front row stands further forward: over the edge of the rock's plate.
    bool fine = false, flowers = false;
    std::vector<std::array<double, 2>> widths;
    std::vector<Gap> gaps;
    std::vector<Stroke> strokes;
    std::optional<MeadowRegion> region;
    bool operator==(const Bed&) const = default;
};
} // namespace prkos::grass
