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
/// @return "quarter", "half" or "full", as the game's `--detail` option spells it.
constexpr const char* detailName(Detail detail) {
    return detail == Detail::Full ? "full" : detail == Detail::Half ? "half" : "quarter";
}
} // namespace prkos::paint
