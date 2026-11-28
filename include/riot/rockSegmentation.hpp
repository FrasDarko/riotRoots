#pragma once
/// @file
/// @brief Visual relief patches for a grounded rock face in a side-view metric world.
#include "riot/organic.hpp"
#include <span>

namespace riot::terrain {
struct Strip;
/// @brief A sample of the visible plate or fracture wall. XY and UV are formation-local metres.
/// @details The interval from zero at the exposed joint to one at the intact face measures
/// distance in local bevel widths. The sign of reliefM distinguishes an overhanging lip from its receiver.
struct RockPlateVertex {
    float x, y, u, v;
    float distance;   ///< Inward distance in joint widths. Values above one lie on the intact plate.
    float reliefM;    ///< Signed fracture drop in metres. A negative sign marks the projecting face.
    float elevationM; ///< Intact local relief plane in metres toward the viewer.
    float pigment;    ///< Stable plate-local blend and brush registration.
    float shelter;    ///< Across-section exposure from zero on an open face to one in a sheltered return.
    bool operator==(const RockPlateVertex&) const = default;
};
/// @brief Partition one visual formation into opaque relief patches, excluding openings.
/// @param strips Ordered convex cross sections from the rock contour, separate from walking-surface depth.
/// @param bounds Finite metric face bounds. The triangle origin is the top-left corner with +Y down.
/// @param stem True for horizontal sections across a stem, false for vertical sections through a bank.
/// @param seed Stable formation-local seed. Coordinates, thickness and this seed determine the subdivision.
/// @pre Strips from the same contour sweep share stations; each solid interval has ordered roof and base.
/// @return Owned, disjoint visible triangles with a shared metric registration for all material channels.
/// An empty or wholly open contour returns an empty array.
/// @note Creation belongs to local regeneration. Camera, lighting, collision and editor state are
/// independent.
std::vector<RockPlateVertex> segmentRock(std::span<const Strip> strips, organic::Bounds bounds, bool stem,
                                         std::uint32_t seed);
} // namespace riot::terrain
