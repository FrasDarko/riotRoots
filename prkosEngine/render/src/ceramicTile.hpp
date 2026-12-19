/// @file
/// @brief The fine surface of the buildings' ceramic (assets/materials/ceramic): one small repeating tile for
/// every palette and every building, and the growth fields of its wear.
/// @details The tile is two greyscale maps of one surface, registered texel for texel: its tone (128 leaves
/// the pigment as it is) and its height (128 is the plain surface). The slopes the light needs are derived
/// from the height here, in metres per metre, across the tile's edges too: there is no normal map, so none
/// can disagree with the height. Slopes average correctly in mip levels, where normals would have to be
/// renormalized.
///
/// @code
///   const auto tile = loadCeramicTile(assets / "materials");   // plain when the folder has no ceramic
///   auto surface = uploadTexture(device, tile.surface, tile.pixels, tile.pixels, false, bytes);
/// @endcode
#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace prkos::paint {
/// @brief The tile as the building shader samples it (buildingMaterial.glsl), RGBA8, rows top to bottom.
struct CeramicTile {
    /// Tone; nothing; the slope of the height along u and along v: 128 for level, 127 codes for slopeRange.
    std::vector<std::uint8_t> surface;
    std::uint32_t pixels = 1; ///< Across and down.
    double periodM = 1;       ///< What one repeat covers, metres.
    double toneShare = 0;     ///< How far a tone of 1 or 255 takes the pigment from its own value, of it.
    /// Growth of the chips and of the scratches (a texel shows once its growth exceeds 1 - the amount), and
    /// the slope of the chips' growth per metre along u and v: 128 for level, 127 codes for growthRange.
    std::vector<std::uint8_t> wear;
    std::uint32_t wearPixels = 1;
    double wearPeriodM = 1;

    static constexpr double slopeRange = .5;  ///< Metres per metre.
    static constexpr double growthRange = 40; ///< Per metre.
};
/// @brief The slopes along u and v of a square map that repeats, central differences across its edges too.
/// @param values `pixels` x `pixels` codes; a code is `unit` high. @param periodM What the map covers.
/// @param range The slope stored as 127 codes off 128; steeper ones are cut to it.
/// @return Two codes per texel.
std::vector<std::uint8_t> repeatingSlopes(std::span<const std::uint8_t> values, std::uint32_t pixels,
                                          double unit, double periodM, double range);
/// @brief Read `ceramic/manifest.json` under the materials folder and the maps it names.
/// @return A plain tile, with no tone, relief or wear, when the folder has no ceramic.
/// @throws std::exception on a malformed manifest or a map that disagrees with it.
CeramicTile loadCeramicTile(const std::filesystem::path& materials);
} // namespace prkos::paint
