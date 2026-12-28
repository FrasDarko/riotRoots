#include "game/game.hpp"

#include "director/tuningFile.hpp"

#include "enemies/levelRooms.hpp"
#include "enemies/pollenOrb.hpp"
#include "game/aimDrawing.hpp"
#include "game/cornerDrawing.hpp"
#include "game/sliderDrawing.hpp"
#include "play/defaultMovement.hpp"
#include "play/playState.hpp"
#include "play/tuningFile.hpp"
#include "prkos/motion/layers/animation.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <span>
#include <sstream>
#include <stdexcept>

namespace seedAndSprocket {
namespace {
using prkos::platform::checkSdl;

std::filesystem::path levelToLoad(const Options& options) {
    if (options.lanternHall) {
        return prkos::platform::assetRoot() / "levels/demos/lantern-hall.json";
    }
    if (options.meadowLab) {
        return prkos::platform::assetRoot() / "levels/examples/nursery_meadow_lab.json";
    }
    if (options.practice && options.level.empty()) {
        return prkos::platform::assetRoot() / "levels/demos/three-rooms.json";
    }
    if (options.grassLab && options.level.empty()) {
        return prkos::platform::assetRoot() / "levels" / "examples" /
               (options.fullGrass ? "nursery_grass_lab_100m.json" : "nursery_grass_lab.json");
    }
    return options.level.empty() ? prkos::platform::assetRoot() / "levels" / "examples" / "rock-gallery.json"
                                 : options.level;
}

/// How wide the follow camera shows the level, metres: a 1.75 m batter fills a third of the height.
constexpr double followWidthM = 8;
/// The same in `--practice`: most of a room, for strikes that cross it.
constexpr double practiceWidthM = 25;
/// The place in a level (`prkos::LevelPlace`) where the first Crawler starts.
constexpr std::u16string_view crawlerStartPlace = u"crawler-start";
/// Metres above her feet her middle is.
constexpr double middleAboveFeetM = 1.2;
/// The frame the scripted player's session runs at.
constexpr double demoFrameSeconds = 1.0 / 60;

arena::StartOptions startOf(const Options& options) {
    return {.spawnM = options.spawn, .batters = options.batters, .crawlers = options.crawlers};
}

play::SessionSetup setupOf(const Options& options) {
    // The keyboard drives batter 0 and Crawler 0; a second source (the first gamepad) the next ones, when
    // there are any. Alone, the pad joins the keyboard's source (see the constructor).
    const bool second = options.batters >= 2 || options.crawlers >= 2 || options.meadowCross;
    return {.batters = options.batters,
            .crawlers = options.crawlers,
            .sources = second ? 2 : 1,
            .sourceThatWaits = options.features.transition ? 0 : -1}; // the one the camera follows
}

SDL_GPUDevice* requireGpu(const prkos::platform::GraphicsDevice& graphics) {
    if (!graphics.gpu()) {
        throw std::runtime_error(
            "Seed & Sprocket needs a graphics adapter with Vulkan support; none was found.");
    }
    return graphics.gpu();
}

/// A digest of where every joint of every model stands, whether the view shows it or not.
std::uint64_t digestOfPoses(std::span<const prkos::paint::ModelInstance> instances) {
    std::uint64_t digest = play::digestStart;
    std::vector<double> numbers;
    for (const auto& instance : instances) {
        numbers.assign({instance.origin.x, instance.origin.y, instance.depthM});
        for (const auto& joint : instance.palette) {
            numbers.insert(numbers.end(), joint.begin(), joint.end());
        }
        digest = play::digestOf(numbers, digest);
    }
    return digest;
}
} // namespace

std::future<prkos::paint::VegetationScene> Game::preparePlants(const Options& request) {
    auto planting = world.vegetation();
    if (!planting.inGame || !world.terrain() || planting.density <= 0 ||
        (!planting.grass && !planting.flowers && !planting.moss && planting.patches.empty()))
        return {};
    return std::async(std::launch::async, [this, planting = std::move(planting), request,
                                           assets = prkos::platform::assetRoot(),
                                           file = levelToLoad(request)]() mutable {
        namespace g = prkos::grass;
        for (auto& bed : planting.patches) {
            if (!request.grassTest.empty() && request.grassTest != "walk")
                bed.flowers = false;
            if (request.meadowStyle == "legacy")
                continue;
            std::string name = request.meadowStyle == "off" ? "bujna" : request.meadowStyle;
            bool study = bed.id.starts_with("study-");
            if (study)
                name = bed.id == "study-0" ? "pitoma" : bed.id == "study-2" ? "divlja" : "bujna";
            if (bed.id == "finish")
                name = "pitoma";
            bed.style = name + ".grass.json";
            bed.flowers = false;
            if (bed.id == "first" || bed.id == "slope" || bed.id == "finish") {
                bed.strokes.clear();
                bed.region.reset();
            } else if (!bed.region) {
                // Keep deliberate holes, joins and narrow channels exactly as authored.
                auto style = g::preset(name == "pitoma" ? 0 : name == "divlja" ? 2 : 1);
                bed.region = style.profile->defaults;
                bed.region->threshold = 256;
                if (bed.id == "dense" || bed.id == "hundred") {
                    bed.region->tall = 1;
                    bed.region->visibility = 0;
                }
                if (bed.id == "west" || bed.id == "east")
                    bed.region->landings = {0, bed.right - bed.left};
            }
        }
        auto scene = prkos::paint::prepareVegetation(std::move(planting), world.terrain()->brief.seed,
                                                     world.ground(), assets, file);
        if (request.meadowLayers != "111111" || request.meadowSingle) {
            for (auto& obj : scene.patches) {
                auto& p = obj.patch;
                if (!p.style.profile)
                    continue;
                p.oneRow = request.meadowSingle;
                for (size_t i = 0; i < 6; ++i)
                    p.style.profile->enabled[i] &= request.meadowLayers[i] == '1';
                p.mesh();
            }
        }
        // The level document owns the editable history. Only the two live editing
        // demonstrations need a second copy after the mask and mesh are ready.
        for (auto& obj : scene.patches) {
            auto& bed = obj.patch.bed;
            if (obj.patch.style.profile &&
                (!request.grassLab || request.fullGrass || (bed.id != "bridge" && bed.id != "dense")))
                decltype(bed.strokes){}.swap(bed.strokes);
        }
        return scene;
    });
}
int Game::run(Options launch) {
    if (!launch.film.empty()) {
        const Film film = loadFilm(launch.film);
        launch.spawn = film.spawn ? film.spawn : launch.spawn;
        launch.crawlers = film.crawlers;
        launch.enemies = 0; // the film's own (Game::shoot)
        launch.width = 2 * film.cellWidth;
        launch.height = 2 * film.cellHeight;
        launch.features.quality = false;
    }
    prkos::platform::VideoSession video;
    prkos::platform::Window display({.title = "Seed & Sprocket",
                                     .width = launch.width,
                                     .height = launch.height,
                                     .hidden = launch.hidden});
    prkos::platform::GraphicsDevice device(display.handle());
    std::unique_ptr<World> prepared;
    for (;;) {
        LoadingScreen loading(display, device, levelToLoad(launch), !launch.hidden);
        if (!prepared) {
            prepared = loading.wait(std::async(std::launch::async, [&] {
                return std::make_unique<World>(levelToLoad(launch), loading.listener(),
                                               loading.roomCounter());
            }));
            if (!prepared) {
                return 0; // closed meanwhile
            }
        }
        loading.begin(LoadStage::Graphics);
        Game game(launch, display, device, std::move(prepared), loading);
        const int result = game.runWorld(loading);
#ifdef PRKOS_ATLAS
        if (game.nextWorld) {
            prepared = std::move(game.nextWorld);
            launch.level = game.loadingLevel;
            launch.lanternHall = false;
            // Lab scripts, spawn points and camera routes refer to the old level.
            launch.grassLab = launch.fullGrass = launch.meadowLab = launch.meadowCross = false;
            launch.sweep = false;
            launch.grassTest.clear();
            launch.grassMode.clear();
            launch.route.clear();
            launch.focus.reset();
            launch.spawn.reset();
            launch.explosions.clear();
            launch.crawlerSpawn.reset();
            launch.atlasMode = "panels";
            continue;
        }
#endif
        if (result != 4) {
            return result;
        }
        launch.level.clear();
        launch.fullGrass = !launch.fullGrass;
        launch.grassMode.clear();
        launch.focus.reset();
    }
}

#ifdef PRKOS_ATLAS
void Game::pollLevel() {
    const auto& request = diagnostics.levelRequest();
    try {
        if (!generation.valid()) {
            if (!request.empty()) {
                loadingLevel = request;
                generation = std::async(std::launch::async,
                                        [path = request] { return std::make_unique<World>(path); });
            }
        } else if (generation.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            // F12 can withdraw the request while the worker is still generating terrain.
            auto ready = generation.get();
            if (request == loadingLevel) {
                nextWorld = std::move(ready);
            }
        }
    } catch (const std::exception& error) {
        if (request == loadingLevel) {
            diagnostics.levelFailed(error.what());
        }
    }
}
#endif

Game::Game(const Options& requested, prkos::platform::Window& display,
           prkos::platform::GraphicsDevice& device, std::unique_ptr<World> prepared, LoadingScreen& loading)
    : options(requested), window(display), graphics(device),
      painter(requireGpu(graphics), graphics.renderer(), prkos::platform::assetRoot()),
      terrainLayer(requireGpu(graphics), prkos::platform::assetRoot()), world(std::move(*prepared)),
      air(requireGpu(graphics), prkos::platform::assetRoot(),
          {world.ground().rock, world.ground().taken, world.ground().structures, world.daylight().get(),
           std::span(world.ground().walks).first(world.ground().rockWalkCount), world.ground().panes}),
      effects(prkos::platform::assetRoot()), particles(effects, {.stepSeconds = stepSeconds,
                                                                 .maxSteps = 8,
                                                                 .particleCapacity = 4096,
                                                                 .instanceCapacity = 128,
                                                                 .idleFlow = false}),
      levelArena(world.ground(), world.bounds(), startOf(requested)),
      seedKinds(play::loadSeedKinds(prkos::platform::assetRoot() / "seeds" / "kinds.json", behaviours)),
      session(levelArena.arena(), tuning, seedKinds, behaviours, setupOf(requested)),
      foes(levelArena.arena(),
           enemies::levelRooms(world.rooms(), world.tunnels(), world.style(), levelArena.originM())),
      wardrobe(prkos::platform::assetRoot(), &painter), machines(prkos::platform::assetRoot(), &painter),
      pods(&painter), cast(wardrobe, machines, pods), scripted(session.actions().set),
      backdrop(graphics.gpu(), graphics.renderer(), prkos::platform::assetRoot() / "shaders"),
      shadowSteps({.pixels = requested.features.shadowSteps ? requested.shadowStepPixels : 0,
                   .depth = prkos::terrainUnitsPerMetre}),
      quality(options, options.fog ? *options.fog > 0
                                   : world.atmosphere().density > 0 || world.atmosphere().gradient != 0),
      camera(requested.features.transition)
#ifdef PRKOS_ATLAS
      ,
      diagnostics(window.handle(), graphics.renderer(), prkos::platform::assetRoot(),
                  1000. / options.targetFps.value_or(60), options.atlasMode, levelToLoad(requested), &air)
#endif
{
    options.lanternHall = options.lanternHall || options.level.filename() == "lantern-hall.json";
    session.eachStep = [this](double seconds, std::span<const play::PlayEvent> events) {
        foes.step(seconds, session.strikeables(), events, tuning.flight.rules(tuning.batter.model.params),
                  tuning.division);
    };
    SDL_Log("Arena of %d x %d cells ready in %.1f ms, %.2f MiB", levelArena.columns(), levelArena.rows(),
            levelArena.buildMs(), static_cast<double>(levelArena.bytes()) / (1024 * 1024));

    std::future<void> pictures;
    if (options.aether) {
        air.inputs.particleSolids = {[this](prkos::WorldPoint p) { return levelArena.solidAt(p); },
                                     1. / arena::LevelArena::cellsPerMetre, 1};
        for (const auto& report : effects.stageFolder(prkos::platform::assetRoot() / "effects")) {
            for (const auto& problem : report.problems) {
                SDL_Log("Aether failed to load an effect: %s", problem.text().c_str());
            }
        }
        effects.commit();
        air.warm(false);
        // Hits can be the first Aether draw even on a level without fog. Decode alongside the skins.
        pictures = std::async(std::launch::async, [this] {
            const auto preload = [&](std::string_view id) {
                if (const auto effect = effects.find(id)) {
                    air.preloadPictures(*effect);
                }
            };
            preload("furnace-burst");
            preload("spark-burst");
            const auto lived = [](const auto& room) { return room.inhabitants.value_or(0) > 0; };
            if (options.enemies > 0 || options.practice || std::ranges::any_of(world.rooms(), lived) ||
                std::ranges::any_of(world.tunnels(), lived)) {
                preload("pollen-orb");
                preload("pollen-burst");
            }
        });
    }

    // Prepare static vegetation alongside the skins. No GPU objects leave the main thread.
    const auto startPlants = SDL_GetTicksNS();
    auto plants = preparePlants(requested);
    if (!options.daySeconds || *options.daySeconds > 0) {
        day.emplace(options.daySeconds.value_or(0), options.dayStart, options.lanternHall);
        const auto windowed = [](const auto& room) { return !room.windows.empty(); };
        if (std::ranges::any_of(world.rooms(), windowed)) {
            windowDepthM = float(world.buildingDepthM());
        }
        followBackdrop(); // its pictures are painted alongside, too
    }

    loading.begin(LoadStage::Characters);
    // Both skins are selected by folder id, independent of the order on disk.
    const int skin = wardrobe.indexOf(options.skin);
    if (skin < 0) {
        throw std::runtime_error("no batter skin '" + options.skin + "' in assets/characters/batter/skins");
    }
    wardrobe.choose(skin);
    if (session.crawlerCount() > 0) {
        const int machine = machines.indexOf(options.crawlerSkin);
        if (machine < 0) {
            throw std::runtime_error("no Crawler skin '" + options.crawlerSkin +
                                     "' in assets/characters/crawler/skins");
        }
        machines.choose(machine);
        machines.rebuild(session.crawler(0).rig());
    }
    for (const std::string* problem : {&wardrobe.problem(), &machines.problem()}) {
        if (!problem->empty()) {
            SDL_Log("%s", problem->c_str());
        }
    }

    // Control sources: source 0 the keyboard, source 1 the first gamepad. With one source the gamepad's
    // buttons are added to it (any pad), so a lone player can use either.
    const play::PlayActions& actions = session.actions();
    if (options.meadowCross) {
        session.controls().assign(0, {{play::CharacterKind::Batter, 0}});
        session.controls().assign(1, {{play::CharacterKind::Crawler, 0}});
    }
    controls.assign(static_cast<std::size_t>(session.controls().sources()),
                    prkos::input::Controls(actions.set));
    for (std::size_t source = 0; source < controls.size(); ++source) {
        controls[source].bindings = play::defaultBindings(actions, static_cast<int>(source));
    }
    if (controls.size() == 1) {
        for (const auto& entry : play::gamepadBindings(actions, 0).entries) {
            controls[0].bindings.bind(entry.action, entry.source);
        }
    }
    // The demo: a pitch is thrown and hit, then she runs and jumps.
    if (options.meadowCross) {
        for (int i = 0; i < 5; ++i) {
            double t = 2. * i;
            demoScript.hold(actions.right, t, .65).hold(actions.left, t + 1, .65);
            crawlerScript.hold(actions.left, t, .65).hold(actions.right, t + 1, .65);
        }
        demoScript.tap(actions.jump, 3.55, .24);
    } else if (options.grassTest == "walk") {
        demoScript.hold(actions.right, 0, 100);
    } else {
        demoScript.tap(actions.throwSeed, 0.6);
        demoScript.tap(actions.swing, 1.3);
        demoScript.hold(actions.right, 3.2, 1.6);
        demoScript.tap(actions.jump, 3.7, 0.3);
    }

    auto crawlerStart = options.crawlerSpawn;
    if (const auto place = std::ranges::find(world.places(), crawlerStartPlace, &prkos::LevelPlace::id);
        !crawlerStart && session.crawlerCount() > 0 && place != world.places().end()) {
        crawlerStart = place->at;
    }
    if (crawlerStart) {
        if (const auto at = levelArena.spawnAt(
                *crawlerStart, {tuning.batter.model.params.width, tuning.batter.model.params.height})) {
            session.moveSpawn({play::CharacterKind::Crawler, 0}, *at);
        } else {
            SDL_Log("No ground for the Crawler at (%.1f, %.1f) m", crawlerStart->x, crawlerStart->y);
        }
    }
    if (!options.route.empty()) {
        route = director::Route::named(options.route,
                                       {options.focus.value_or(prkos::WorldPoint{}), options.focusWidthM});
        for (const double at : route->switches()) {
            demoScript.tap(actions.switchCharacter, at);
        }
        if (route->leads()) {
            camera.stage(std::make_shared<director::Route>(*route));
        }
    }

    followMovement();
    placeEnemies();

    // One short step, so that the first picture already has the characters in their poses.
    session.step(1.0 / 120, std::span<const prkos::input::ActionFrame>(actionFrames.data(), controls.size()));

    followCamera();
    const director::Subject start = subjectOf(session.controls().driven(0).value_or(play::CharacterRef{
        session.batterCount() > 0 ? play::CharacterKind::Batter : play::CharacterKind::Crawler, 0}));
    camera.begin(start, options.practice ? practiceWidthM : followWidthM);
    backdropHome = camera.restingOn(start).center;
    if (options.focus) {
        camera.fly({*options.focus, options.focusWidthM});
    }
    if (pictures.valid()) {
        pictures.get();
    }
    loading.begin(LoadStage::Plants);
    if (plants.valid()) {
        while (plants.wait_for(std::chrono::milliseconds(16)) != std::future_status::ready) {
            loading.refresh();
        }
        auto assets = prkos::platform::assetRoot();
        vegetation.emplace(plants.get());
        vegetationRenderer =
            std::make_unique<prkos::paint::VegetationRenderer>(graphics.gpu(), graphics.renderer(), assets);
        auto& grass = vegetation->grass;
        auto& mode = options.grassMode;
        grass.forced = options.grassLod;
        grass.depth = mode == "depth";
        grass.overdraw = mode == "overdraw";
        grass.receive = options.meadowShadow != "off";
        grass.vertexShadow = options.meadowShadow == "vertex";
        grass.interaction = options.meadowContact;
        grass.wind = options.meadowWind;
        if (mode == "wire") {
            grass.wire = true;
        }
        if (mode == "seams") {
            grass.seams = true;
        }
        if (mode == "mask") {
            grass.mask = true;
            grass.strips = false;
        }
        if (mode == "base") {
            grass.strips = false;
        }
        if (mode == "off" || options.meadowStyle == "off") {
            grass.enabled = false;
        }
        if (mode == "one") {
            grass.forced = 2;
            grass.wind = false;
        }
        if (mode == "two") {
            grass.forced = 1;
            grass.wind = false;
        }
        if (mode == "wind") {
            grass.forced = 1;
        }
        if (mode == "close") {
            grass.forced = 0;
        }
        size_t cpu = 0, atlases = 0;
        for (auto& item : vegetation->patches) {
            if (!item.patch.style.profile)
                continue;
            cpu += item.storage();
            if (item.atlas) {
                bool first = true;
                for (auto& prior : vegetation->patches) {
                    if (&prior == &item)
                        break;
                    if (prior.atlas == item.atlas) {
                        first = false;
                        break;
                    }
                }
                if (first)
                    atlases += item.atlas->capacity();
            }
        }
        if (cpu)
            SDL_Log("Meadow before upload: %zu patch bytes, %zu shared atlas bytes", cpu, atlases);
        vegetationRenderer->upload(*vegetation, true);
        // Optional refinements and future brush edits reuse the resident texture.
        for (auto& obj : vegetation->patches)
            if (obj.patch.style.profile)
                obj.atlas.reset();
        if (options.grassLab) {
            SDL_Log("Grass Lab ready %.3f ms", (SDL_GetTicksNS() - startPlants) * 1e-6);
            if (mode == "joined" || mode == "cut") {
                lab.bridge = mode == "cut" ? 1 : 0;
                labEdit(false);
            }
            if (mode == "fragments") {
                labEdit(true);
            }
            lab.samples.reserve(1800);
        }
        for (auto& object : vegetation->patches) {
            auto& patch = object.patch;
            SDL_Log("Grass %s: %zu pages, %.2f%% bare, hash %llu", patch.bed.id.c_str(),
                    patch.mask.pages.size(), 100 * patch.bare(0, patch.surface.line.back().arc),
                    static_cast<unsigned long long>(patch.mask.hash()));
        }
        SDL_Log("Vegetation ready: %zu cells, %zu source blades, %zu flowers", vegetation->field.cells.size(),
                vegetation->field.sourceCount, vegetation->field.flowerCount);
    }
    look.perspective = world.perspective();
    look.keepShadowDepth = options.features.shadowDepth;
    look.stepShadowScale = options.features.shadowScale;
    look.nearBuildings = options.features.nearBuildings;
    using prkos::paint::Occlusion;
    look.occlusion = options.occlusion == "adaptive"  ? Occlusion::Adaptive
                     : options.occlusion == "on"      ? Occlusion::On
                     : options.occlusion == "observe" ? Occlusion::Observe
                                                      : Occlusion::Off;
    look.gridColumns = options.grid;
    look.segmentMetres = options.segment;
    look.shadowDetail = quality.shadows();
    if (day) {
        backdrop.finish();
        SDL_Log("Backdrop ready: %.1f MiB of pictures", double(backdrop.textureBytes()) / (1024 * 1024));
    }
    if (options.lamps) {
        if (auto lamps = levelLamps(); !lamps.empty() || !lightingFile().empty()) {
            lanterns.emplace(std::move(lamps));
        } else if (!options.lanternHall) {
            lanterns.emplace(levelArena,
                             session.batterCount() > 0
                                 ? levelArena.toMetres(session.batter(0).drawnPosition)
                                 : levelArena.toMetres({session.crawler(0).drawnPose().position.x,
                                                        session.crawler(0).drawnPose().position.y}));
        }
    }
    if (const auto& terrain = world.terrain()) {
        // the layer keeps the terrain alive through an aliasing pointer to its scene
        const prkos::paint::TerrainPlacement placement{.origin = {terrain->extent.left, terrain->extent.top},
                                                       .unitsPerMetre = prkos::terrainUnitsPerMetre,
                                                       .frontZ = terrain->frontZ};
        const std::size_t most = static_cast<std::size_t>(options.rockMemoryMiB) << 20,
                          usualMost = static_cast<std::size_t>(Options{}.rockMemoryMiB) << 20;
        terrainLayer.setPolicy({.resident = options.features.resident,
                                .textureBytes = std::min(prkos::paint::TerrainPolicy{}.textureBytes, most),
                                // (a limit beyond what there usually is says: as much as is needed)
                                .keptBytes = options.features.keptTextures ? std::min(most, usualMost) : 0,
                                .mostBytes = most,
                                .showEarlier = false, // nothing changes the rock in play
                                .foresee = options.features.foresight,
                                .interim = options.features.interim,
                                .trace = route.has_value()});
        terrainLayer.setDetail(quality.rock());
        terrainLayer.show({terrain, &terrain->scene}, placement, world.buildings().contact);
        SDL_Log("Terrain generated in %.1f ms (%zu pieces %.1f, joined %.1f, ground %.1f)",
                terrain->piecesMs + terrain->joinMs + terrain->surveyMs, terrain->pieces.size(),
                terrain->piecesMs, terrain->joinMs, terrain->surveyMs);
    }
    if (const auto& buildings = world.buildings(); buildings.front || buildings.behind) {
        const auto triangles = [](const auto& vertices) { return vertices ? vertices->size() / 3 : 0; };
        SDL_Log("Buildings ready in %.1f ms: %zu triangles, %zu of them behind the rock",
                buildings.milliseconds, triangles(buildings.front) + triangles(buildings.behind),
                triangles(buildings.behind));
        for (const std::string& reason : buildings.skipped) {
            SDL_Log("Where the buildings meet the rock: %s", reason.c_str());
        }
    }
    // No vertical sync: run() holds play to frameLimitHz, and a measurement runs unlimited.
    if (!SDL_SetRenderVSync(graphics.renderer(), 0)) {
        SDL_Log("Vertical sync could not be set: %s", SDL_GetError());
    }
    for (const std::string& field : world.unknownFields()) {
        SDL_Log("The level holds \"%s\", which this version does not know and does not show", field.c_str());
    }
    SDL_Log("Level ready in %.1f ms", world.loadMs());
}

std::optional<enemies::Quarry> Game::quarry() const {
    if (options.practice) {
        return {}; // they stay where one practises on them
    }
    const auto who = session.controls().driven(0);
    const prkos::Viewport viewport = window.viewport();
    if (!who || !prkos::platform::drawable(viewport)) {
        return {};
    }
    const auto at = who->kind == play::CharacterKind::Batter ? play::shouldersOf(session.batter(who->index))
                                                             : levelArena.toUnits(lookPoint(*who));
    const auto corner = [&](double x, double y) {
        return levelArena.toUnits(shown.unproject({x, y}, viewport));
    };
    return enemies::Quarry{at, corner(0, 0), corner(viewport.pixelWidth, viewport.pixelHeight)};
}

void Game::followMovement() {
    const auto follow = [this](const std::filesystem::path& usual, const std::filesystem::path& given,
                               const char* practised, const FileWatch::Read& read) {
        std::vector<std::filesystem::path> files;
        if (!options.builtInMovement) {
            files.push_back(usual);
        }
        if (!given.empty()) {
            files.push_back(given);
        } else if (options.practice) {
            // What was tried out before the last export is in it: whichever is newer goes on top.
            const auto written = [](const std::filesystem::path& path) {
                std::error_code missing; // (that is as old as can be)
                return std::filesystem::last_write_time(path, missing);
            };
            const bool older = !files.empty() && written(practised) < written(usual);
            files.insert(older ? files.begin() : files.end(), practised);
        }
        for (const auto& file : files) {
            watches.emplace_back(file, read).follow(SDL_GetTicksNS());
        }
    };
    const play::MovementFiles usual(play::defaultMovement(prkos::platform::assetRoot()));
    follow(usual.tuning, options.tuning, "play-tuning.json",
           [this](const auto& path) { play::loadTuning(tuning, path); });
    follow(usual.animation, options.animation, "play-animation.json",
           [this](const auto& path) { tuning.batter.animation = prkos::layers::load(path); });
}

void Game::followCamera() {
    watches.emplace_back(prkos::platform::assetRoot() / "director" / "active-gameplay.json",
                         [this](const auto& path) { camera.tune(director::loadTuning(path)); });
    watches.back().follow(SDL_GetTicksNS());
}

void Game::followBackdrop() {
    const auto file = options.backdrop.empty() ? prkos::platform::assetRoot() / "backdrops" / "default.json"
                                               : options.backdrop;
    watches.emplace_back(file, [this](const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        prkos::aether::BackdropFile read = prkos::aether::parseBackdrop(text.str(), path.filename().string());
        if (!read.backdrop) {
            throw std::runtime_error(read.problems.front().text());
        }
        backdrop.show(std::move(*read.backdrop));
    });
    watches.back().follow(SDL_GetTicksNS());
}

void Game::placeEnemies() {
    if (options.practice && options.film.empty()) {
        practice.emplace(session, foes, levelArena.arena(), tuning,
                         options.tuning.empty() ? "play-tuning.json" : options.tuning);
        practice->reset();
        return;
    }
    // A level whose rooms say how many live in them has as many; a measurement and a film have only what
    // they are given.
    if (options.frames == 0 && options.route.empty() && options.film.empty()) {
        const auto& starts = levelArena.arena().spawns.batters;
        enemies::fillRooms(foes, starts.empty() ? prkos::math::Vec2{} : starts.front(), 1);
    }
    if (options.enemies == 0) {
        return;
    }
    std::vector<std::vector<prkos::math::Vec2>> walks;
    for (const auto& walk : world.ground().walks) {
        auto& line = walks.emplace_back();
        for (const auto& point : walk.points) {
            line.push_back(levelArena.toUnits(point));
        }
    }
    for (const auto home : enemies::pollenHomes(levelArena.arena(), walks, {.count = options.enemies})) {
        foes.spawn(enemies::EnemyKind::PollenOrb, home);
    }
    SDL_Log("Enemies: %zu pollen orbs", foes.all().size());
}

bool Game::coverGround(LoadingScreen& loading) {
    if (!world.terrain() || !options.features.resident) {
        return true;
    }
    const Uint64 start = SDL_GetTicksNS();
    const auto elapsedMs = [start] { return static_cast<double>(SDL_GetTicksNS() - start) * 1e-6; };
    while (true) {
        if (!handleEvents()) {
            return false;
        }
        if (const auto viewport = window.viewport(); prkos::platform::drawable(viewport)) {
            takeLight(camera.view(1), viewport);
            terrainLayer.prepare(camera.view(1), viewport, look.shadowRay);
        }
        const auto kept = terrainLayer.resident();
        const bool settled = kept.tiles > 0 && kept.ready + kept.failed == kept.tiles;
        if (terrainLayer.covered() || settled || kept.doesNotFit) {
            SDL_Log(
                "Coarse rock ready in %.1f ms: %zu of %zu tiles at %.0f pixels per metre, at most %.1f MiB",
                elapsedMs(), kept.ready, kept.tiles,
                prkos::paint::tilePixelsPerUnit(kept.level) * prkos::terrainUnitsPerMetre,
                static_cast<double>(kept.tiles * prkos::paint::terrainTileBytes) / (1024 * 1024));
            return true;
        }
        if (elapsedMs() > coverAllowanceSeconds * 1000) {
            SDL_Log("Play begins without the coarse rock: %zu of %zu tiles after %.1f ms", kept.ready,
                    kept.tiles, elapsedMs());
            return true;
        }
        loading.report(kept.tiles ? double(kept.ready) / double(kept.tiles) : 0.);
        SDL_Delay(1);
    }
}

int Game::runWorld(LoadingScreen& loading) {
    loading.begin(LoadStage::Rock);
    if (!coverGround(loading)) {
        return 0;
    }
    loading.finish();
    clicked.reset(); // nothing was shown yet to click on
    for (const auto point : options.explosions) {
        explodeAt(point);
    }
    if (!options.film.empty()) {
        return shoot(loadFilm(options.film));
    }
    struct Probe {
        size_t id, step;
        double frame, interval;
        prkos::paint::RenderStats draw;
        double grass;
        prkos::paint::GrassStats plants;
        double latency;
        bool enabled;
    };
    std::vector<Probe> samples;
    long long* meter = nullptr;
    if (!options.probe.empty()) {
        samples.reserve(static_cast<size_t>(options.frames));
        meter = static_cast<long long*>(
            SDL_GetPointerProperty(SDL_GetGlobalProperties(), "prkos.profile.frame", nullptr));
        const auto viewport = window.viewport();
        SDL_Log("Probe viewport %dx%d", viewport.pixelWidth, viewport.pixelHeight);
    }
    // A timed replay starts at the same simulation step on every adapter. Keep the
    // pose fixed while pipelines compile, tiles settle and the device warms up.
    if (!options.probe.empty() && SDL_getenv("PRKOS_PROBE_WARMUP")) {
        const auto start = SDL_GetTicksNS();
        const auto seconds = std::clamp(SDL_atoi(SDL_getenv("PRKOS_PROBE_WARMUP")), 0, 60);
        Uint64 ready = 0;
        while (!ready || SDL_GetTicksNS() - ready < Uint64(seconds) * 1000000000ull) {
            if (!handleEvents()) {
                return 1;
            }
            if (draw(0) && !ready) {
                ready = SDL_GetTicksNS();
            }
            if (!ready && SDL_GetTicksNS() - start > 30000000000ull) {
                throw std::runtime_error("Probe warmup timeout");
            }
        }
        SDL_Log("Settled for %.2f seconds", double(SDL_GetTicksNS() - ready) * 1e-9);
    }
    // Stop a timed external probe once its wall-clock interval is complete. A frame bound remains
    // mandatory so a broken clock cannot grow the buffer indefinitely.
    const char* probeDuration = options.probe.empty() ? nullptr : SDL_getenv("PRKOS_PROBE_SECONDS");
    const auto probeSeconds = probeDuration ? std::clamp(SDL_atoi(probeDuration), 0, 120) : 0;
    const bool paced = !options.probe.empty() && SDL_getenv("PRKOS_PROBE_60HZ");
    Uint64 lastSample = SDL_GetTicksNS();
    const Uint64 began = SDL_GetTicksNS();
    Uint64 presented = began;
    Uint64 previous = SDL_GetTicksNS();
    Uint64 deadline = previous; // when the next frame may start, for the frame limit
    frameRate.since = previous;
    accumulator = 0;
    bool running = true;
    while (running) {
        running = handleEvents();

        const Uint64 now = SDL_GetTicksNS();
        const double elapsed = std::min(longestFrameSeconds, static_cast<double>(now - previous) * 1e-9);
        previous = now;
        // The scripted player runs on a clock of its own, 60 frames a second whatever the machine does, so
        // that its pictures are the same everywhere; so does the camera that follows it.
        // A bounded run (--frames) plays only on the frames it counts, so that the picture after N frames is
        // the same however long the rock took to paint meanwhile.
        bool playing = options.frames == 0 || lastFrameComplete;
        // A route is there to show what real time does to the picture, so it follows the real clock.
        double playSeconds = options.demo && !route ? demoFrameSeconds : elapsed;
#ifdef PRKOS_ATLAS
        if (diagnostics.active()) {
            diagnostics.begin(frameId + 1, session.fixedSteps(), elapsed);
            if (running) {
                pollLevel();
                if (nextWorld) {
                    return 0;
                }
            }
            if (diagnostics.fly() && !beforeFlight) {
                beforeFlight = camera;
                camera.fly();
            }
            if (!diagnostics.fly() && beforeFlight) {
                camera = *beforeFlight;
                beforeFlight.reset();
            }
            if (diagnostics.active()) {
                playSeconds = diagnostics.time(playing ? playSeconds : 0);
                playing = playing && playSeconds > 0;
                if (!playing && diagnostics.fly()) {
                    const auto saved = simulatedSeconds;
                    simulate(elapsed);
                    simulatedSeconds = saved;
                }
            }
        }
#endif

        if (playing) {
            accumulator += playSeconds;
            runSession(playSeconds);
        }
        while (accumulator >= stepSeconds) {
            simulate(stepSeconds);
            accumulator -= stepSeconds;
        }

#ifdef PRKOS_ATLAS
        if (diagnostics.active()) {
            diagnostics.simulationDone();
        }
#endif
        if (window.minimized()) {
            quality.follow({.counts = false});
            SDL_Delay(50); // nothing to draw; do not spin
            continue;
        }
        const bool measure = options.grassLab && !options.grassTest.empty() && options.grassTest != "walk";
        const bool warm = measure && (!lab.warmup || now - lab.warmup < 5000000000ull);
        if (measure && !warm) {
            if (options.grassTest == "seam") {
                camera.place({{76. + 8. * (frameMs.size() % 600) / 599., 0}, 8});
            }
            if (options.grassTest == "edit" && frameMs.size() % 60 == 0 && !lab.job.valid() && !lab.pending) {
                labEdit(false);
            }
        }
        if (vegetation && options.grassMode == "cycle" && playing) {
            size_t step = frameMs.size();
            if (step == 30 || step == 60)
                labKey(SDLK_F7);
            if (step % 40 == 0)
                camera.place({{step % 120 == 0 ? 4. : step % 120 == 40 ? 64. : 100., 0}, 8});
            if (step == 80 && options.grassLab)
                labEdit(false);
        }
        if (vegetation && options.grassMode == "reveal" && playing && options.grassLab &&
            frameMs.size() == 32)
            labEdit(false);
        if (vegetation && options.grassMode == "reload" && playing && frameMs.size() == 30)
            reloadPlants();
        if (options.sweep) {
            const double t = double(frameMs.size() % 30) / 29;
            camera.place({{options.focus->x + 4 * t, options.focus->y}, options.focusWidthM * (1 + .25 * t)});
        }
        ++frameId;
        if (meter) {
            *meter = static_cast<long long>(frameId);
        }
        const bool complete = draw(accumulator / stepSeconds);
        if (meter) {
            *meter = -1;
        }
        if (complete && measure && !lab.warmup) {
            lab.warmup = SDL_GetTicksNS();
        }
        // A bounded run measures and captures the finished picture: frames shown while rock is
        // still being painted in the background do not count (for at most loadingAllowanceSeconds).
        loadingSeconds += complete ? 0 : elapsed;
        lastFrameComplete = complete;
        if (!warm && (complete || options.frames == 0 || loadingSeconds > loadingAllowanceSeconds)) {
            if (measure && vegetationRenderer) {
                lab.samples.push_back(
                    {lab.cpu, lab.latency, vegetationRenderer->grassStats(), drawn.shadowDraws});
                lab.latency = 0;
            }
            const auto stamp = SDL_GetTicksNS();
            frameMs.push_back(static_cast<double>(stamp - now) * 1e-6);
            if (!options.probe.empty()) {
                samples.push_back(
                    {frameId, frameMs.size() - 1, frameMs.back(), double(stamp - lastSample) * 1e-6, drawn,
                     lab.cpu + lab.motionMs,
                     vegetationRenderer ? vegetationRenderer->grassStats() : prkos::paint::GrassStats{},
                     lab.latency, vegetation && vegetation->grass.enabled});
                lab.latency = 0;
            }
            lastSample = stamp;
        }
        if (lab.walked || (options.frames > 0 && static_cast<int>(frameMs.size()) >= options.frames)) {
            running = false;
        }
        const Uint64 done = SDL_GetTicksNS();

#ifdef PRKOS_ATLAS
        if (diagnostics.active()) {
            diagnostics.end(double(done - now) * 1e-6);
        }
#endif
        if (probeSeconds > 0 && done - began >= Uint64(probeSeconds) * 1000000000ull) {
            running = false;
        }
        countFrame(done, static_cast<double>(done - now) * 1e-6);
        if (playing) { // (a bounded run waits for the rock without playing)
            followLoad(playSeconds, static_cast<double>(done - now) * 1e-6);
        }
        if (route) {
            routeReport.add({.atMs = static_cast<double>(done - began) * 1e-6,
                             .simSeconds = simulatedSeconds,
                             .playSeconds = session.simulatedSeconds(),
                             .intervalMs = static_cast<double>(done - presented) * 1e-6,
                             .workMs = static_cast<double>(done - now) * 1e-6,
                             .prepareMs = rock.prepareMs,
                             .uploaded = rock.uploaded,
                             .textureBytes = rock.textureBytes,
                             .texturesMade = rock.texturesMade,
                             .memory = rock.memory,
                             .coarser = rock.coarser,
                             .drawn = drawn,
                             .rock = rock.coverage,
                             .switched = switched,
                             .shadowsMovedPx = shadowsMovedPx});
            presented = done;
            running = running && simulatedSeconds < route->seconds();
        }
        if (options.frames == 0 || paced) {
            deadline += static_cast<Uint64>(1e9 / (paced ? 60. : frameLimitHz));
            if (deadline > done) {
                SDL_DelayPrecise(deadline - done);
            } else {
                deadline = done; // late: the next frame keeps time from now, it does not catch up
            }
        }
    }
    if (options.frames > 0) {

#ifdef PRKOS_ATLAS
        diagnostics.report();
#endif
        reportTimings();
        if (manualBursts) {
            SDL_Log("Aether particle contacts=%zu particles=%d instances=%d manual=%u", particleContacts,
                    particles.telemetry().particles, particles.telemetry().instances, manualBursts);
        }
    }
    if (!options.probe.empty()) {
        std::ofstream out(options.probe);
        out << "frameId,simStep,viewId,cpuFrameMs,frameMs,cpuSubmitMs,draws,triangles,shadowDraws,"
               "buildingTriangles,shadowBuildingTriangles,grassMs,cpuOccMs,candidates,hidden,cellTests,"
               "peakBytes,overflow,hits,allocations,meadowBytes,meadowCpuBytes,residentPages,visiblePages,"
               "lod0,lod1,lod2,lod3,strips,grassTriangles,grassDraws,contacts,rebuilt,uploadBytes,queue,"
               "grassShadowDraws,atlasChanges,latencyMs,refinedPages,fallback,shadowFallback,enabled,"
               "peakGrassBytes,stagingBytes,coldBytes";
        out << "\n";
        for (const auto& row : samples) {
            const auto& d = row.draw;
            out << row.id << ',' << row.step << ",0," << row.frame << ',' << row.interval << ',' << d.submitMs
                << ',' << d.draws << ',' << d.vertices / 3 << ',' << d.shadowDraws << ','
                << d.buildings.picture << ',' << d.buildings.depth << ',' << row.grass;
            const auto& o = d.occlusion;
            out << ',' << o.cpuMs << ',' << o.candidates << ',' << o.hidden << ',' << o.cellTests << ','
                << o.peakBytes << ',' << o.overflow << ',' << o.hits << ',' << o.allocations;
            auto& g = row.plants;
            out << ',' << g.bytes << ',' << g.cpuBytes << ',' << g.resident << ',' << g.pages;
            for (auto count : g.levels)
                out << ',' << count;
            out << ',' << g.spans << ',' << g.triangles << ',' << g.draws << ',' << g.contacts << ','
                << g.rebuilt << ',' << g.uploads << ',' << g.queued << ',' << 0 << ',' << g.atlasChanges
                << ',' << row.latency << ',' << g.refined << ',' << g.fallback << ',' << g.shadowFallback
                << ',' << row.enabled << ',' << g.peak << ',' << g.pendingBytes << ',' << g.coldBytes << '\n';
        }
        if (!out) {
            throw std::runtime_error("Cannot write probe CSV");
        }
    }
    if (!options.playLog.empty()) {
        savePlay();
    }
    if (options.grassLab) {
        labReport();
        if (lab.switchLevel) {
            return 4;
        }
        if (options.grassTest == "walk" && !lab.walked) {
            return 5;
        }
    }
    return route ? reportRoute() : 0;
}

void Game::savePlay() const {
    std::ofstream out(options.playLog);
    out << "frame,fixed_steps,digest,events,happened,poses\n";
    for (std::size_t i = 0; i < playMarks.size(); ++i) {
        const auto& mark = playMarks[i];
        out << std::dec << i << ',' << mark.fixedSteps << ',' << std::hex << mark.digest << ',' << std::dec
            << mark.events << ',' << std::hex << mark.happened << ',' << mark.poses << '\n';
    }
    if (!out) {
        SDL_Log("How play stood could not be written to %s", options.playLog.string().c_str());
    }
}

int Game::reportRoute() const {
    routeReport.log(terrainLayer.pace());
    if (!options.report.empty()) {
        routeReport.save(options.report);
    }
    if (routeReport.frames() == 0) {
        return 1; // nothing was measured
    }
    return options.requireCover && routeReport.framesWithHoles() > 0 ? 3 : 0;
}

void Game::switchSkin() {
    const char* next = options.skin == "model-d" ? "design-b" : "model-d";
    const int target = wardrobe.indexOf(next);
    if (target >= 0) {
        const int previous = wardrobe.chosen();
        wardrobe.choose(target);
        if (wardrobe.ready()) {
            options.skin = next;
            return;
        }
        SDL_Log("%s", wardrobe.problem().c_str());
        wardrobe.choose(previous);
    }
    notice.say("SKIN UNAVAILABLE", session.simulatedSeconds());
}

bool Game::handleEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {

#ifdef PRKOS_ATLAS
        if (diagnostics.event(event)) {
            continue;
        }
#endif
        inputDevices.handle(event);
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_KEY_DOWN:
            if (event.key.key == SDLK_F10) {
                look.occlusion = prkos::paint::Occlusion::Off;
            }
            if (event.key.key == SDLK_ESCAPE) {
                return false;
            }
            if (event.key.key == SDLK_LCTRL || event.key.key == SDLK_RCTRL) {
                if (!event.key.repeat && session.batterCount() > 0) {
                    switchSkin();
                }
                break;
            }
            if (practice && practiceKey(event.key.key, event.key.repeat)) {
                break;
            }
            if (options.grassLab && !event.key.repeat && labKey(event.key.key)) {
                if (lab.switchLevel) {
                    return false;
                }
                break;
            }
            if (options.aether) {
                const auto key = event.key.key;
                const bool less =
                    key == SDLK_MINUS || key == SDLK_KP_MINUS || (!options.grassLab && key == SDLK_F1);
                const bool more = key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_KP_PLUS ||
                                  (!options.grassLab && key == SDLK_F2);
                if (less || more) {
                    const double value = fogDensity() + (more ? .02 : -.02);
                    fogOverride = value < 1e-8 ? 0. : std::min(3., value);
                    frameRate.shown = true;
                } else if (key == SDLK_HOME) {
                    fogOverride.reset();
                    frameRate.shown = true;
                }
            }
            if (event.key.key == SDLK_F4 && !event.key.repeat && options.aether) {
                options.fogActors = !options.fogActors;
                frameRate.shown = true;
            }
            if (event.key.key == SDLK_F5 && !event.key.repeat && lanterns) {
                options.soloLamp = !options.soloLamp;
                frameRate.shown = true;
            }
            if (event.key.key == SDLK_F6 && !event.key.repeat && options.aether) {
                options.fogShadows = !options.fogShadows;
                frameRate.shown = true;
            }
            if (event.key.key == SDLK_F7 && !event.key.repeat && lanterns) {
                options.soloLamp = false;
                lanterns->cycleDensity();
                frameRate.shown = true;
            }
            if (event.key.key == SDLK_F9 && !event.key.repeat) {
                rereadLighting();
            }
            if (event.key.key == SDLK_F3 && !event.key.repeat) {
                frameRate.shown = !frameRate.shown;
            }
            if (event.key.key == SDLK_L && !event.key.repeat) {
                tuning.batter.layered = !tuning.batter.layered;
                SDL_Log("Layered animation %s", tuning.batter.layered ? "on" : "off");
            }
            if (event.key.key == SDLK_F && !event.key.repeat) {
                camera.flyTo(world.bounds());
            }
            if (event.key.key == SDLK_V && !event.key.repeat) {
                if (camera.flying()) {
                    camera.land();
                } else {
                    camera.fly();
                }
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (const prkos::Viewport viewport = window.viewport(); prkos::platform::drawable(viewport)) {
                const auto pixel = viewport.toPixels(event.button.x, event.button.y);
                if (event.button.button == SDL_BUTTON_LEFT &&
                    ((frameRate.shown && cornerPanel.press(pixel)) || sliderPanel.press(pixel))) {
                    break;
                }
                const auto point = shown.unproject(pixel, viewport);
                if (event.button.button == SDL_BUTTON_LEFT) {
                    clicked = point;
                } else if (event.button.button == SDL_BUTTON_RIGHT && frameId && options.aether &&
                           (options.demo || options.lanternHall)) {
                    explodeAt(point);
                }
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (const prkos::Viewport viewport = window.viewport(); prkos::platform::drawable(viewport)) {
                sliderPanel.drag(viewport.toPixels(event.motion.x, event.motion.y));
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT) {
                sliderPanel.release();
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            camera.zoomBy(event.wheel.y);
            break;
        default:
            break;
        }
    }
    return true;
}

std::filesystem::path Game::lightingFile() const {
    if (!options.lighting.empty() || world.lightingPlan().empty()) {
        return options.lighting;
    }
    return prkos::platform::assetRoot() / "lighting" / (world.lightingPlan() + ".json");
}

std::vector<prkos::paint::Lamp> Game::levelLamps() const {
    auto lamps = world.atmosphere().lamps;
    if (const auto file = lightingFile(); !file.empty()) {
        auto placed = prkos::placedLamps(world.spaces(), prkos::interiors::LightPlan::load(file));
        SDL_Log("%zu lights hung in the buildings by %s", placed.size(), file.string().c_str());
        std::ranges::move(placed, std::back_inserter(lamps));
    }
    return prkos::paint::levelLamps(lamps, look.perspective);
}

void Game::rereadLighting() {
    if (!lanterns || lightingFile().empty()) {
        return;
    }
    try {
        lanterns->rehang(levelLamps());
    } catch (const std::exception& error) { // a slip in a file being edited: the lamps stay as they hang
        SDL_Log("%s", error.what());
    }
}

/// @param repeat The key is held on: only the enemies go on.
bool Game::practiceKey(SDL_Keycode key, bool repeat) {
    using Act = Practice::Act;
    constexpr std::array<std::pair<SDL_Keycode, Act>, 6> keys{{{SDLK_N, Act::More},
                                                               {SDLK_T, Act::Few},
                                                               {SDLK_H, Act::Aim},
                                                               {SDLK_P, Act::Sliders},
                                                               {SDLK_G, Act::Slower},
                                                               {SDLK_BACKSPACE, Act::Reset}}};
    const auto found = std::ranges::find(keys, key, &std::pair<SDL_Keycode, Act>::first);
    if (found == keys.end()) {
        return false;
    }
    if (!repeat || found->second == Act::More) {
        practice->act(found->second);
    }
    return true;
}

void Game::startAt(prkos::WorldPoint point) {
    const auto who = session.controls().driven(0);
    const auto& params = tuning.batter.model.params;
    const auto at = levelArena.spawnAt(point, {params.width, params.height});
    if (!who || !at) {
        SDL_Log("No ground to start on at (%.1f, %.1f) m", point.x, point.y);
        return;
    }
    session.moveSpawn(*who, *at);
    if (practice) {
        practice->reset();
    }
    camera.land();
}

void Game::runSession(double frameSeconds) {
    for (FileWatch& watch : watches) {
        watch.follow(SDL_GetTicksNS());
    }
    if (clicked) {
        startAt(*clicked);
        clicked.reset();
    }
    static const prkos::input::Devices none{};
    // The keyboard flies the camera while it is free, and the characters stand.
    const prkos::input::Devices& devices = camera.flying() ? none : inputDevices.state();
    for (std::size_t source = 0; source < controls.size(); ++source) {
        if (source == 0 && options.demo) {
            actionFrames[0] = scripted.update(demoScript.valuesAt(demoSeconds));
            demoSeconds += frameSeconds;
        } else if (source == 1 && options.meadowCross) {
            actionFrames[source] =
                controls[source].update(crawlerScript.valuesAt(demoSeconds - frameSeconds));
        } else {
            actionFrames[source] = controls[source].update(devices);
        }
    }
    const auto before = session.controls().driven(0);
    if (session.waiting(0) && !camera.flying() && before &&
        camera.rig().shows(lookPoint(*before), options.handOverWidths)) {
        session.handOver();
    }
    foes.beginFrame(quarry());
    session.step(frameSeconds,
                 std::span<const prkos::input::ActionFrame>(actionFrames.data(), controls.size()));
    foes.endFrame(session.stepShare());
    if (std::ranges::find(foes.events(), enemies::EnemyEvent::Kind::Cleared, &enemies::EnemyEvent::kind) !=
        foes.events().end()) {
        notice.say("ROOM CLEAN", session.simulatedSeconds());
    }
    launchTrails.follow(foes, session.simulatedSeconds());
    batTrails.resize(std::size_t(session.batterCount()));
    for (int i = 0; i < session.batterCount(); ++i) {
        batTrails[std::size_t(i)].follow(session.batter(i), tuning.batter.swing, session.simulatedSeconds());
    }
    playEffects();
    if (vegetation && !vegetation->patches.empty()) {
        std::array<prkos::paint::GrassContact, prkos::paint::GrassMotion::actors> feet{};
        size_t used = 0;
        auto brush = [&](prkos::math::Vec2 position, double velocity, float radius) {
            auto foot = levelArena.toMetres(position);
            feet[used++] = {float(foot.x), float(foot.y), radius, float(velocity / play::unitsPerMetre)};
        };
        for (int i = 0; i < session.batterCount() && used < feet.size(); ++i) {
            const auto& player = session.batter(i);
            brush(player.drawnPosition, player.drawnVelocity.x, .69f);
        }
        for (int i = 0; i < session.crawlerCount() && used < feet.size(); ++i) {
            const auto& bot = session.crawler(i);
            const auto& pose = bot.drawnPose();
            double floor = pose.position.y;
            for (const auto& leg : pose.legs) {
                floor = std::max(floor, leg.foot.y);
            }
            brush({pose.position.x, floor}, bot.state.driveVelocity.x, .98f);
        }
        auto start = SDL_GetTicksNS();
        vegetation->grass.motion.advance(feet, frameSeconds, vegetation->patches);
        lab.motionMs = (SDL_GetTicksNS() - start) * 1e-6;
    }
    if (options.grassTest == "walk") {
        auto pos = levelArena.toMetres(session.batter(0).drawnPosition);
        if (!lab.returning && pos.x >= 118) {
            SDL_Log("Reached goal x %.3f at %.3f s", pos.x, demoSeconds);
            lab.returning = true;
            demoScript = {};
            demoScript.hold(session.actions().left, 0, 100);
        } else if (lab.returning && pos.x <= 1.5) {
            SDL_Log("Returned x %.3f at %.3f s", pos.x, demoSeconds);
            labSave(false);
            labSave(true);
            lab.walked = true;
        }
        if (int(demoSeconds * 60) % 300 == 0) {
            SDL_Log("Walk x %.3f y %.3f", pos.x, pos.y);
        }
    }
    switched = session.controls().driven(0) != before;
    if (!options.playLog.empty()) {
        playMarks.push_back(
            {.fixedSteps = session.fixedSteps(),
             .digest = play::digestOf(play::playState(session),
                                      playMarks.empty() ? play::digestStart : playMarks.back().digest),
             .events = session.events().size(),
             .happened = play::digestOf(play::playEvents(session))});
    }
    if (day) {
        day->advance(frameSeconds);
    }
    followDriven();
}

void Game::followDriven() {
    const auto who = session.controls().driven(0);
    camera.follow(who ? std::optional(subjectOf(*who)) : std::nullopt, accumulator);
}

director::Subject Game::subjectOf(play::CharacterRef who) const {
    const prkos::WorldPoint middle = lookPoint(who);
    const auto metres = [](prkos::math::Vec2 units) {
        return prkos::WorldPoint{units.x / play::unitsPerMetre, units.y / play::unitsPerMetre};
    };
    director::Subject seen{.id = 2 * who.index, .feet = {middle.x, middle.y + middleAboveFeetM}};
    if (who.kind == play::CharacterKind::Crawler) {
        const auto& state = session.crawler(who.index).state;
        seen.id += 1;
        seen.onGround = !state.air;
        seen.velocity = metres(state.air ? state.fallVelocity : state.driveVelocity);
        return seen;
    }
    const play::Batter& her = session.batter(who.index);
    seen.velocity = metres(her.drawnVelocity);
    seen.onGround = her.body.onGround;
    if (const auto landing = session.landingAhead(who.index, camera.tuning().ground.fallSeconds)) {
        seen.landing = {.y = std::min(levelArena.toMetres(landing->at).y, world.bounds().bottom),
                        .seconds = landing->seconds};
    }
    return seen;
}

prkos::WorldPoint Game::lookPoint(play::CharacterRef who) const {
    prkos::math::Vec2 feet;
    if (who.kind == play::CharacterKind::Batter) {
        feet = session.batter(who.index).drawnPosition;
    } else {
        const auto& position = session.crawler(who.index).drawnPose().position;
        feet = {position.x, position.y};
    }
    const prkos::WorldPoint at = levelArena.toMetres(feet);
    const prkos::Bounds box = world.bounds();
    return {std::clamp(at.x, box.left, box.right), std::clamp(at.y - middleAboveFeetM, box.top, box.bottom)};
}

void Game::lookAlong() {
    way.clear();
    const director::CameraRig& rig = camera.rig();
    if (!options.features.way || !rig.travelling()) {
        return;
    }
    const double arrives = rig.secondsToAim();
    for (double at = 0; at < arrives; at += waySeconds) {
        way.push_back({rig.after(at), at});
    }
    way.push_back({director::CameraRig::resting(rig.aimedAt(), rig.aimedWidth()), arrives});
}

void Game::lookElsewhere() {
    elsewhere.clear();
    if (!options.features.elsewhere) {
        return;
    }
    const director::CameraRig& rig = camera.rig();
    const auto add = [&](play::CharacterRef who) {
        elsewhere.push_back({.camera = camera.restingOn(subjectOf(who)),
                             .soonest = switchSeconds,
                             .id = 2 * who.index + (who.kind == play::CharacterKind::Crawler)});
    };
    if (rig.leaving() && way.empty()) {
        elsewhere.push_back({.camera = director::CameraRig::resting(rig.aimedAt(), rig.aimedWidth()),
                             .soonest = rig.secondsToAim(),
                             .id = -1});
    }
    const auto driven = session.controls().driven(0), next = session.controls().next(0);
    if (driven && camera.flying()) {
        add(*driven);
    }
    if (next && next != driven) {
        add(*next);
    }
}

void Game::simulate(double seconds) {
    simulatedSeconds += seconds;
    // Held keys are sampled per step, so movement speed does not depend on the frame rate.
    const prkos::input::Devices& keys = inputDevices.state();
    using prkos::input::Key;
    const auto held = [&](Key first, Key second) { return keys.key(first) || keys.key(second); };
    director::CameraInput input;
    if (camera.flying()) {
        input.moveX = (held(Key::Right, Key::D) ? 1.0 : 0.0) - (held(Key::Left, Key::A) ? 1.0 : 0.0);
        input.moveY = (held(Key::Down, Key::S) ? 1.0 : 0.0) - (held(Key::Up, Key::W) ? 1.0 : 0.0);
    }
    input.zoom = (keys.key(Key::E) ? 4.0 : 0.0) - (keys.key(Key::Q) ? 4.0 : 0.0);
    camera.step(seconds, input);
}

void Game::takeLight(const prkos::Camera& view, const prkos::Viewport& viewport) {
    shadowsMovedPx = 0;
    if (!day) {
        return; // the level's own light, which stands still
    }
    look.sky = day->light();
    look.rearWallM = look.sky->towards[2] < 0 ? windowDepthM : 0.f;
    look.rearFog = options.aether ? float(fogDensity()) : 0.f;
    auto ray = prkos::paint::shadowRay(*look.sky, look.perspective);
    if (look.rearWallM > 0 && ray.step[2] < 0) {
        // Keep the off-screen ribs in the shadow lattice even close to the floor. Bound the
        // extra margin for deep buildings and light almost parallel to the rear wall.
        const double toWallM = look.rearWallM / -ray.step[2];
        ray.reach = std::max(ray.reach, prkos::terrainUnitsPerMetre * std::min(toWallM, 20.0));
    }
    const double pixelsPerUnit = view.pixelsPerMeter(viewport) / prkos::terrainUnitsPerMetre;
    if (shadowSteps.follow({.step = ray.step, .reach = ray.reach}, pixelsPerUnit)) {
        look.shadowRay = ray;
        shadowsMovedPx = shadowSteps.moved();
    }
}

bool Game::draw(double alpha) {
    const prkos::Viewport viewport = window.viewport();
    if (!prkos::platform::drawable(viewport)) {
        return true;
    }
    SDL_Renderer* renderer = graphics.renderer();
    if (alone != Alone::No) {
        return drawAlone(alpha);
    }
    checkSdl(SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255), "Set background colour");
    checkSdl(SDL_RenderClear(renderer), "Clear frame");
    if (day) {
        prkos::aether::BackdropView sky = day->backdrop();
        const prkos::Camera view = camera.view(alpha);
        sky.centre = {view.center.x - backdropHome.x, view.center.y - backdropHome.y};
        sky.heightM = viewport.pixelHeight / view.pixelsPerMeter(viewport);
        sky.aspect = double(viewport.pixelWidth) / viewport.pixelHeight;
        sky.seconds = simulatedSeconds;
        backdrop.draw(sky, viewport.pixelHeight);
    }
    const prkos::Camera view = shown = camera.view(alpha);
    look.shadowFocus.reset();
    if (options.focusShadows) {
        const auto who = session.controls().driven(0);
        look.shadowFocus = who ? lookPoint(*who) : view.center;
    }
    takeLight(view, viewport);
    lookAlong();
    lookElsewhere();
    rock = terrainLayer.prepare(view, viewport, look.shadowRay, elsewhere, way);
    cast.dress(session, levelArena.originM());
    if (!playMarks.empty()) {
        playMarks.back().poses = digestOfPoses(cast.instances());
    }
    if (lanterns) {
        lanterns->gather(session, lanternCarrier(), cast, levelArena.originM(), look.perspective.rise,
                         look.lamps, options.soloLamp);
    }
    if (!lanterns) {
        look.lamps.clear();
    }
    prkos::paint::Backdrop level{.rock = terrainLayer.quads(), .daylight = world.daylight()};
    world.buildings().show(level);
    prkos::paint::GrassPass grass;
    bool measureGrass = options.grassLab || !options.probe.empty();
    auto grassBegin = measureGrass ? SDL_GetTicksNS() : 0;
    if (options.grassLab) {
        labPoll();
    }

#ifdef PRKOS_ATLAS
    const auto normalMode = look.occlusion;
    const bool normalOverdraw = vegetation && vegetation->grass.overdraw;
    if (diagnostics.active()) {
        look.occlusion = diagnostics.mode(normalMode);
        look.inspect = diagnostics.inspection();
        if (vegetation && diagnostics.overdraw()) {
            vegetation->grass.overdraw = true;
        }
    }
#endif
    if (vegetation) {
        vegetation->place(view, viewport,
                          options.grassLab && !options.capture.empty() ? 2. : simulatedSeconds);
        level.layerLight =
            look.sky ? std::clamp(.45f * look.sky->ambient + .55f * look.sky->direct, .18f, 1.f) : 1.f;
        if (!vegetation->patches.empty()) {
            level.layerLight = std::pow(level.layerLight, 1 / 2.2f);
            grass = vegetationRenderer->grassPass(*vegetation);
            level.grass = &grass;
        }
        if (vegetation->view.walkSpan > 0 && (!options.grassLab || vegetation->grass.enabled)) {
            // Moving characters brush the foreground. This is purely visual and follows the drawn pose.
            auto& contacts = vegetation->view.contacts;
            contacts = {};
            size_t next = 0;
            auto brush = [&](prkos::math::Vec2 position, double speed, double radius) {
                if (next < contacts.size()) {
                    auto point = levelArena.toMetres(position);
                    double strength = std::clamp(speed / (6 * play::unitsPerMetre), -.5, .5);
                    contacts[next++] = {{point.x, point.y}, radius, strength};
                }
            };
            for (int i = 0; i < session.batterCount(); ++i) {
                const auto& player = session.batter(i);
                brush(player.drawnPosition, player.drawnVelocity.x, .48);
            }
            for (int i = 0; i < session.crawlerCount(); ++i) {
                const auto& bot = session.crawler(i);
                const auto position = bot.drawnPose().position;
                brush({position.x, position.y}, bot.state.driveVelocity.x, 1.1);
            }
            level.behindModels =
                vegetationRenderer->drawField(*vegetation, view, viewport, prkos::vegetation::Plane::Back);
            if (vegetation->view.meadow) {
                level.beforeFrontGrass = vegetationRenderer->drawField(*vegetation, view, viewport);
            }
        }
    }
    if (measureGrass) {
        lab.cpu = (SDL_GetTicksNS() - grassBegin) * 1e-6;
    }
    level.atmosphere = drawEffects(view, viewport, level.grass);
    look.lampHalos = !(level.atmosphere && air.last.reference.transferRan); // else the fog shows them
    drawn = painter.draw(view, viewport, look, options.synchronize, level, cast.instances());
    if (measureGrass) {
        grassBegin = SDL_GetTicksNS();
    }
    if (vegetation && !vegetation->view.meadow && (!options.grassLab || vegetation->grass.enabled)) {
        auto* texture = vegetationRenderer->drawField(*vegetation, view, viewport);
        if (texture) {
            const auto illumination = level.layerLight;
            checkSdl(SDL_SetTextureColorModFloat(texture, illumination, illumination, illumination),
                     "Apply daylight to plants");
            checkSdl(SDL_RenderTexture(renderer, texture, nullptr, nullptr), "Draw level vegetation");
        }
    }
    if (measureGrass) {
        lab.cpu += drawn.grassMs + (SDL_GetTicksNS() - grassBegin) * 1e-6;
    }
    Lanterns::drawBeam(renderer, view, viewport, look.lamps, levelArena);
    for (const BatTrail& trail : batTrails) {
        trail.draw(renderer, view, viewport, levelArena.originM(), look.perspective.rise,
                   session.simulatedSeconds());
    }
    if (options.grassMode == "reveal")
        labShutter(viewport.pixelWidth, viewport.pixelHeight);

#ifdef PRKOS_ATLAS
    if (diagnostics.active()) {
        diagnostics.draw({view, viewport, drawn, rock,
                          diagnostics.panels() && vegetationRenderer ? vegetationRenderer->grassStats()
                                                                     : prkos::paint::GrassStats{},
                          quality.rock(), quality.shadows(), look.occlusion, look.gridColumns,
                          options.rockMemoryMiB, session.batterCount() + session.crawlerCount(),
                          vegetation ? int(vegetation->field.flowerCount) : 0,
                          vegetation ? int(vegetation->field.cells.size()) : 0, look.nearBuildings,
                          options.features.quality && (options.frames == 0 || options.targetFps),
                          bool(vegetation), session.fixedSteps()});
        look.inspect = nullptr;
        look.occlusion = normalMode;
        if (vegetation) {
            vegetation->grass.overdraw = normalOverdraw;
        }
    }
#endif
    const bool finished = !world.terrain() || terrainLayer.complete();
    // a route's picture shows what was there at that moment, finished or not
    const bool wanted =
        route ? !captured && simulatedSeconds >= options.captureAt.value_or(route->seconds())
              : finished && options.frames > 0 && static_cast<int>(frameMs.size()) + 1 >= options.frames;
    const bool validate = finished && !options.probeImages.empty();
    if (validate || (wanted && !options.capture.empty())) {
        captured = true;
        prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(
            SDL_RenderReadPixels(renderer, nullptr));
        checkSdl(pixels != nullptr, "Read frame for capture");
        checkSdl(SDL_SavePNG(pixels.get(),
                             (validate ? options.probeImages / (std::to_string(frameMs.size()) + ".png")
                                       : options.capture)
                                 .string()
                                 .c_str()),
                 "Save capture");
    }
    if (options.grassLab && lab.help) {
        labOverlay();
    }
    if (options.frames == 0 &&
#ifdef PRKOS_ATLAS
        !diagnostics.active() &&
#endif

        !route) { // a measurement's frames and captures stay as they were
        if (practice && practice->showsAim() && session.batterCount() > 0) {
            drawAim(renderer, session.aimPictureOf(0), [&](prkos::math::Vec2 units) {
                const auto pixel = view.project(levelArena.toMetres(units), viewport);
                return SDL_FPoint{float(pixel.x), float(pixel.y)};
            });
        }
        notice.draw(renderer, viewport.pixelWidth, viewport.pixelHeight, session.simulatedSeconds());
        if (frameRate.shown) {
            drawFrameRate(renderer);
        }
        if (practice) {
            sliderPanel.place(practice->sliders(), viewport.pixelWidth, viewport.pixelHeight);
            drawSliders(renderer, sliderPanel);
        }
    }

#ifdef PRKOS_ATLAS
    if (diagnostics.active()) {
        diagnostics.presenting();
    }
#endif
    if (photograph) {
        photograph(renderer);
    }
    checkSdl(SDL_RenderPresent(renderer), "Present frame");
    return finished;
}

int Game::lanternCarrier() const {
    if (const auto who = session.controls().driven(0); who && who->kind == play::CharacterKind::Batter) {
        return who->index;
    }
    return session.batterCount() > 0 ? 0 : -1;
}

void Game::followLoad(double seconds, double workMs) {
    // Not a moment of loading, a stall of the machine, the picture that is saved, or the way to another
    // character.
    const bool counts =
        seconds < longestFrameSeconds && !session.paused && !captured && !camera.rig().travelling();

#ifdef PRKOS_ATLAS
    if (diagnostics.hold()) {
        quality.follow({.counts = false});
        return;
    }
#endif
    const auto& shadows = drawn.shadows;
    if (quality.follow({.seconds = seconds,
                        .workMs = workMs,
                        .shadowsCast = shadows.depth + shadows.rays > shadows.lattice / 8 ||
                                       (!look.lamps.empty() && drawn.shadowDraws > 0),
                        .counts = counts})) {

#ifdef PRKOS_ATLAS
        if (diagnostics.active()) {
            diagnostics.decision(quality.latest);
        }
#endif
        terrainLayer.setDetail(quality.rock());
        look.shadowDetail = quality.shadows();
        if (vegetation)
            vegetation->grass.economical =
                quality.rock() < options.detail || quality.shadows() < options.shadowDetail;
    }
}

void Game::countFrame(Uint64 now, double workMs) {
    auto& f = frameRate;
    f.frames++;
    f.workMs += workMs;
    f.worstMs = std::max(f.worstMs, workMs);
    const double seconds = static_cast<double>(now - f.since) * 1e-9;
    if (seconds < frameRateSeconds) {
        return;
    }
    const int length = std::snprintf(f.text.data(), f.text.size(), "%.0f fps  frame %.1f ms, slowest %.1f ms",
                                     f.frames / seconds, f.workMs / f.frames, f.worstMs);
    if (rock.coverage.late > 0 && length > 0 && static_cast<size_t>(length) < f.text.size()) {
        std::snprintf(f.text.data() + length, f.text.size() - length, "  rock: %zu tiles late, %.0f %% empty",
                      rock.coverage.late, 100 * rock.coverage.uncovered / std::max(1., rock.coverage.wanted));
    }
    if (const std::string coarser = quality.lowered(); !coarser.empty()) {
        const size_t used = std::strlen(f.text.data());
        std::snprintf(f.text.data() + used, f.text.size() - used, "%s", coarser.c_str());
    }
    f.lighting.front() = 0;
    if (options.aether && (fogOverride || !options.fogShadows || !options.fogActors || options.soloLamp ||
                           (lanterns && lanterns->testing()))) {
        const auto count = lanterns ? lanterns->countHung() : 0;
        std::snprintf(f.lighting.data(), f.lighting.size(),
                      "Fog +/- %.2f  F4 actors %s  F5 solo %s  F6 shadows %s  F7 lamps %zu%s", fogDensity(),
                      options.fogActors && options.fogShadows ? "on" : "off", options.soloLamp ? "on" : "off",
                      options.fogShadows ? "on" : "off", options.soloLamp && count ? size_t(1) : count,
                      options.demo || options.lanternHall ? "  RMB plasma" : "");
    }
    f.since = now;
    f.frames = 0;
    f.workMs = f.worstMs = 0;
}

void Game::drawFrameRate(SDL_Renderer* renderer) {
    const char* text = frameRate.text.data();
    if (!*text) {
        return; // the first period has not ended yet
    }
    std::vector<CornerRow> rows{{.text = text}};
    if (*frameRate.lighting.data()) {
        rows.push_back({.text = frameRate.lighting.data()});
    }
    if (practice) {
        auto more = practice->rows();
        std::ranges::move(more, std::back_inserter(rows));
    }
    cornerPanel.place(std::move(rows));
    drawCorner(renderer, cornerPanel);
}

void Game::reportTimings() const {
    if (frameMs.empty()) {
        return;
    }
    std::vector<double> sorted = frameMs;
    std::sort(sorted.begin(), sorted.end());
    const auto at = [&](double share) {
        return sorted[static_cast<size_t>(share * static_cast<double>(sorted.size() - 1))];
    };
    const auto over = std::ranges::count_if(sorted, [](double ms) { return ms > targetFrameMs; });
    SDL_Log("frames=%zu backend=%s first_ms=%.2f median_ms=%.2f p95_ms=%.2f p99_ms=%.2f max_ms=%.2f "
            "over_target=%.2f%%",
            frameMs.size(), graphics.backendName().c_str(), frameMs.front(), at(0.5), at(0.95), at(0.99),
            sorted.back(), 100. * static_cast<double>(over) / static_cast<double>(sorted.size()));
}
} // namespace seedAndSprocket
