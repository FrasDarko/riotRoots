#pragma once
/// @file
/// @brief Bounded erosion profiles sampled in geological world metres, independent of land-root policy.
#include "riot/terrain.hpp"
#include <algorithm>
#include <cmath>
namespace riot::terrain::geology {
/// @brief Ordered material interfaces at a world X. Coincident boundaries close an interval.
struct Section {
    double x, top, ceiling, seamTop, seamBottom, floor, bottom;
    Layer hollow;
};
/// @brief Cubic smoothstep with saturated endpoints.
inline double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
/// @brief Stable unit variate for a signed cell and independent channel.
inline double unit(std::uint32_t seed, std::int64_t cell, unsigned channel) {
    // Mix an owner-local state with signed geological station and independent morphology channel.
    // All overflow is defined unsigned arithmetic, including stations to the left of world zero.
    auto value = seed + static_cast<std::uint32_t>(cell) * 0x9e3779b9u + channel * 0x85ebca6bu;
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value / 4294967296.;
}
/// @brief Continuous owner-local resistance field with a metric correlation length.
inline double noise(double x, double period, std::uint32_t seed, unsigned channel) {
    const auto cell = static_cast<std::int64_t>(std::floor(x / period));
    return std::lerp(unit(seed, cell, channel), unit(seed, cell + 1, channel), smooth(x / period - cell));
}
/// @brief Exterior bed envelope before clearances, in metres below the original open route.
double windThickness(double x, double top, double base, double start, double end, double crown, bool elevated,
                     Style style, std::uint32_t seed, Variation study);
/// @brief Intersect a bounded erosion bay with a vertical strip inside the permitted envelope.
/// @return Ordered intervals containing a roof, optional remnant and optional lower bed.
Section windSection(double x, double top, double depth, double start, double end, Style style,
                    std::uint32_t seed, Variation study);
/// @brief Sample the two X boundaries of a surviving inclined stem at normalized crown-to-foot height.
/// @pre The two contacts and their metric footprints have been resolved by the caller.
std::pair<double, double> windStem(const ColumnInput& input, double t);
} // namespace riot::terrain::geology
