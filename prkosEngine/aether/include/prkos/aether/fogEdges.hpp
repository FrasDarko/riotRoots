/// @file
/// @brief Cached world-space cover for the final atmosphere composite.
/// @code
/// auto map = fogEdgeMap(view, window);
/// auto mask = makeFogMask(world, map, FogEdges::Adaptive);
/// // Reuse it while coversView(mask.map, view, window) holds.
/// @endcode
#pragma once
#include "prkos/aether/worldMasks.hpp"

#include <algorithm>

namespace prkos::aether {
/// The transition extends this far into the air and into an obstacle, in metres.
inline constexpr double fogFeatherM = .12;
/// Solid coverage across the silhouette. Distance is positive inside, in units of the fade radius.
inline float fogCover(float distance) {
    const float t = std::clamp(.5f + .5f * distance, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
/// The map describes the logical full-resolution lattice. An adaptive page covers 16x16 cells.
/// A table entry holds the page coordinates, a detail flag and the constant cover when uniform.
/// Each page includes a one-cell guard on every side for bilinear reconstruction.
struct FogMask {
    GridMap map;
    FogEdges mode{};
    Grid<std::uint8_t> pixels;
    Grid<std::array<std::uint8_t, 4>> pages;
    int detailed{};
};
/// A world-aligned grid with room to scroll. Pan is camera travel in metres since the last frame.
GridMap fogEdgeMap(PlaneRect view, GridSize window, WorldPoint pan = {});
/// During a zoom the previous grid can still be sampled until the new pitch is ready.
bool canSampleFogMask(const GridMap& map, PlaneRect view);
/// Both the footprint and the pixel pitch match the request.
bool coversView(const GridMap& map, PlaneRect view, GridSize window);
/// Cache soft cover on the optical grid for Low mode and while a new display mask is pending.
void makeFrontCover(const WorldGeometry& world, const GridMap& map, Grid<float>& cover);
/// Pure CPU work over immutable contours, suitable for a worker. Low uses the regular front mask.
FogMask makeFogMask(const WorldGeometry& world, const GridMap& map, FogEdges mode);
} // namespace prkos::aether
