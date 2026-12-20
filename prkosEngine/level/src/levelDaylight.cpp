#include "prkos/level/levelDaylight.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace prkos {
namespace {
geometry::Daylight daylightOf(const LevelTerrain* terrain) {
    if (!terrain || terrain->scene.caves.w <= 0) {
        return {};
    }
    std::vector<Bounds> caves;
    for (const terrain::Cave& cave : terrain->description.parts.caves) {
        constexpr double inf = std::numeric_limits<double>::infinity();
        Bounds area{inf, -inf, inf, -inf};
        for (const terrain::Ring& ring : cave.rings) { // x and y one after the other
            for (size_t k = 0; k + 1 < ring.size(); k += 2) {
                const WorldPoint p = terrain->toMetres(ring[k], ring[k + 1]);
                area = {std::min(area.left, p.x), std::max(area.right, p.x), std::min(area.top, p.y),
                        std::max(area.bottom, p.y)};
            }
        }
        if (area.left <= area.right) {
            caves.push_back(area);
        }
    }
    const auto light = [terrain](WorldPoint p) {
        const terrain::Point u = terrain->toUnits(p);
        const auto s = terrain->scene.caves.at(u.x, u.y);
        return geometry::DaylightSample{s.sky, s.sun};
    };
    return geometry::sampleDaylight(light, caves);
}
} // namespace

std::shared_ptr<const geometry::Daylight>
LevelDaylight::update(const std::shared_ptr<const LevelTerrain>& terrain) {
    if (!latest || input != terrain) {
        latest = std::make_shared<const geometry::Daylight>(daylightOf(terrain.get()));
        input = terrain;
    }
    return latest;
}
} // namespace prkos
