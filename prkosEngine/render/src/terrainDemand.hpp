/// @file
/// @brief Which tiles of the terrain a view needs: now, soon, for the shadows cast into it, and round it.
/// @details Places are counted in cells, the tiles of the finest level (terrainLayer.cpp). Pure: the same
/// view asks for the same tiles.
///
/// @code
///   std::vector<TileWish> wishes;
///   tileWishes({.view = moving, .level = 3, .pixelsPerUnit = 6.7, .world = {285, 60}}, wishes);
///   for (const TileWish& w : wishes) { /* w.now: part of this frame's picture or of its shadows */ }
/// @endcode
#pragma once
#include "prkos/render/detail.hpp"
#include "prkos/sokrat/foresight.hpp"
#include "prkos/sokrat/workPlan.hpp"

#include <array>
#include <vector>

namespace prkos::paint {
/// Generator units to a cell.
inline constexpr double cellUnits = terrainTilePixels / tilePixelsPerUnit(finestTileLevel);
/// @return The cells of a tile.
constexpr sokrat::Cells cellsOfTile(int level, int ix, int iy) {
    const int n = 1 << (finestTileLevel - level);
    return {ix * n, iy * n, (ix + 1) * n, (iy + 1) * n};
}

/// @brief A view of the terrain.
struct TileDemand {
    sokrat::MovingView view;
    int level{};            ///< The level of its tiles now (terrainTileLevel).
    int coarser{};          ///< It takes tiles so many levels coarser, now and later: for want of room.
    double pixelsPerUnit{}; ///< The screen's, now.
    Detail detail = Detail::Full;
    std::array<double, 2> world{};  ///< The terrain's size in cells.
    std::array<double, 2> shadow{}; ///< How far towards the light a shadow's cause may lie, cells.
    double horizon{};               ///< How far ahead the view is foreseen, seconds; 0: not at all.
    /// The time a tile has to be seen to be worth painting, where the end of its stay is foreseen, seconds.
    double worth{};
};
/// @brief A tile it needs.
struct TileWish {
    int level{}, ix{}, iy{};
    sokrat::Use use{};
    bool now = false;         ///< In view, or casting into it, as it is now.
    double needed{}, until{}; ///< Seconds from now (sokrat::Job).
    double tie{};
};
/// @brief List what the view needs, each tile once.
/// @param out Replaced.
void tileWishes(const TileDemand& demand, std::vector<TileWish>& out);
} // namespace prkos::paint
