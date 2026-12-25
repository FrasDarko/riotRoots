#include "prkos/level/warrenLevel.hpp"

#include <cmath>
#include <stdexcept>
#include <string>

namespace prkos {
LevelDocument warrenLevel(const warren::Warren& made, const warren::Options& options) {
    LevelDocument level;
    TerrainBrief rock;
    rock.seed = options.seed;
    rock.groundY = made.groundY;
    rock.curves = {made.ground};
    rock.look = TerrainLook::ochre();
    // Solid rock: no arch or hole where a buried house does not expect one.
    for (const char* name : {"arches", "legs", "holeDensity"}) {
        rock.setParameter(name, 0);
    }
    rock.setParameter("undercut", .24);
    rock.setParameter("erosion", .51);
    rock.setParameter("rubble", .28);
    level.terrain = std::move(rock);
    level.buildingRooms = made.rooms;
    level.buildingTunnels = made.tunnels;
    level.buildingPlatforms = made.platforms;
    level.buildingOpenings = made.openings;
    level.buildingStyle = made.style;
    level.atmosphere.density = .22;
    level.atmosphere.gradient = .0015;
    level.atmosphere.referenceY = -3;
    level.atmosphere.colour = {.26f, .34f, .51f};
    level.atmosphere.wind = {.22, -.025};
    int count = 0;
    for (const warren::Lamp& lamp : made.lamps) {
        level.atmosphere.lamps.push_back({.id = idFromText("strip-" + std::to_string(++count)),
                                          .position = lamp.at,
                                          .colour = {1, .81f, .56f},
                                          .strength = lamp.strength,
                                          .reachM = lamp.reachM,
                                          .radiusM = .13,
                                          .stripLengthM = lamp.widthM});
    }
    level.validate();
    const Bounds extent = terrainExtent(*level.terrain, level.contentBounds());
    if (const double wide = extent.right - extent.left; wide > terrainMaximumWidthM) {
        throw std::invalid_argument("this warren would be " + std::to_string(std::lround(wide)) +
                                    " m wide, and a level's rock can be " +
                                    std::to_string(std::lround(terrainMaximumWidthM)) +
                                    " m: choose fewer houses or rooms");
    }
    return level;
}
} // namespace prkos
