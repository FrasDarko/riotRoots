#include "game/world.hpp"

#include "arena/levelArena.hpp"
#include "prkos/level/levelBuildings.hpp"

#include <chrono>

namespace seedAndSprocket {
World::World(const std::filesystem::path& levelFile) {
    const auto start = std::chrono::steady_clock::now();
    document = prkos::LevelDocument::load(levelFile);
    if (document.terrain) {
        generatedTerrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                  document.perspective, document.contentBounds());
    }
    islands.update(document, generatedTerrain ? generatedTerrain->ground : prkos::GroundSurvey{});
    const auto built = prkos::castBuildings(document, generatedTerrain);
    builtGround.emplace(islands.ground(), built, document.authored.paths);
    buildingScene =
        prkos::paint::prepareBuildingScene(document, built, generatedTerrain.get(), builtGround->walks);
    if (generatedTerrain) {
        generatedEarthworks = prkos::buildEarthworks(*generatedTerrain, islands);
    }
    daylightMap = daylightCache.update(islands, generatedTerrain.get(), document.perspective);
    prkos::paint::prepareLevelScene(instances, document, islands);
    extent = arena::levelExtent(document, built);
    loadMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace seedAndSprocket
