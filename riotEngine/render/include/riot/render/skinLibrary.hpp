#pragma once
/// @file
/// @brief Editable metric surface treatments and PNG registrations for native architecture.
/// @details A skin is a JSON file under `materials/skins`. Each role (wall, rear, floor, ...) may tint,
/// scale, rotate and weather the built-in material of the pieces drawn in it, or bring its own image
/// set with the physical size and relief it was painted at.
/// @code
/// const auto library = riot::paint::loadSkins(assets / "materials", catalog);
/// const auto& wall = library.finish("riot-roots-a", riot::paint::SkinRole::Wall);
/// if (wall.texture >= 0) {
///     const auto& maps = library.textures[size_t(wall.texture)].registration; // PNGs, sizeM, reliefM
/// }
/// @endcode
#include "riot/render/painterlyMesh.hpp"

namespace riot::paint {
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
struct ArchitecturalSkin {
    std::string label;
    std::array<SkinFinish, static_cast<size_t>(SkinRole::Count)> roles{};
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
    std::vector<std::string> diagnostics;
    /// @return Effective role parameters, falling back to Foundry steel for unavailable names.
    const SkinFinish& finish(const std::string& name, SkinRole role) const;
};
/// @brief Read JSON files under materials/skins and validate optional PNG map paths and metric settings.
/// @note Load on startup or explicit reload, never during navigation. Only the definitions are read:
/// the renderer decodes an image set when a visible room first uses it.
SkinLibrary loadSkins(const std::filesystem::path& materials, const Catalog& catalog);
} // namespace riot::paint
