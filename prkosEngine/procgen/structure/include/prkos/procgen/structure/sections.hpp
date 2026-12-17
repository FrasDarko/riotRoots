/// @file
/// @brief Internal 4.2 section constructors. All distances use meters with positive Y down.
/// @details Results own their geometry and contain no collision surface. Inputs are borrowed for one call.
#pragma once
#include "prkos/procgen/structure/organic.hpp"
namespace prkos::organic {
/// Metric sampling interval shared by contour extraction and reservation clearance.
inline constexpr double gridStep = .065;
/// @brief Sample height on a validated, nonempty tread. Outside its span return the nearest end height.
double profile(const Path& path, double x);
/// @brief Follow every authored change of slope to form a beam and its longitudinal guide.
Part girder(const Path& path);
/// @brief Build a shaft and flared foot rising from anchor to the world Y coordinate top.
/// @pre top is strictly above the mounting point.
Part column(const Mount& anchor, double top);
/// @brief Build one variable-width arm from the column to the tip's world X coordinate.
/// @param path Validated deck profile used as the vertical datum.
/// @param anchor Physical root of the column.
/// @param tip Horizontal seat location in meters, distinct from the root X.
/// @param drop Positive arm depth in meters.
/// @param arch Select the structural role of a paired arch leg.
/// @param entropy Deterministic local scalar in [0,1) used to choose aperture layout.
/// @param sideFace Start at the measured wall face with a six-centimetre embedded lip.
/// @param commonNeck Shared neck displacement in meters, or zero to derive the individual neck.
Part shoulder(const Path& path, const Mount& anchor, double tip, double drop, bool arch, double entropy,
              double commonNeck, bool sideFace = false);
/// @brief Test a closed exterior against reservations including contour-grid and blend clearance.
/// @return True for an edge crossing or a box center enclosed by the casting.
bool blocked(const Ring& outline, std::span<const Bounds> boxes);
} // namespace prkos::organic
