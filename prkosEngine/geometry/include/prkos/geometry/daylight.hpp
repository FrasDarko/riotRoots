/// @file
/// @brief How much of the sky and of the sun reaches each place of a level, on a lattice over the places
/// where that is less than all of it.
/// @details A dark cave takes some of the light of the sky and of the sun (prkos::LevelDaylight says how
/// much, from the terrain). sampleDaylight() puts that into a lattice of nodes over the areas where it may
/// be, which a renderer uploads once: everywhere else there is all of the light. A renderer multiplies the
/// ambient light by `sky` and the sun's by `sun`; lamps are not changed. Where no day comes at all, in a room
/// under the ground without windows, `day` says so: it is night there whatever the hour outside.
///
/// @code
///   const prkos::Bounds cave{0, 20, 0, 8};                      // metres, +y down
///   const auto light = prkos::geometry::sampleDaylight(
///       [&](prkos::WorldPoint p) { return lightInTheCave(p); }, {&cave, 1});
///   light.at({10, 4});                                          // the cave's light there
///   light.at({-50, 4});                                         // {1, 1}: all of it
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace prkos::geometry {
/// @brief How much of the light outside reaches a point: 0 none, 1 all of it.
struct DaylightSample {
    double sky = 1; ///< Of the ambient light, the sky's.
    double sun = 1; ///< Of the sun's light.
    /// 1: the light is the outside's, as above; 0: always the night's (prkos::paint::SkyLight::night).
    double day = 1;
    bool operator==(const DaylightSample&) const = default;
};
/// @brief The light on a lattice of nodes. Immutable once made; share it.
struct Daylight {
    WorldPoint corner{};   ///< Where the first node lies, metres.
    double cell{};         ///< Metres between nodes.
    int width{}, height{}; ///< Nodes across and down; none: all of the light everywhere.
    /// Per node, row by row from the top: its sky, its sun and its day, 0 to 255 (all of it), and
    /// 255.
    std::vector<std::uint8_t> light;
    /// @return The light at a point, bilinear between the nodes; all of it outside the lattice.
    DaylightSample at(WorldPoint point) const;
    bool operator==(const Daylight&) const = default;
};
/// @brief The lattice: metres between its nodes, and metres of it around every area.
struct DaylightRules {
    double cell = .25;
    double margin = 1;
};
/// @brief Sample `light` at the nodes in and around `areas`; the other nodes have all of the light.
/// Deterministic.
/// @param light The light at a place, metres. @param areas Where it may be less than all of it; none: the
/// result has no nodes.
Daylight sampleDaylight(const std::function<DaylightSample(WorldPoint)>& light, std::span<const Bounds> areas,
                        const DaylightRules& rules = {});
} // namespace prkos::geometry
