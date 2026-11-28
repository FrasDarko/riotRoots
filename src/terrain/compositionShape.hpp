#pragma once
/// @file
/// @brief Internal boundary construction and spatial checks for grounded rock assemblies.
#include "riot/rockComposition.hpp"

namespace riot::terrain::detail {
/// @brief Build one surface against a resolved receiver. Walks and receiver use increasing world X.
/// @throws std::invalid_argument if the proposed solid or any opening has invalid topology.
RockSurface compositionShape(const RockPart& part, const std::vector<organic::Path>& walks,
                             const organic::Path& receiver, std::uint32_t seed);
/// @brief Test actual occupied rock, including its boundary, against a finite authored clearance.
bool blocksSpace(const RockSurface& surface, const organic::Reservation& space);
/// @brief Check that two owners remain disjoint apart from the child's specified contact on the receiver.
/// @param child The dependent part if directly attached. Null requires disjoint surfaces.
/// @param receiver The authored line supporting the child, or null for unrelated owners.
bool conflicts(const RockSurface& a, const RockSurface& b, const RockPart* child,
               const organic::Path* receiver);
} // namespace riot::terrain::detail
