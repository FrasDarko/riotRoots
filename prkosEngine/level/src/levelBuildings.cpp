#include "prkos/level/levelBuildings.hpp"

namespace prkos {
namespace {
bool insideEvenOdd(const terrain::Rings& rings, double x, double y) {
    bool inside = false;
    for (const auto& ring : rings) {
        for (size_t k = 0, last = ring.size() - 2; k + 1 < ring.size(); last = k, k += 2) {
            const double ax = ring[last], ay = ring[last + 1], bx = ring[k], by = ring[k + 1];
            if ((ay > y) != (by > y) && x < ax + (y - ay) / (by - ay) * (bx - ax)) {
                inside = !inside;
            }
        }
    }
    return inside;
}
} // namespace
std::vector<Path> buildingGround(const LevelDocument& document, const LevelTerrain* terrain) {
    std::vector<Path> ground;
    if (terrain) {
        ground = terrain->ground.walks;
    }
    ground.insert(ground.end(), document.authored.paths.begin(), document.authored.paths.end());
    return ground;
}

buildings::Surroundings rockAround(std::shared_ptr<const LevelTerrain> terrain) {
    buildings::Surroundings around;
    if (!terrain) {
        return around;
    }
    around.rock = [terrain](WorldPoint p) { return terrain->solid(p); };
    // What of the rock reaches back past the front metre, where no building's rear wall stands.
    std::vector<const terrain::scene::Prism*> deep;
    for (const auto& prism : terrain->scene.prisms) {
        if (prism.z + prism.depth > terrain->frontZ + terrainUnitsPerMetre && !prism.front.empty()) {
            deep.push_back(&prism);
        }
    }
    around.rockBehind = [terrain = std::move(terrain), deep = std::move(deep)](WorldPoint p, double fromM,
                                                                               double toM) {
        for (const auto* prism : deep) {
            const double frontM = (prism->z - terrain->frontZ) / terrainUnitsPerMetre;
            if (frontM >= toM || frontM + prism->depth / terrainUnitsPerMetre <= fromM) {
                continue;
            }
            // A prism's outline lies as its front is drawn: higher, the further back it is.
            const auto at = terrain->toUnits({p.x, p.y + walkFrontM - terrain->view.rise * frontM});
            if (at.x >= prism->bbox[0] && at.x <= prism->bbox[2] && insideEvenOdd(prism->front, at.x, at.y)) {
                return true;
            }
        }
        return false;
    };
    return around;
}

std::vector<buildings::Building> castBuildings(const LevelDocument& document,
                                               std::shared_ptr<const LevelTerrain> terrain,
                                               buildings::Surroundings around) {
    const auto ground = buildingGround(document, terrain.get());
    auto rock = rockAround(std::move(terrain));
    around.rock = std::move(rock.rock);
    around.rockBehind = std::move(rock.rockBehind);
    return buildings::generate(document.buildingRooms, document.buildingStyle, document.buildingOpenings,
                               ground, document.buildingTunnels, document.buildingPlatforms, around);
}
} // namespace prkos
