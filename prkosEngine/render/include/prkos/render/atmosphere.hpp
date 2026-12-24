/// @file
/// @brief One optical scene per world. The caller owns gameplay events and all effect instances.
/// @code
/// Atmosphere air(device, assets, geometry);
/// air.begin(frame, environment, painter, look, actors);
/// effects.setQuality(air.plan.simulation);
/// const auto& products = effects.beginFrame(frame, air.inputs);
/// level.atmosphere = air.draw(look, products, effects.medium());
/// @endcode
#pragma once
#include "prkos/aether/worldMasks.hpp"
#include "prkos/render/aetherGpu.hpp"
#include "prkos/render/painterlyRenderer.hpp"

namespace prkos::vegetation {
struct Field;
struct View;
} // namespace prkos::vegetation
namespace prkos::render {
struct Environment {
    aether::WorldFog fog{};
    WorldPoint wind{.3, 0};
    aether::WorldQuality quality{};
    std::optional<aether::ObstacleShape> wall{}; ///< An additional barrier for interactive experiments.
};
/// Optional independently simulated effects. Both pools share one optical solve.
struct AdditionalEffects {
    const aether::FrameProducts* products{};
    const aether::Medium* medium{};
    bool isolated{}; ///< Hide the primary effects during a controlled run.
    std::optional<std::uint32_t> solo{};
};
class Atmosphere {
public:
    /// The device and immutable world geometry must outlive this instance.
    Atmosphere(SDL_GPUDevice* device, const std::filesystem::path& assets, aether::WorldGeometry world);
    ~Atmosphere();
    /// Compile once. Interactive tools may poll without blocking.
    bool warm(bool wait);
    bool warming() const;
    /// Decode an effect's sprite sheets during loading, before the first draw.
    void preloadPictures(const aether::EffectDefinition& effect);
    /// Forget decoded atlases after an asset reload. New keys retire stale GPU uploads.
    void reloadPictures();
    /// Borrow the current vegetation for the next begin only. Empty inputs remove it.
    void plants(const vegetation::Field& field, const vegetation::View& view, const paint::GrassPass* grass);
    /// Supply collision before stepping and collect all lamps that reach the extended view.
    void begin(const aether::FrameContext& frame, const Environment& env, paint::PainterlyRenderer& painter,
               const paint::Appearance& look, std::span<const paint::ModelInstance> actors);
    /// Return borrowed layers for this viewport and offer tagged effect lights to the scene materials.
    paint::AtmosphereLayer draw(paint::Appearance& look, const aether::FrameProducts& effects,
                                const aether::Medium& medium, const AdditionalEffects& extra = {});
    /// Display mask selected this frame. Byte count excludes transfer targets and temporary CPU samples.
    struct {
        aether::FogEdges mode{};
        int detailed{}, tiles{};
        std::size_t bytes{};
        bool preparing{};
    } edges;
    aether::TargetPlan plan;
    aether::FrameInputs inputs{};
    AetherGpuFrame last;
    std::size_t lights{}, casters{}, plantCasters{};

private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace prkos::render
