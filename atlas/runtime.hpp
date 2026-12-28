/// @file
/// @brief Optional development overlay. The game owns one per world, on its SDL thread.
/// @code
/// atlas::Runtime console(window, renderer, assets, 16.67, "panels");
/// console.begin(frame, tick, elapsed);
/// // ... console.draw(scene) before present, console.end(...) afterwards.
/// @endcode
#pragma once
#include "atlas/core.hpp"
#include "atlas/rhizomeConsole.hpp"
#include "prkos/render/atmosphere.hpp"
#include "prkos/render/grass.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"
#include "prkos/sokrat/quality.hpp"
#include <filesystem>
#include <memory>

namespace atlas {
namespace paint = prkos::paint;
struct Scene {
    prkos::Camera camera;
    prkos::Viewport viewport;
    paint::RenderStats draw;
    paint::TerrainLayerStats terrain;
    paint::GrassStats grass;
    paint::Detail rock, shadow;
    paint::Occlusion occlusion;
    int grid{}, memoryMiB{}, actors{}, flowers{}, cells{};
    bool nearBuildings{}, adaptive{}, vegetation{};
    Id tick{};
};
/// Input ownership survives closing a panel until the corresponding release.
struct Input {
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    std::array<bool, 256> buttons{};
    bool capture(const SDL_Event& event, bool keyboard, bool mouse);
};
class Runtime {
public:
    Runtime(SDL_Window* window, SDL_Renderer* renderer, const std::filesystem::path& assets, double target,
            std::string_view mode, const std::filesystem::path& level = {},
            prkos::render::Atmosphere* atmosphere = nullptr);
    ~Runtime();
    bool event(const SDL_Event& event);
    bool active() const;
    bool panels() const;
    /// Path requested by the user until the game switches worlds or reports a load error.
    const std::filesystem::path& levelRequest() const;
    /// Keep the current world and return the load dialog to editing.
    void levelFailed(const char* problem);
    /// How to describe the level's buildings as surfaces to grow over. Called on a worker, when RHIZOME is
    /// on.
    void surfaces(RhizomeConsole::Source source) {
        surfaceSource = std::move(source);
    }
    /// Follow a RHIZOME recipe of the assets without a panel, with `seconds` of its clock passed at once.
    /// `look` names layers and a tab of its panel (RhizomeConsole::look).
    void follow(const std::filesystem::path& recipe, double seconds, std::string_view look = {});
    /// The lines to draw on the buildings in this frame. Valid until the next begin().
    std::span<const paint::LineSpan> lines() const;
    void begin(Id frame, Id tick, double elapsed);
    double time(double seconds);
    bool fly() const;
    bool hold() const;
    bool overdraw() const;
    paint::Occlusion mode(paint::Occlusion original) const;
    void decision(const prkos::sokrat::QualityDecision& value);
    paint::ViewInspection* inspection();
    /// Apply preview overrides before the world masks and material lamps are prepared.
    bool editEnvironment(prkos::render::Environment& environment, std::vector<paint::Lamp>& lamps);
    /// Advance the isolated preview pool using the same optical scene as gameplay.
    prkos::render::AdditionalEffects preview(const prkos::aether::FrameContext& frame, Id tick);
    void effectsDone(double ms);
    void simulationDone();
    void draw(const Scene& scene);
    void presenting();
    void end(double workMs);
    void report() const;

private:
    struct State;
    std::unique_ptr<State> state;
    Input input;
    SDL_Window* window;
    SDL_Renderer* renderer;
    std::filesystem::path assets, level;
    double target;
    Id epoch;
    prkos::render::Atmosphere* atmosphere;
    RhizomeConsole::Source surfaceSource;
    RhizomeConsole& rhizome();
    void wake(std::string_view mode);
};
} // namespace atlas
