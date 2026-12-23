/// @file
/// @brief Level of detail: how many pixels the images of a view are made with.
/// @details Terrain tiles are painted, which costs time and memory in proportion to their pixels. Full
/// paints them about as fine as the screen shows them; Half at half that resolution in each direction (a
/// quarter of the pixels), Quarter at a quarter. Coarser detail paints faster and holds less memory, and the
/// picture is softer. Changing it keeps the current picture until the images at the new detail are ready.
/// The shadows take the same steps (Appearance::shadowDetail).
///
/// @code
///   terrain.setDetail(prkos::paint::Detail::Half);   // prkos::paint::TerrainLayer (Full by default)
/// @endcode
#pragma once
#include <cmath>
#include <cstddef>
#include <optional>

namespace prkos::paint {
enum class Detail { Quarter, Half, Full, Count };

/// @return The share of the full resolution, in each direction, that images are made with.
constexpr double detailScale(Detail detail) {
    return detail == Detail::Full ? 1. : detail == Detail::Half ? .5 : .25;
}
/// The resolutions terrain tiles are painted at: 2^level pixels per generator unit, 1/8 .. 8.
inline constexpr int coarsestTileLevel = -3, finestTileLevel = 3;
/// @return The pixels per generator unit of the tiles of a level.
constexpr double tilePixelsPerUnit(int level) {
    return level < 0 ? 1. / (1 << -level) : double(1 << level);
}
/// @brief The level of the terrain tiles for a view that shows `screen` pixels (of the display, not points)
/// per generator unit.
/// @details The painter fades the rock's details by the resolution it paints at
/// (prkos::terrain::paint::ochre::detailAt), so this choice is what ties them to the camera. At Full a tile
/// is shown at 0.7 to 1.43 pixels per pixel of its own, so its resolution is the middle of the scales it is
/// seen at, and it is painted once for all of them; Half and Quarter fade what their tiles cannot hold.
constexpr int terrainTileLevel(double screen, Detail detail) {
    int level = finestTileLevel;
    while (level > coarsestTileLevel && tilePixelsPerUnit(level - 1) >= screen * .7 * detailScale(detail)) {
        level--;
    }
    return level;
}
/// Keep a finished tile through small zoom oscillations around the boundary between two levels.
constexpr int heldTerrainTileLevel(double screen, Detail detail, std::optional<int> previous) {
    constexpr double margin = 1.08;
    const int level = terrainTileLevel(screen, detail);
    if (previous && ((level > *previous && terrainTileLevel(screen / margin, detail) <= *previous) ||
                     (level < *previous && terrainTileLevel(screen * margin, detail) >= *previous))) {
        return *previous;
    }
    return level;
}
/// A terrain tile: so many pixels square, and so many bytes of textures (a surface's three maps, no mips).
inline constexpr int terrainTilePixels = 256;
inline constexpr std::size_t terrainTileBytes = std::size_t{terrainTilePixels} * terrainTilePixels * 16;
/// The finest level a whole terrain is kept painted at (TerrainPolicy::resident): 6 pixels per metre, 43 m to
/// a tile. Coarser than that only where it does not fit.
inline constexpr int finestResidentLevel = -2;
/// @return The level at which all tiles of a terrain of so many units fit into `budget` bytes of textures, as
/// fine as finestResidentLevel allows; none when even the coarsest level does not fit.
inline std::optional<int> residentTileLevel(double widthUnits, double heightUnits, std::size_t budget) {
    for (int level = finestResidentLevel; level >= coarsestTileLevel; level--) {
        const double size = terrainTilePixels / tilePixelsPerUnit(level);
        // (counted as doubles: no terrain is too large to be refused)
        const double tiles = std::ceil(widthUnits / size) * std::ceil(heightUnits / size);
        if (tiles * double(terrainTileBytes) <= double(budget)) {
            return level;
        }
    }
    return std::nullopt;
}
/// @return "quarter", "half" or "full", as the game's `--detail` option spells it.
constexpr const char* detailName(Detail detail) {
    return detail == Detail::Full ? "full" : detail == Detail::Half ? "half" : "quarter";
}
} // namespace prkos::paint
