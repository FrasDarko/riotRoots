#pragma once
/// @file
/// @brief Internal geometry and planning interface for orthographic industrial envelopes.
#include "prkos/procgen/architecture/architecture.hpp"

namespace prkos::architecture {
/// @return The walking line of a room's floor across its rectangle, left to right: flat unless the
/// shape gives it a rise or a crown.
Ring floorProfile(const RoomShape& shape, Bounds room);
/// @brief Sample the cross-axis coordinate of a monotone wall or deck in world metres.
std::optional<double> crossCoordinate(const Ring& line, bool vertical, double station);
/// @brief Cut a monotone profile at exact longitudinal coordinates. Both endpoints are interpolated.
Ring profileSpan(const Ring& line, bool vertical, double low, double high);
/// @brief Thicken a boundary away from the interior. A continuous haunch transfers wall load into its roof.
Ring plateOutline(const Ring& profile, std::string_view side, double thicknessM, Bounds room);
/// @brief Resolve room relationships, bearings, cuts and material surfaces before publishing the site.
void planEnclosures(const Site& site, std::span<const Region> rooms, Plan& plan);
} // namespace prkos::architecture
