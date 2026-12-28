#include "game/world.hpp"

#include "arena/levelArena.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/runtime/levelLamps.hpp"

#include <chrono>

namespace seedAndSprocket {
World::World(const std::filesystem::path& levelFile, const std::function<void(LoadStage)>& began,
             const std::function<void(std::size_t)>& counted) {
    const auto stage = [&](LoadStage next) {
        if (began) {
            began(next);
        }
    };
    stage(LoadStage::Terrain);
    const auto start = std::chrono::steady_clock::now();
    document = prkos::LevelDocument::load(levelFile);
    if (counted) {
        counted(document.buildingRooms.size());
    }
    if (document.terrain) {
        generatedTerrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                  document.perspective, document.contentBounds());
    }
    stage(LoadStage::Buildings);
    auto built = prkos::castBuildings(document, generatedTerrain);
    builtGround.emplace(generatedTerrain ? generatedTerrain->ground : prkos::GroundSurvey{}, built);
    hungLamps = prkos::paint::fixtureLamps(document.fixtures, document.perspective,
                                           prkos::hangFixtures(document, built));
    stage(LoadStage::Meshes);
    buildingScene =
        prkos::paint::prepareBuildingScene(document, built, generatedTerrain.get(), builtGround->walks);
    daylightMap =
        std::make_shared<const prkos::geometry::Daylight>(prkos::daylightIn(generatedTerrain.get(), built));
    measured = prkos::surveyInteriors(document, built, generatedTerrain.get());
    extent = arena::levelExtent(document, built);
    loadMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace seedAndSprocket
