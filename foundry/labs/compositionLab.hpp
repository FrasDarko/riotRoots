#pragma once
/// @file
/// @brief Native visual review of grounded geological compositions before editor integration.
#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include "terrainLab.hpp"

namespace foundry {
/// @brief Window-thread inspector of one immutable study and its original authored routes.
class CompositionLab {
public:
    /// @brief Load the study and validate its geometry once. SDL objects outlive the inspector.
    CompositionLab(const TerrainOptions& options, SDL_Window* window, SDL_Renderer* renderer);
    /// @brief Restore the study's metric review camera, respecting an explicit focus override.
    void fit(riot::Camera& camera, const riot::Viewport& view) const;
    /// @brief Process native tooltip, diagnostic and navigation input. Return true when consumed.
    bool event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view);
    /// @brief Submit neutral triangles and optionally overlay actual authored routes and protected spaces.
    void draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
              bool capture);

private:
    std::array<double, 3> framing{};
    riot::legacyTerrain::CompositionInput input;
    riot::legacyTerrain::RockComposition geology;
    EditorUi ui;
    std::vector<SDL_Vertex> vertices;
    bool diagnostic{}, why{};
};
} // namespace foundry
