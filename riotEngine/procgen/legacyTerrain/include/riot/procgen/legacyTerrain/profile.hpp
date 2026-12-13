#pragma once
/// @file
/// @brief Shared metric sampling for terrain planning, contact rows and geological cross sections.
#include "riot/geometry/worldScale.hpp"
#include <algorithm>
namespace riot::legacyTerrain {
/// @brief Sample a strictly increasing profile in metres and clamp outside it to the nearest endpoint.
/// @pre At least two finite points with distinct X values. The caller retains the span.
/// @return The original Y verbatim at authored stations, or the native interpolated segment height.
inline double profileHeight(std::span<const WorldPoint> profile, double x) {
    if (x <= profile.front().x) {
        return profile.front().y;
    }
    if (x >= profile.back().x) {
        return profile.back().y;
    }
    const auto right = std::lower_bound(profile.begin() + 1, profile.end(), x,
                                        [](auto p, double station) { return p.x < station; });
    // Interpolating even an endpoint can lose a low-order bit after subtracting a steep elevation.
    if (right->x == x) {
        return right->y;
    }
    return *sampleSurface(std::span(right - 1, 2), x);
}
} // namespace riot::legacyTerrain
