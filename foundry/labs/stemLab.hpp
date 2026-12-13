#pragma once
/// @file
/// @brief Neutral Foundry inspector for RIOT Engine's reference-driven geological stems.
#include "riot/procgen/legacyTerrain/rockStem.hpp"
#include "terrainLab.hpp"

namespace foundry {
/// @brief Window-thread owner of one study, its context bank and immutable generated display geometry.
class StemLab {
public:
    /// @brief Read the selected stem file and generate once. Window and renderer outlive the inspector.
    StemLab(const TerrainOptions& options, SDL_Window* window, SDL_Renderer* renderer);
    /// @brief Restore the requested metric camera or fit the platform and root.
    void fit(riot::Camera& camera, const riot::Viewport& view) const;
    /// @brief Forward native UI input. Returns true when the shared camera should ignore the event.
    bool event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view);
    /// @brief Project cached metric triangles; capture omits the interactive panel.
    void draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
              bool capture);

private:
    void rebuild();
    TerrainOptions options;
    riot::legacyTerrain::StemInput input;
    riot::legacyTerrain::RockStem cache;
    const riot::legacyTerrain::StemGeometry* rock{}; ///< Borrowed from cache, refreshed on a changed study.
    riot::legacyTerrain::Land bank;
    EditorUi ui;
    std::vector<SDL_Vertex> vertices;
    bool diagnostics{}, why{};
};
} // namespace foundry
