#pragma once
/// @file
/// @brief Editable metric surface treatments and PNG registrations for native architecture.
/// @details A skin is a JSON file under `materials/skins`. Each role (wall, rear, floor, ...) may tint,
/// scale, rotate and weather the built-in material of the pieces drawn in it, or bring its own image
/// set with the physical size and relief it was painted at. A role may also name a `base` of the
/// layered pack (prkos/render/layerPack.hpp), with a `paint` colour for a paintable base, the older
/// `coats` of paint under it (up to three colours, outermost first) and how much of them shows (`peel`),
/// and the amounts of `stains` (in `stainColour`), `damage` and `corrosion` it is weathered by, each 0
/// to 1. A role may
/// list several finishes: the n-th entries of all roles form scheme n, and every room keeps one scheme,
/// chosen by its identity.
/// @code
/// const auto library = prkos::paint::loadSkins(assets / "materials", catalog);
/// const std::uint32_t room = prkos::localSeed(0, {std::u16string_view(u"hall")});
/// const auto& wall = library.finish("seed-and-sprocket-a", prkos::paint::SkinRole::Wall, room);
/// if (wall.texture >= 0) {
///     const auto& maps = library.textures[size_t(wall.texture)].registration; // PNGs, sizeM, reliefM
///     const auto shift = prkos::paint::patternShift(prkos::paint::SkinRole::Wall, room); // in repeats
///     const auto tone = prkos::paint::panelTone(prkos::paint::SkinRole::Wall, room, 3);   // times tint
/// }
/// if (wall.weathering[3] > 0) { // old coats in wall.coats show through its paint
///     const auto field = prkos::paint::coatField(prkos::paint::SkinRole::Wall, room,
///     library.layers.coats.size());
/// }
/// @endcode
#include "prkos/render/layerPack.hpp"
#include <cstdint>

namespace prkos::paint {
/// @brief Shader parameters in linear colour, metric scale factors, and radians represented by cosine/sine.
struct SkinFinish {
    std::array<float, 3> tint{1, 1, 1}; ///< Linear RGB multipliers from zero to three.
    float wear{}, relief = 1;           ///< Weathering fraction and multiplier on registered relief.
    float scaleX = 1, scaleY = 1;       ///< Positive multipliers on the registered metric repeat lengths.
    float cosine = 1, sine{}; ///< Local UV rotation, also used to transform the sampled normal back.
    float opacity = 1,
          transmission = 1;     ///< Coverage fraction and multiplier for transmitted rear-window light.
    float returnShade = .16f;   ///< Fraction of the rear sheet shaded beside the architectural returns.
    float daylightReach = .64f; ///< Normalized vertical extent of the transition in a rear window.
    float roughness = 1;        ///< Multiplier on the registered roughness: below one is glossier.
    /// Weathering of a layered base, each 0 to 1: stains, damage, corrosion and peel, the share of its paint
    /// flaked off to the older coats (prkos/render/layerPack.hpp).
    std::array<float, 4> weathering{};
    /// The older coats under the paint, outermost first: linear multipliers on the neutral base, as `tint`
    /// is for the paint. Only a painted base has them.
    std::array<std::array<float, 3>, 3> coats{};
    int brushwork = -1; ///< The paint's brush strokes (LayeredBase::brushwork); -1 unpainted.
    std::array<float, 3> stainColour{.13f, .09f, .055f}; ///< Linear colour stains darken towards.
    /// Layers of a layered base: outer and inner substrate, surface rust and scale (LayeredBase); -1 none.
    std::array<int, 4> layers{-1, -1, -1, -1};
    bool layered{}; ///< The role's image set is a layered base, with an id map and weathering.
    std::optional<Material> material{}; ///< Empty preserves the source batch and its registration.
    bool fitting{};   ///< The material is a fitting (it never repeats, as a rivet): it replaces only itself.
    int texture = -1; ///< Index into SkinLibrary::textures of the role's own image set, or -1.
    /// @return Whether the role's material and image set apply to a batch drawn with `slot`.
    bool replaces(Material slot) const {
        return material && (!fitting || *material == slot);
    }
};
/// @brief Named role table. Omitted roles keep the material, registration and full opacity; an omitted
/// `wainscot` (the rear wall below its sill) repeats `rear`.
/// @details Every role holds one to eight finishes. Scheme k uses finish `k % size` of each role, so a
/// role with fewer entries repeats them while the others change.
struct ArchitecturalSkin {
    std::string label;
    std::array<std::vector<SkinFinish>, static_cast<size_t>(SkinRole::Count)> roles{};
    size_t schemes = 1; ///< The longest role list.
};
/// @brief An image set a skin brings: its PNGs, pixel size, physical size in metres and relief depth.
struct SkinTexture {
    std::string key; ///< Same files, revisions and sizes give the same key, across skins and reloads.
    Registration registration;
};
/// @brief One immutable reload snapshot. Invalid definitions yield diagnostics and the established finish.
struct SkinLibrary {
    std::map<std::string, ArchitecturalSkin> skins;
    std::vector<SkinTexture> textures; ///< Each distinct image set once, shared by every role using it.
    LayerPack layers; ///< The layered pack roles take their bases from, and its shared layers.
    std::vector<std::string> diagnostics;
    /// @param variation The room's key (Instance::variation); it picks one of the skin's schemes.
    /// @return Effective role parameters, falling back to Foundry steel for unavailable names.
    const SkinFinish& finish(const std::string& name, SkinRole role, std::uint32_t variation = 0) const;
};
/// @brief Where a room's pattern starts, so neighbouring rooms and roles sharing an image set do not
/// repeat the same marks in step.
/// @return Shift in repeats along U and V. Roles painted as profiles across their width (edge, trim,
/// frame, seam) shift only along U; fittings and glass are never shifted.
std::array<float, 2> patternShift(SkinRole role, std::uint32_t variation);
/// @brief Which of a pack's old-coat fields (LayerPack::coats) a room's role peels along, so that
/// neighbouring rooms and roles do not flake in the same shapes.
/// @return An index below `fields`, or 0 when there are none.
std::uint32_t coatField(SkinRole role, std::uint32_t variation, size_t fields);
/// @brief A small tone difference between neighbouring sheets, as if each were painted on its own.
/// @param element The piece (Batch::element) within the room.
/// @return Linear RGB multipliers within a few percent of one; exactly one for fittings and glass.
std::array<float, 3> panelTone(SkinRole role, std::uint32_t variation, std::uint32_t element);
/// @brief Read JSON files under materials/skins and the layered pack catalog.json names, and validate
/// optional PNG map paths and metric settings.
/// @note Load on startup or explicit reload, never during navigation. Only the definitions are read:
/// the renderer decodes an image set when a visible room first uses it.
SkinLibrary loadSkins(const std::filesystem::path& materials, const Catalog& catalog);
} // namespace prkos::paint
