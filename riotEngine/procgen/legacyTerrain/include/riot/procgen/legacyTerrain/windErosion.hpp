#pragma once
/// @file
/// @brief Bounded erosion profiles sampled in geological world metres, independent of land-root policy.
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include <algorithm>
#include <cmath>
namespace riot::legacyTerrain::geology {
/// @brief One vertical intersection of a geological bed, in world metres with +Y down.
/// @details At x the boundaries run from top to bottom. The ceiling and floor enclose the hollow;
/// seamTop and seamBottom bound any surviving rib inside it. Equal consecutive heights close a span.
/// A Through hollow stays empty and a Recess hollow receives a backing wall during tessellation.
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
/// @pre period is positive and uses the same world metres as x.
/// @return A deterministic value in [0,1) from the two adjacent signed stations.
inline double noise(double x, double period, std::uint32_t seed, unsigned channel) {
    const auto cell = static_cast<std::int64_t>(std::floor(x / period));
    return std::lerp(unit(seed, cell, channel), unit(seed, cell + 1, channel), smooth(x / period - cell));
}
/// @brief Exterior bed envelope before gameplay clearance clipping.
/// @param x Metric station inside the open route extent [start,end].
/// @param top Authored contact Y in world metres, positive down.
/// @param base Reference formation elevation used to deepen high relief.
/// @param start First X of the route in metres.
/// @param end Last X of the route in metres, strictly greater than start.
/// @param crown X of the supporting crown used for shelf asymmetry.
/// @param elevated Select the thin shelf profile for an elevated route.
/// @param style Geological interpretation of the authored formation.
/// @param seed Stable owner-local seed independent of camera and publication order.
/// @param study One of the erosion studies from OpenBeds to WindCarved.
/// @return Positive thickness in metres below the authored contact.
double windThickness(double x, double top, double base, double start, double end, double crown, bool elevated,
                     Style style, std::uint32_t seed, Variation study);
/// @brief Intersect a bounded erosion bay with a vertical strip inside the permitted envelope.
/// @details Uses the owner extent and deterministic seed to locate neighbouring resistance knots in
/// constant space. Style controls the exposure and the study selects the erosion rule.
/// @pre start < end, x lies within that extent and depth is the nonnegative clipped thickness in metres.
/// @return Ordered world-space interfaces containing a roof, optional remnant and optional lower bed.
Section windSection(double x, double top, double depth, double start, double end, Style style,
                    std::uint32_t seed, Variation study);
/// @brief Sample the two X boundaries of a surviving inclined stem at normalized crown-to-foot height.
/// @param input Borrowed, resolved crown, foot and metric footprints of this geological connection.
/// @param t Normalized height, from zero at the crown to one at the foot.
/// @return Ordered left and right world X in metres at this height.
/// @pre The lower contact lies below the crown and both have a verified receiver.
std::pair<double, double> windStem(const ColumnInput& input, double t);
} // namespace riot::legacyTerrain::geology
