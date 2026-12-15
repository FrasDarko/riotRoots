#pragma once
/// @file
/// @brief A layered material pack: clean bases, and the layers that weather them.
/// @details A layered pack (`assets/materials/riot-roots-v3`, described by its README and manifest)
/// splits a surface into a clean base, colour stains on it, damage that reveals the substrates under
/// it, and corrosion. A skin role chooses a base (SkinFinish); the substrates, the corrosion materials
/// and the breakup fields that say where each layer appears are shared by every room. A breakup field
/// is a growth map: as a layer's amount rises from 0 to 1, a texel is covered once
/// `growth > 1 - amount`, so features grow from where they start instead of fading in.
/// `materials/catalog.json` names the pack under "layers".
/// @code
///   const auto pack = riot::paint::loadLayerPack(assets / "materials");
///   const auto& base = pack.bases.at("sheet-welded-a");
///   base.registration.maps.at("albedo");          // a path under assets/materials
///   pack.layers[size_t(base.substrates[0])].id;   // "primer-oxide-a", revealed first
/// @endcode
#include "riot/render/painterlyMesh.hpp"

namespace riot::paint {
/// @brief A clean surface a skin role can be finished with, and what weathering does to it.
struct LayeredBase {
    Registration registration; ///< Its maps: albedo, normal, height, roughness, metal, id, transmission.
    bool paintable{}; ///< The albedo is neutral paint (about sRGB 178), coloured by the role's paint.
    /// What damage reveals, outermost first, as indices into LayerPack::layers; -1 for none.
    std::array<int, 2> substrates{-1, -1};
    /// Light surface rust and heavy scale, indices into LayerPack::layers; -1 where nothing rusts.
    std::array<int, 2> corrosion{-1, -1};
};
/// @brief The shared part of a layered pack, and its bases by id.
struct LayerPack {
    /// Substrates and corrosion materials, one texture-array layer each, all of one pixel size.
    std::vector<Registration> layers;
    /// Growth fields: chips, scratches, rust, grime (all 2.56 m) and blotch (5.12 m), of one pixel size.
    std::array<Registration, 5> breakup{};
    std::map<std::string, LayeredBase> bases;
};
/// @brief Read the pack catalog.json names under "layers"; an empty pack when it names none.
/// @param materials The staged `assets/materials` folder; every path in the result is relative to it.
/// @throws std::exception on a malformed manifest, a missing file or mismatched layer sizes.
LayerPack loadLayerPack(const std::filesystem::path& materials);
} // namespace riot::paint
