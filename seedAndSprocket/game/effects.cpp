#include "game/game.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket {
namespace fx = prkos::aether;

double Game::fogDensity() const {
    return fogOverride.value_or(options.fog.value_or(world.atmosphere().density));
}

void Game::emitEffect(std::string_view id, prkos::WorldPoint point, std::uint32_t seed, bool fire) {
    const auto h = particles.create(id, {.position = point}, seed);
    if (h) {
        if (!fire) {
            particles.setParameter(h, EnemyEffects::fire, 0);
        }
        particles.start(h);
        particles.release(h);
        queuedFx = true;
    }
}

void Game::explodeAt(prkos::WorldPoint point) {
    // Clicks on a lip or wall face can land just inside its solid cells. Put the
    // emitter on the nearest open side so the first sparks can leave the surface.
    if (levelArena.solidAt(point)) {
        constexpr double cell = 1. / arena::LevelArena::cellsPerMetre;
        const auto origin = point;
        for (int i = 1; i <= 25 && levelArena.solidAt(point); ++i) {
            const double d = i * cell;
            for (auto p : {prkos::WorldPoint{origin.x, origin.y - d},
                           {origin.x - d, origin.y},
                           {origin.x + d, origin.y},
                           {origin.x, origin.y + d}}) {
                if (!levelArena.solidAt(p)) {
                    point = p;
                    break;
                }
            }
        }
        if (levelArena.solidAt(point)) {
            SDL_Log("Explosion inside solid ground at %.2f %.2f", point.x, point.y);
            return;
        }
    }
    emitEffect("furnace-burst", point, ++manualBursts);
}

void Game::playEffects() {
    if (!options.aether) {
        return;
    }
    // Consume this session step's events once, even if a paused view is drawn several times.
    for (const auto& event : session.events()) {
        const bool burst = event.kind == play::PlayEvent::Kind::Burst;
        // (what an enemy shows when it is struck is its own: no sparks)
        if (!burst && event.kind != play::PlayEvent::Kind::Struck) {
            continue;
        }
        const auto seed = std::uint32_t(session.fixedSteps()) ^ event.seed ^ event.thing;
        emitEffect(burst ? "furnace-burst" : "spark-burst", levelArena.toMetres(event.point), seed);
    }
    const auto viewport = window.viewport();
    const auto seen = [&](prkos::math::Vec2 at) {
        const auto place = levelArena.toMetres(at);
        return prkos::platform::drawable(viewport) &&
               fx::visibleRect({shown, viewport}).expanded(1).contains(place.x, place.y);
    };
    for (const auto& event : foes.events()) {
        using Kind = enemies::EnemyEvent::Kind;
        // (they divide all over the level, all the time: only what is in the picture is shown)
        if (event.kind == Kind::Exploded || event.kind == Kind::Collided ||
            (event.kind == Kind::Divided && seen(event.position))) {
            emitEffect(EnemyEffects::endOf(event.what), levelArena.toMetres(event.position),
                       std::uint32_t(session.fixedSteps()) ^ event.enemy, event.kind == Kind::Exploded);
        }
    }
}

void Game::sketchLaunches() {
    std::vector<SketchedLaunch> launches;
    for (int i = 0; i < session.batterCount(); ++i) {
        const int aimed = session.batter(i).clock.aim();
        for (const int aim : {0, 1, -1}) { // where each of the keys would send it
            const auto launch = session.launchOf(i, aim);
            if (!launch || (aim != aimed && launch->target == 0)) {
                continue;
            }
            const auto enemy = std::ranges::find(foes.all(), launch->thing, &enemies::Enemy::thing);
            if (enemy != foes.all().end()) {
                launches.push_back({.enemy = launch->thing,
                                    .from = levelArena.toMetres(launch->from),
                                    .target = launch->target,
                                    .targetAt = levelArena.toMetres(launch->targetAt),
                                    .aimed = aim == aimed,
                                    .explosion = effects.find(EnemyEffects::endOf(enemy->kind))});
            }
        }
    }
    launchSketch.show(launches, session.simulatedSeconds());
}

prkos::paint::AtmosphereLayer Game::drawEffects(const prkos::Camera& view, const prkos::Viewport& viewport,
                                                const prkos::paint::GrassPass* grass) {
    const auto start = SDL_GetTicksNS();
    const auto& authored = world.atmosphere();
    prkos::render::Environment env{};
    if (options.aether) {
        env.fog.density = float(fogDensity());
        env.fog.gradient = options.fog ? 0.f : float(authored.gradient);
        if (fogOverride) {
            // Keep the level's vertical profile, including a true zero at the bottom of the slider.
            const double scale =
                authored.density > 0 ? *fogOverride / authored.density : double(*fogOverride > 0);
            env.fog.gradient = float(std::clamp(env.fog.gradient * scale, -1., 1.));
        }
        env.fog.referenceY = authored.referenceY;
        env.fog.colour = authored.colour;
    }
    env.wind = authored.wind;
    env.quality.method = options.shadowMethod;
    env.quality.actors = options.fogActors;
    env.quality.shadows = options.fogShadows;
    env.quality.edges = options.fogEdges;
    // Particles, rays and fog are drawn with every pixel of the window. Only the light with its shadows
    // and the simulated smoke get coarser under load.
    constexpr std::array smokeWidths{512, 512, 512, 512, 448, 384};
    constexpr std::array limits{192, 192, 192, 160, 128, 96};
    static_assert(smokeWidths.size() == fx::lastTransferStep + 1 && limits.size() == smokeWidths.size());
    env.quality.step = quality.aetherStep();
    env.quality.outputWidth = 0;
    env.quality.lightLimit = limits.at(std::size_t(env.quality.step));
    // At overview scale keep the light cascade within 128 cells. Separate thresholds avoid reallocating
    // targets when the zoom settles.
    const auto visible = fx::visibleRect({view, viewport});
    wideAtmosphere = visible.width() >= (wideAtmosphere ? 40. : 48.);
    if (wideAtmosphere) {
        env.quality.lightLimit = std::min(env.quality.lightLimit, 128);
    }
    env.quality.simulationWidth =
        std::min(smokeWidths.at(std::size_t(env.quality.step)), wideAtmosphere ? 384 : 512);
    env.quality.adaptiveSmoke = options.adaptiveSmoke || wideAtmosphere;
    if (options.aether) {
        // Their light reaches into the view from a little outside it.
        queuedFx |= enemyEffects.follow(foes, levelArena, particles, visible.expanded(2.5));
        const double playedSeconds = session.simulatedSeconds();
        sketchLaunches();
        queuedFx |= launchTrails.show(particles, levelArena, playedSeconds);
        for (BatTrail& trail : batTrails) {
            queuedFx |= trail.shine(particles, levelArena.originM(), look.perspective.rise, playedSeconds);
        }
    }
    bool preview = false;
#ifdef PRKOS_ATLAS
    preview = diagnostics.editEnvironment(env, look.lamps);
#endif
    const double now = session.simulatedSeconds();
    const double seconds = std::max(0., now - effectsTime);
    effectsTime = now;
    if (!preview && !env.fog.density && !env.fog.gradient && !queuedFx && launchSketch.empty() &&
        !particles.telemetry().instances && !particles.medium().hasSmoke()) {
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
    // The smoke grid follows the camera. Sparks keep the arena's 2 cm resolution even
    // outside that grid. The optional ATLAS wall is additional to the level geometry.
    const auto& products = particles.beginFrame(frame, air.inputs);
    queuedFx = false;
    particleContacts += std::size_t(particles.telemetry().contacts);
    prkos::render::AdditionalEffects extra{};
    if (!launchSketch.empty()) {
        extra.products = &launchSketch.products();
    }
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
