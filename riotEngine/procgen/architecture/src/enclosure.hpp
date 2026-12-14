#pragma once
/// @file
/// @brief Internal geometry and planning interface for orthographic industrial envelopes.
#include "riot/procgen/architecture/architecture.hpp"

namespace riot::architecture {
/// @brief Build distinct metric wall and slab profiles from a room's spatial extent.
/// @return A monotone boundary in world metres, left-to-right or top-to-bottom.
Ring roomProfile(const Region& room, std::string_view side);
/// @brief Sample the cross-axis coordinate of a monotone wall or deck in world metres.
std::optional<double> crossCoordinate(const Ring& line, bool vertical, double station);
/// @brief Cut a monotone profile at exact longitudinal coordinates. Both endpoints are interpolated.
Ring profileSpan(const Ring& line, bool vertical, double low, double high);
/// @brief Thicken a boundary away from the interior. A continuous haunch transfers wall load into its roof.
Ring plateOutline(const Ring& profile, std::string_view side, double thicknessM, Bounds room);
/// @brief Round chosen corners of a ring, each by a curve that leaves its two edges `radiusM` from
/// the corner (at most 45 percent of either edge).
/// @code
///   auto slab = roundCorners(outline, {0, outline.size() - 1}, .12); // round the first end
/// @endcode
Ring roundCorners(const Ring& ring, std::initializer_list<size_t> corners, double radiusM);
/// @brief Resolve room relationships, bearings, cuts and material surfaces before publishing the site.
void planEnclosures(const Site& site, std::span<const Region> rooms, Plan& plan);
} // namespace riot::architecture
