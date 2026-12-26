#include "prkos/level/levelInteriors.hpp"
#include "prkos/procgen/interiors/lightLayout.hpp"

namespace prkos {
std::vector<interiors::Space> surveyInteriors(const LevelDocument& document,
                                              std::span<const buildings::Building> built,
                                              const LevelTerrain* terrain) {
    interiors::Site site{.rooms = document.buildingRooms,
                         .tunnels = document.buildingTunnels,
                         .style = document.buildingStyle,
                         .built = built,
                         .view = document.perspective,
                         .uses = document.interiors.uses};
    if (terrain) {
        site.rock = [terrain](WorldPoint p) { return terrain->solid(p); };
    }
    return interiors::survey(site);
}

std::vector<LevelLamp> placedLamps(std::span<const interiors::Space> spaces,
                                   const interiors::LightPlan& plan) {
    std::vector<LevelLamp> lamps;
    for (auto& [id, at, depthM, light] : interiors::layOutLights(spaces, plan)) {
        LevelLamp& lamp = lamps.emplace_back(LevelLamp{.id = std::move(id),
                                                       .position = at,
                                                       .colour = light.colour,
                                                       .strength = light.strength,
                                                       .reachM = light.reachM,
                                                       .radiusM = light.radiusM,
                                                       .stripLengthM = light.lengthM,
                                                       .depthM = depthM,
                                                       .fogShare = light.fogShare});
        if (light.shape == interiors::LightShape::Cone) {
            lamp.cone = {.openingDeg = light.openingDeg,
                         .headingDeg = light.headingDeg,
                         .intoDepthDeg = light.intoDepthDeg,
                         .hoodM = light.hoodM};
        }
    }
    return lamps;
}
} // namespace prkos
