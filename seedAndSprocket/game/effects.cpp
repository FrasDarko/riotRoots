#include "game/game.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket {
namespace fx = prkos::aether;

void Game::playEffects() {
    if (!options.aether) {
        return;
    }
    // Consume this session step's events once, even if a paused view is drawn several times.
    for (const auto& event : session.events()) {
        const bool burst = event.kind == play::PlayEvent::Kind::Burst;
        if (!burst && event.kind != play::PlayEvent::Kind::Struck &&
            event.kind != play::PlayEvent::Kind::ThingStruck) {
            continue;
        }
        const auto seed = std::uint32_t(session.fixedSteps()) ^ event.seed ^ event.thing;
        const auto h = particles.create(burst ? "furnace-burst" : "spark-burst",
                                        {.position = levelArena.toMetres(event.point)}, seed);
        if (h) {
            particles.start(h);
            particles.release(h);
            queuedFx = true;
        }
    }
}

prkos::paint::AtmosphereLayer Game::drawEffects(const prkos::Camera& view, const prkos::Viewport& viewport,
                                                const prkos::paint::GrassPass* grass) {
    const auto start = SDL_GetTicksNS();
    const auto& authored = world.atmosphere();
    prkos::render::Environment env{};
    if (options.aether) {
        env.fog.density = float(options.fog.value_or(authored.density));
        env.fog.gradient = options.fog ? 0.f : float(authored.gradient);
        env.fog.referenceY = authored.referenceY;
        env.fog.colour = authored.colour;
    }
    env.wind = authored.wind;
    env.quality.method = options.shadowMethod;
    env.quality.edges = options.fogEdges;
    constexpr std::array widths{768, 640, 512, 448, 384, 320, 256};
    constexpr std::array limits{192, 160, 128, 128, 96, 64, 64};
    env.quality.step = quality.aetherStep();
    env.quality.outputWidth = widths.at(std::size_t(env.quality.step));
    env.quality.lightLimit = limits.at(std::size_t(env.quality.step));
    // At overview scale keep the light cascade within 128 cells. The display mask still uses
    // the full viewport. Separate thresholds avoid reallocating targets when the zoom settles.
    const auto visible = fx::visibleRect({view, viewport});
    wideAtmosphere = visible.width() >= (wideAtmosphere ? 40. : 48.);
    if (wideAtmosphere) {
        env.quality.outputWidth = std::min(env.quality.outputWidth, 512);
        env.quality.lightLimit = std::min(env.quality.lightLimit, 128);
    }
    // Keep fine fog edges and sprites while limiting the persistent fields stepped during bursts.
    env.quality.simulationWidth = std::min(env.quality.outputWidth, wideAtmosphere ? 384 : 512);
    bool preview = false;
#ifdef PRKOS_ATLAS
    preview = diagnostics.editEnvironment(env, look.lamps);
#endif
    const double now = session.simulatedSeconds();
    const double seconds = std::max(0., now - effectsTime);
    effectsTime = now;
    if (!preview && !env.fog.density && !env.fog.gradient && !queuedFx && !particles.telemetry().instances &&
        !particles.medium().hasSmoke()) {
        return {};
    }
    fx::FrameContext frame{};
    frame.frame = frameId;
    frame.current = {view, viewport};
    frame.previous = previousFx ? previousFxView : frame.current;
    previousFx = true;
    previousFxView = frame.current;
    frame.output = {viewport.pixelWidth, viewport.pixelHeight};
    frame.elapsedSeconds = seconds;
    frame.paused = seconds == 0;
    frame.cameraCut = !visible.expanded(visible.width())
                           .contains(frame.previous.camera.center.x, frame.previous.camera.center.y);
    frame.marginM = std::min(4.5, visible.width() * .5);
    if (vegetation && vegetationRenderer && (!options.grassLab || vegetation->grass.enabled)) {
        air.plants(vegetation->field, vegetation->view, grass);
    }
    air.begin(frame, env, painter, look, cast.instances());
    auto config = particles.medium().settings();
    config.atmosphere = env.fog.density;
    config.atmosphereGradient = env.fog.gradient;
    config.atmosphereReferenceY = env.fog.referenceY;
    config.wind = env.wind;
    particles.medium().configure(config);
    particles.setQuality(air.plan.simulation);
    const auto& products = particles.beginFrame(frame, air.inputs);
    queuedFx = false;
    prkos::render::AdditionalEffects extra{};
#ifdef PRKOS_ATLAS
    if (preview) {
        extra = diagnostics.preview(frame, session.fixedSteps());
    }
#endif
    auto texture = air.draw(look, products, particles.medium(), extra);
    if (!air.last.error.empty() && !failedFx) {
        SDL_Log("Aether failed: %s", air.last.error.c_str());
        failedFx = true;
    }
    if (!reportedFx && texture) {
        SDL_Log(
            "Aether world method=%s requested=%s transfer=%d lights=%zu capsules=%zu plants=%zu grid=%dx%d",
            fx::shadowChoice(air.last.shadows)->key, fx::shadowChoice(env.quality.method)->key,
            int(air.last.reference.transferRan), air.lights, air.casters, air.plantCasters,
            air.plan.light.map.size.width, air.plan.light.map.size.height);
        SDL_Log("Aether fog edges=%s tiles=%d/%d mask_bytes=%zu", fx::fogEdgeChoice(air.edges.mode)->key,
                air.edges.detailed, air.edges.tiles, air.edges.bytes);
        reportedFx = true;
    }
#ifdef PRKOS_ATLAS
    diagnostics.effectsDone(double(SDL_GetTicksNS() - start) * 1e-6);
#else
    (void)start;
#endif
    return texture;
}
} // namespace seedAndSprocket
