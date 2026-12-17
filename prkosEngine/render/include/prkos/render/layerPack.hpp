#pragma once
/// @file
/// @brief A layered material pack: clean bases, and the layers that weather them.
/// @details A layered pack (`assets/materials/seed-and-sprocket-v3`, described by its README and manifest)
/// splits a surface into a clean base, colour stains on it, damage that reveals the substrates under
/// it, and corrosion. A paintable base is also painted: its top coat carries brush strokes, and older
/// coats of other colours show where it has flaked off. A skin role chooses a base and the colours
/// (SkinFinish); the substrates, the corrosion materials, the brushwork and the fields that say where
/// each layer appears are shared by every room. Such a field is a growth map: as a layer's amount rises
/// from 0 to 1, a texel is covered once `growth > 1 - amount`, so features grow from where they start
/// instead of fading in.
/// `materials/catalog.json` names the pack under "layers".
/// @code
///   const auto pack = prkos::paint::loadLayerPack(assets / "materials");
///   const auto& base = pack.bases.at("sheet-welded-a");
///   base.registration.maps.at("albedo");          // a path under assets/materials
///   pack.layers[size_t(base.substrates[0])].id;   // "primer-oxide-a", revealed first
///   pack.brushwork.maps.at(brushworkMaps[size_t(base.brushwork)]); // its top coat's strokes
/// @endcode
#include "prkos/render/painterlyMesh.hpp"
#include <string_view>

namespace prkos::paint {
/// The tone maps of LayerPack::brushwork; a paintable base's top coat is painted with one of the first three,
/// and every coat with the last.
inline constexpr std::array<std::string_view, 4> brushworkMaps{"horizontal", "vertical", "dabs", "mottle"};
/// The maps of each old-coat field: where coats one to three show, and the old paint's brush strokes.
inline constexpr std::array<std::string_view, 4> coatMaps{"coat1", "coat2", "coat3", "tone"};
/// @brief A clean surface a skin role can be finished with, and what weathering does to it.
struct LayeredBase {
    Registration registration; ///< Its maps: albedo, normal, height, roughness, metal, id, transmission.
    bool paintable{}; ///< The albedo is neutral paint (about sRGB 178), coloured by the role's paint.
    /// What damage reveals, outermost first, as indices into LayerPack::layers; -1 for none.
    std::array<int, 2> substrates{-1, -1};
    /// Light surface rust and heavy scale, indices into LayerPack::layers; -1 where nothing rusts.
    std::array<int, 2> corrosion{-1, -1};
    /// The brushwork map of its top coat, an index into brushworkMaps; -1 for an unpainted base.
    int brushwork = -1;
};
/// @brief The shared part of a layered pack, and its bases by id.
struct LayerPack {
    /// Substrates and corrosion materials, one texture-array layer each, all of one pixel size.
    std::vector<Registration> layers;
    /// Growth fields: chips, scratches, rust, grime (all 2.56 m) and blotch (5.12 m), of one pixel size.
    std::array<Registration, 5> breakup{};
    /// Old-coat fields (maps coatMaps), all of one pixel size; a room takes one (coatField). Empty: no old
    /// coats.
    std::vector<Registration> coats;
    Registration brushwork; ///< Tone maps brushworkMaps of every top coat; no maps when the pack has none.
    std::map<std::string, LayeredBase> bases;
};
/// @brief Read the pack catalog.json names under "layers"; an empty pack when it names none.
/// @param materials The staged `assets/materials` folder; every path in the result is relative to it.
/// @throws std::exception on a malformed manifest, a missing file or mismatched layer sizes.
LayerPack loadLayerPack(const std::filesystem::path& materials);
} // namespace prkos::paint
