/// @file
/// @brief Internal: the frame of a window, its ribs and the places where they join, as patches.
#pragma once
#include "prkos/procgen/buildings/windows.hpp"
#include "prkos/rhizome/surface.hpp"
#include <vector>

namespace prkos::rhizome::detail {
/// @brief What one frame of a window became.
struct FrameShape {
    /// Where the wall ends round it, along the frame's mouth: the points of a hole in the wall's plane.
    std::vector<Vec2> hole;
    std::vector<std::uint32_t> patches; ///< Their edges along the hole wait for the wall's.
};
/// @return Its patches; no hole where there is nothing to describe. What did not fit is reported.
FrameShape addFrame(ShapeBuilder& builder, const buildings::CastWindow& window, std::size_t frame);
} // namespace prkos::rhizome::detail
