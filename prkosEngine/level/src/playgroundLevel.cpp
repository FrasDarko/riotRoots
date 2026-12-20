#include "prkos/level/playgroundLevel.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace prkos {
LevelDocument playgroundLevel(const playground::Playground& made, const playground::Options& options) {
    LevelDocument level;
    TerrainBrief rock;
    rock.seed = options.seed;
    rock.groundY = made.groundY;
    rock.curves = made.ground;
    rock.look = TerrainLook::ochre();
    // Massive rock: no opening, arch or ledge where a test does not expect one.
    for (const char* name : {"arches", "legs", "undercut", "rubble", "holeDensity"}) {
        rock.setParameter(name, 0);
    }
    // Level slabs: along a slope, and at the foot of a face, they otherwise lie as steep as the line falls.
    rock.setParameter("terrace", 1);
    // A thin cap: the least height the rock makes a face of, instead of a slope, goes with it.
    rock.setParameter("capThick", 22);
    for (const Path& curve : made.ground) {
        for (const char* name : {"arches", "legs", "holes", "undercut", "tiers"}) {
            rock.setCurveParameter(curve.id, name, 0);
        }
    }
    if (made.passageM > 0) {
        const auto& control = terrainControl("clearance");
        const double units = std::ceil(made.passageM * terrainUnitsPerMetre / control.step) * control.step;
        rock.setCurveParameter(made.ground.front().id, "clearance",
                               std::clamp(units, control.minimum, control.maximum));
        rock.setCurveParameter(made.ground.front().id, "dark", .5);
    }
    level.terrain = std::move(rock);
    level.buildingRooms = made.rooms;
    level.buildingTunnels = made.tunnels;
    level.buildingPlatforms = made.platforms;
    level.buildingOpenings = made.openings;
    level.buildingStyle = made.style;
    if (options.visuals) {
        level.buildingMaterial.palette = options.seed % buildings::palettes.size();
        level.buildingMaterial.seed = options.seed;
    }
    level.validate();
    const Bounds extent = terrainExtent(*level.terrain, level.contentBounds());
    if (const double wide = extent.right - extent.left; wide > terrainMaximumWidthM) {
        throw std::invalid_argument("these zones would take " + std::to_string(std::lround(wide)) +
                                    " m for this character, and a level's rock can be " +
                                    std::to_string(std::lround(terrainMaximumWidthM)) +
                                    " m wide: choose fewer zones or a shorter range");
    }
    return level;
}
} // namespace prkos
