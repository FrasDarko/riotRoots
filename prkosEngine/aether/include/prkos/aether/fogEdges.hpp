/// @file
/// @brief Cached world-space cover for the final atmosphere composite.
/// @code
/// auto map = fogEdgeMap(view, window);
/// auto mask = makeFogMask(world, map, FogEdges::Adaptive);
/// // Reuse it while coversView(mask.map, view, window) holds.
/// @endcode
#pragma once
#include "prkos/aether/worldMasks.hpp"

namespace prkos::aether {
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
/// A world-aligned grid with room to scroll before a new upload is needed.
GridMap fogEdgeMap(PlaneRect view, GridSize window);
/// During a zoom the previous grid can still be sampled until the new pitch is ready.
bool canSampleFogMask(const GridMap& map, PlaneRect view);
/// Both the footprint and the pixel pitch match the request.
bool coversView(const GridMap& map, PlaneRect view, GridSize window);
/// Pure CPU work over immutable contours, suitable for a worker. Low uses the regular front mask.
FogMask makeFogMask(const WorldGeometry& world, const GridMap& map, FogEdges mode);
} // namespace prkos::aether
