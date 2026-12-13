#pragma once
/// @file
/// @brief Window-thread inspector for native land geometry and its independent gameplay evidence.
#include "ui/editorUi.hpp"
#include "riot/procgen/legacyTerrain/rockStem.hpp"
#include "view/terrainCanvas.hpp"
namespace foundry {
/// Geometry-only views. Collision shows the neutral segments from the authored route document.
enum class TerrainView { Silhouette, Routes, Diagnostics, Collision, Painted };
/// @brief Command-line initial inspection state. Focus width is in metres, zero fits all routes.
struct TerrainOptions {
    std::filesystem::path file;
    std::filesystem::path frameReport; ///< Optional explicit Full HD benchmark output.
    riot::legacyTerrain::Style style = riot::legacyTerrain::Style::Mixed;
    riot::legacyTerrain::Variation variation = riot::legacyTerrain::Variation::WindCarved;
    riot::legacyTerrain::Depth depth = riot::legacyTerrain::Depth::Adaptive;
    riot::legacyTerrain::StemMethod stemMethod = riot::legacyTerrain::StemMethod::Independent;
    std::optional<std::uint32_t> stemSeed; ///< A command-line override takes precedence over the study file.
    bool stemOnly{}; ///< Isolate the generated contour for registered comparison captures.
    bool proxy = true;
    TerrainView view = TerrainView::Painted;
    riot::paint::Appearance appearance;
    std::uint32_t seed = 37;
    riot::WorldPoint center{};
    double widthM{};
};
/// @brief Inspect one authored document using cached geometry and the existing Foundry compositor.
/// @details All methods run on the SDL thread. Input and the completed land own their metric data.
class TerrainLab {
public:
    /// @brief Load the fixture, generate the selected interpretation and bind UI to the borrowed window.
    TerrainLab(TerrainOptions options, SDL_Window* window, SDL_Renderer* renderer);
    /// @brief Fit to authored bounds or the requested metric inspection width without geometry changes.
    void fit(riot::Camera& camera, const riot::Viewport& view) const;
    /// @brief Process UI and inspector shortcuts. Return true if the event belongs to this inspector.
    bool event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view);
    /// @brief Draw cached strips and selected evidence, then composite the native inspector controls.
    void draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
              bool capture);

    /// @brief Replay a Full HD fixed pan and zoom, recording CPU and present boundaries.
    /// @details Runs only on explicit benchmark requests. CSV output is owned by the caller's selected path.
    void benchmark(Graphics& graphics, riot::Camera camera);

    /// @return Whether one or more geological map triples are being prepared on the device worker.
    bool loadingMaterials() const {
        return materialStats.pending;
    }

private:
    void rebuildScene();
    [[nodiscard]] std::optional<riot::legacyTerrain::Land::Key> closestSection(const riot::Camera& camera) const;
    void sampleLocalMaterial(const riot::Camera& camera);
    std::optional<riot::legacyTerrain::Land::Key>
        mineralSample; ///< Stable section override for this inspection session.

    std::vector<riot::paint::Instance> paintedScene;
    riot::paint::RenderStats materialStats{};
    riot::paint::Appearance previousAppearance{};
    riot::Camera previousCamera{};
    int previousWidth{}, previousHeight{};
    bool cached{}, profiling{};
    void panel(riot::Camera& camera, const riot::Viewport& view);
    TerrainOptions options;
    riot::legacyTerrain::Document document;
    riot::legacyTerrain::Land land;
    EditorUi ui;
    std::vector<SDL_Vertex> vertices;
    bool showWhy{};
};
} // namespace foundry
