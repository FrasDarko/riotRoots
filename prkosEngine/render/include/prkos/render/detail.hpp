/// @file
/// @brief Level of detail: how many pixels the images of a view are made with.
/// @details Terrain tiles are painted and room surfaces are decoded and uploaded, and both cost time
/// and memory in proportion to their pixels. Full paints terrain tiles about as fine as the screen
/// shows them and loads room surfaces at up to 256 texels per metre; Half makes both at half that
/// resolution in each direction (a quarter of the pixels), Quarter at a quarter. Coarser detail
/// paints and loads faster and holds less memory, and the picture is softer. Changing it keeps the
/// current picture until the images at the new detail are ready.
///
/// @code
///   terrain.setDetail(prkos::paint::Detail::Half);   // prkos::paint::TerrainLayer (Full by default)
///   appearance.detail = prkos::paint::Detail::Half;  // room surfaces, at the next PainterlyRenderer::draw
/// @endcode
#pragma once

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
/// @return "quarter", "half" or "full", as the game's `--detail` option spells it.
constexpr const char* detailName(Detail detail) {
    return detail == Detail::Full ? "full" : detail == Detail::Half ? "half" : "quarter";
}
} // namespace prkos::paint
