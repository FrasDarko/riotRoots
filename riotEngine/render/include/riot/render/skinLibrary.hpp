#pragma once
/// @file
/// @brief Editable metric surface treatments and PNG registrations for native architecture.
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
    std::string textureKey{};           ///< Shared image-set key; empty reuses a built-in GPU resource.
};
/// @brief Named role table. Omitted roles keep the material, registration and full opacity.
struct ArchitecturalSkin {
    std::string label;
    std::array<SkinFinish, static_cast<size_t>(SkinRole::Count)> roles{};
};
/// @brief One immutable reload snapshot. Invalid definitions yield diagnostics and the established finish.
struct SkinLibrary {
    std::map<std::string, ArchitecturalSkin> skins;
    std::map<std::string, Registration> textures;
    std::vector<std::string> diagnostics;
    /// @return Effective role parameters, falling back to Foundry steel for unavailable names.
    const SkinFinish& finish(const std::string& name, SkinRole role) const;
};
/// @brief Read JSON files under materials/skins and validate optional PNG map paths and metric settings.
/// @note Load on startup or explicit reload, never during navigation.
SkinLibrary loadSkins(const std::filesystem::path& materials, const Catalog& catalog);
} // namespace riot::paint
