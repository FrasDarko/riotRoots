#pragma once
/// @file
/// @brief Geological contour construction and final tessellation shared by single and compound studies.
#include "riot/procgen/legacyTerrain/rockStem.hpp"

namespace riot::legacyTerrain::detail {
/// @brief Build and validate the selected stem boundary in metres. Returns empty triangles.
/// @param times Receives construction, sampling and validation times in microseconds.
StemGeometry stemContour(const StemInput& input, StemMethod method, StemTimings& times,
                         bool weathered = false, std::optional<std::uint32_t> spatialSeed = {},
                         double roundness = .65, double elegance = .7);
/// @brief Tessellate a validated outer ring and disjoint interior holes into owned positive-area triangles.
/// @pre Boundary rings are simple and implicitly closed. The first ring is the exterior.
std::vector<std::array<WorldPoint, 3>> rockTriangles(std::span<const organic::Ring* const> boundaries);
} // namespace riot::legacyTerrain::detail
