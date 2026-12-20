/// @file
/// @brief Which tiles of the terrain a view needs: now, soon, for the shadows cast into it, and round it; and
/// those another view needs that may be shown next.
/// @details Places are counted in cells, the tiles of the finest level (terrainLayer.cpp). Pure: the same
/// view asks for the same tiles.
///
/// @code
///   std::vector<TileWish> wishes;
///   tileWishes({.view = moving, .level = 3, .pixelsPerUnit = 6.7, .world = {285, 60}}, wishes);
///   alsoWishes({.view = other, .level = 3, .pixelsPerUnit = 6.7, .world = {285, 60}}, 1, wishes);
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
    bool elsewhere = false;   ///< Only a view needs it that may be shown, beyond the horizon (alsoWishes).
    double needed{}, until{}; ///< Seconds from now (sokrat::Job).
    double tie{};
};
/// @brief List what the view needs, each tile once.
/// @param out Replaced.
void tileWishes(const TileDemand& demand, std::vector<TileWish>& out);
/// @brief Add to the wishes of the view that is shown what another one needs, each tile still once: one that
/// both need keeps the earlier time, the more important use and the longer stay of the two.
/// @param there The other view, as it is now; its speed foretells where it will be when it is shown. What it
/// will have left by then is left out, and what lies round it.
/// @param soonest Seconds from now before which it is not shown: none of its tiles is needed earlier. Within
/// the horizon of `there` it is as good as foreseen, and its tiles count as the shown view's own.
void alsoWishes(TileDemand there, double soonest, std::vector<TileWish>& wishes);
/// @brief Add what the view itself needs on a part of a way it is known to go: from `from` to `to` seconds
/// from now it is `part.view`, moving on from there. Part by part the whole way, instead of foreseeing it by
/// the speed it has now.
void wayWishes(TileDemand part, double from, double to, std::vector<TileWish>& wishes);
} // namespace prkos::paint
