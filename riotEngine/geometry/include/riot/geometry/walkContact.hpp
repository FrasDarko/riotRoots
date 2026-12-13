#pragma once
/// @file
/// @brief Contact frames for open metric walking profiles, shared by editor and runtime consumers.
#include "riot/geometry/worldScale.hpp"
namespace riot {
/// @brief Contact on an open authored walk. The unit normal points toward negative world Y.
/// Segment index indexes the original vertex order, including right-to-left lines.
struct WalkContact {
    WorldPoint point, normal;
    size_t segment;
};
/// @brief Sample a monotone authored line in either order without extending its free endpoints.
/// @return Segment and contact frame in metres, or no value for gaps and vertical segments.
std::optional<WalkContact> walkContact(std::span<const WorldPoint> profile, double x);
} // namespace riot
