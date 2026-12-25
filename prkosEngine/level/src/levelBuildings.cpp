#include "prkos/level/levelBuildings.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace prkos {
namespace {
/// The outline of a prism's front, its edges sorted into rows: whether a point lies in it is asked once for
/// every place a window may stand.
class Front {
public:
    explicit Front(const terrain::Rings& rings) {
        for (const auto& ring : rings) {
            for (size_t k = 0, last = ring.size() - 2; k + 1 < ring.size(); last = k, k += 2) {
                const Edge e{ring[last], ring[last + 1], ring[k], ring[k + 1]};
                if (e.ay != e.by) { // a level edge never lies beside a point
                    top = std::min({top, e.ay, e.by});
                    bottom = std::max({bottom, e.ay, e.by});
                    edges.push_back(e);
                }
            }
        }
        rows.resize(std::clamp<size_t>(edges.size() / 2, 1, 4096));
        for (std::uint32_t k = 0; k < edges.size(); ++k) {
            const auto [from, to] = std::minmax(edges[k].ay, edges[k].by);
            for (size_t r = row(from), last = row(to); r <= last; ++r) {
                rows[r].push_back(k);
            }
        }
    }
    /// Inside an odd number of the rings.
    bool holds(double x, double y) const {
        if (!(y >= top && y <= bottom)) {
            return false;
        }
        bool inside = false;
        for (const auto k : rows[row(y)]) {
            const auto& [ax, ay, bx, by] = edges[k];
            if ((ay > y) != (by > y) && x < ax + (y - ay) / (by - ay) * (bx - ax)) {
                inside = !inside;
            }
        }
        return inside;
    }

private:
    struct Edge {
        double ax, ay, bx, by;
    };
    size_t row(double y) const {
        return std::min(rows.size() - 1, size_t((y - top) / (bottom - top) * double(rows.size())));
    }
    std::vector<Edge> edges;
    std::vector<std::vector<std::uint32_t>> rows;
    double top = std::numeric_limits<double>::infinity(), bottom = -top;
};
} // namespace
std::vector<Path> buildingGround(const LevelTerrain* terrain) {
    return terrain ? terrain->ground.walks : std::vector<Path>{};
}

buildings::Surroundings rockAround(std::shared_ptr<const LevelTerrain> terrain) {
    buildings::Surroundings around;
    if (!terrain) {
        return around;
    }
    around.rock = [terrain](WorldPoint p) { return terrain->solid(p); };
    // What of the rock reaches back past the front metre, where no building's rear wall stands.
    struct Deep {
        const terrain::scene::Prism* prism;
        Front front;
    };
    std::vector<Deep> deep;
    for (const auto& prism : terrain->scene.prisms) {
        if (prism.z + prism.depth > terrain->frontZ + terrainUnitsPerMetre && !prism.front.empty()) {
            deep.push_back({&prism, Front(prism.front)});
        }
    }
    around.rockBehind = [terrain = std::move(terrain), deep = std::move(deep)](WorldPoint p, double fromM,
                                                                               double toM) {
        for (const auto& [prism, front] : deep) {
            const double frontM = (prism->z - terrain->frontZ) / terrainUnitsPerMetre;
            if (frontM >= toM || frontM + prism->depth / terrainUnitsPerMetre <= fromM) {
                continue;
            }
            // A prism's outline lies as its front is drawn: higher, the further back it is.
            const auto at = terrain->toUnits({p.x, p.y + walkFrontM - terrain->view.rise * frontM});
            if (at.x >= prism->bbox[0] && at.x <= prism->bbox[2] && front.holds(at.x, at.y)) {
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
    const auto ground = buildingGround(terrain.get());
    auto rock = rockAround(std::move(terrain));
    around.rock = std::move(rock.rock);
    around.rockBehind = std::move(rock.rockBehind);
    return buildings::generate(document.buildingRooms, document.buildingStyle, document.buildingOpenings,
                               ground, document.buildingTunnels, document.buildingPlatforms, around);
}
} // namespace prkos
