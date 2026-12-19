#include "prkos/level/levelBuildings.hpp"

namespace prkos {
std::vector<Path> buildingGround(const LevelDocument& document) {
    std::vector<Path> ground;
    if (document.terrain) {
        ground = document.terrain->curves;
    }
    ground.insert(ground.end(), document.authored.paths.begin(), document.authored.paths.end());
    return ground;
}

std::vector<buildings::Building> castBuildings(const LevelDocument& document,
                                               std::shared_ptr<const LevelTerrain> terrain,
                                               buildings::Surroundings around) {
    around.rock = nullptr;
    if (terrain) {
        around.rock = [rock = std::move(terrain)](WorldPoint p) { return rock->solid(p); };
    }
    return buildings::generate(document.buildingRooms, document.buildingStyle, document.buildingOpenings,
                               buildingGround(document), document.buildingTunnels, document.buildingPlatforms,
                               around);
}
} // namespace prkos
