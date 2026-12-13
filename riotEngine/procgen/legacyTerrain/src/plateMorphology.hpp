#pragma once
/// @file
/// @brief Construction and orthographic projection of metric Voronoi rock solids.
#include "riot/procgen/legacyTerrain/rockSegmentation.hpp"

namespace riot::legacyTerrain {
/// @brief Build facets in the local bedding chart and resolve their visible heights and normals.
/// @pre The caller owns sized relief and surface grids and a populated boundary SDF.
/// @param field Receives polygon geometry and its cached material projection.
/// @param rock Approved exterior and erosion holes for exact vertical section thickness.
/// @param strips Authoritative occupied cross sections in world metres, +Y down.
/// @param stem Orient bedding along the curved shaft axis instead of roof strata.
/// @param seed Stable local geological seed, independent of camera, lighting and clock.
void bakeRockPlates(RockField& field, const RockSurface& rock, std::span<const Strip> strips, bool stem,
                    std::uint32_t seed);
} // namespace riot::legacyTerrain
