#include "prkos/level/levelDaylight.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

namespace prkos {
namespace {
/// How much of the day there is in and around the buildings under the ground, on a lattice.
class RoomLight {
public:
    RoomLight(const LevelTerrain& terrain, std::span<const buildings::Building> built) {
        if (!findDark(terrain, built)) {
            return;
        }
        layOut(terrain, built);
        spread();
        fillStructure();
    }
    /// Where it may be less than all of it.
    std::span<const Bounds> areas() const {
        return dark;
    }
    /// The day at a place, that of the node next to it.
    double at(WorldPoint p) const {
        const long i = std::lround((p.x - corner.x) / cell), j = std::lround((p.y - corner.y) / cell);
        return i < 0 || j < 0 || i >= width || j >= height ? 1 : day[size_t(j) * size_t(width) + size_t(i)];
    }

private:
    static constexpr double cell = .25;
    /// How far the structure takes the light of the space beside it.
    static constexpr int structureCells = 8;
    enum class Node : std::uint8_t { Structure, Dark, Lit };

    static void grow(Bounds& box, WorldPoint p) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    static Bounds around(const Ring& ring) {
        Bounds box = nowhere;
        for (const WorldPoint p : ring) {
            grow(box, p);
        }
        return box;
    }
    static bool windowed(const buildings::Building& building, const buildings::Hollow& hollow) {
        return std::ranges::any_of(building.windows, [&](const buildings::CastWindow& w) {
            return !w.blind && !w.frames.empty() &&
                   std::ranges::find(hollow.rooms, w.owner) != hollow.rooms.end();
        });
    }
    static bool underGround(const LevelTerrain& terrain, const Bounds& room) {
        constexpr int n = 7;
        int inRock = 0;
        for (int k = 0; k < n * n; ++k) {
            const double x = (k % n + .5) / n, y = (k / n + .5) / n;
            inRock += terrain.solid(
                {room.left + x * (room.right - room.left), room.top + y * (room.bottom - room.top)});
        }
        return 2 * inRock > n * n;
    }
    bool findDark(const LevelTerrain& terrain, std::span<const buildings::Building> built) {
        for (const auto& building : built) {
            for (const auto& hollow : building.hollows) {
                const Bounds box = around(hollow.box);
                const bool isDark = !windowed(building, hollow) && underGround(terrain, box);
                darkHollow.push_back(isDark);
                if (isDark) {
                    dark.push_back(box);
                }
            }
            for (const Ring& tunnel : building.tunnelSpace) {
                dark.push_back(around(tunnel));
            }
        }
        return !dark.empty();
    }
    /// Mark the nodes inside rings (even-odd).
    template <typename Mark> void inside(std::span<const Ring> rings, const Mark& mark) {
        Bounds box = nowhere;
        for (const Ring& ring : rings) {
            for (const WorldPoint p : ring) {
                grow(box, p);
            }
        }
        std::vector<double> crossings;
        const int from = std::max(0, int(std::ceil((box.top - corner.y) / cell)));
        const int to = std::min(height - 1, int(std::floor((box.bottom - corner.y) / cell)));
        for (int j = from; j <= to; ++j) {
            const double y = corner.y + j * cell;
            crossings.clear();
            for (const Ring& ring : rings) {
                for (size_t k = 0, last = ring.size() - 1; k < ring.size(); last = k++) {
                    const WorldPoint a = ring[last], b = ring[k];
                    if ((a.y > y) != (b.y > y)) {
                        crossings.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
                    }
                }
            }
            std::ranges::sort(crossings);
            for (size_t k = 0; k + 1 < crossings.size(); k += 2) {
                const int right = std::min(width - 1, int(std::floor((crossings[k + 1] - corner.x) / cell)));
                for (int i = std::max(0, int(std::ceil((crossings[k] - corner.x) / cell))); i <= right; ++i) {
                    mark(size_t(j) * size_t(width) + size_t(i), WorldPoint{corner.x + i * cell, y});
                }
            }
        }
    }
    void layOut(const LevelTerrain& terrain, std::span<const buildings::Building> built) {
        Bounds box = nowhere;
        for (const Bounds& b : dark) {
            grow(box, {b.left, b.top});
            grow(box, {b.right, b.bottom});
        }
        const double margin = daylightReachM + 1;
        corner = {box.left - margin, box.top - margin};
        width = int((box.right - box.left + 2 * margin) / cell) + 1;
        height = int((box.bottom - box.top + 2 * margin) / cell) + 1;
        node.assign(size_t(width) * size_t(height), Node::Lit);
        for (int j = 0; j < height; ++j) {
            for (int i = 0; i < width; ++i) {
                if (terrain.solid({corner.x + i * cell, corner.y + j * cell})) {
                    node[size_t(j) * size_t(width) + size_t(i)] = Node::Structure;
                }
            }
        }
        for (const auto& building : built) {
            inside(building.footprint, [&](size_t k, WorldPoint) { node[k] = Node::Structure; });
        }
        size_t hollowIndex = 0;
        const auto openTo = [&](size_t k, WorldPoint p) {
            node[k] = terrain.solid(p) ? Node::Dark : Node::Lit;
        };
        for (const auto& building : built) {
            inside(building.tunnelSpace, openTo);
            for (const auto& hollow : building.hollows) {
                const Node there = darkHollow[hollowIndex++] ? Node::Dark : Node::Lit;
                inside(std::span(&hollow.box, 1), [&](size_t k, WorldPoint) { node[k] = there; });
            }
            for (const auto& cut : building.openings) {
                if (!cut.opening.closed && !cut.blocked) {
                    const Bounds& b = cut.box;
                    // (a node more all round, so that it surely joins what it opens to)
                    const Ring ring{{b.left - cell, b.top - cell},
                                    {b.right + cell, b.top - cell},
                                    {b.right + cell, b.bottom + cell},
                                    {b.left - cell, b.bottom + cell}};
                    inside(std::span(&ring, 1), [&](size_t k, WorldPoint) {
                        node[k] = node[k] == Node::Structure ? Node::Dark : node[k];
                    });
                }
            }
        }
    }
    /// Daylight from the lit nodes along the free ways, fading with the distance.
    void spread() {
        constexpr float reach = float(daylightReachM / cell);
        std::vector<float> way(node.size(), reach);
        using Step = std::pair<float, std::uint32_t>;
        std::priority_queue<Step, std::vector<Step>, std::greater<>> next;
        const auto neighbours = [&](size_t k, const auto& visit) {
            const int i = int(k % size_t(width)), j = int(k / size_t(width));
            for (int dj = -1; dj <= 1; ++dj) {
                for (int di = -1; di <= 1; ++di) {
                    if ((di || dj) && i + di >= 0 && j + dj >= 0 && i + di < width && j + dj < height) {
                        visit(size_t(j + dj) * size_t(width) + size_t(i + di), di && dj ? 1.41421356f : 1.f);
                    }
                }
            }
        };
        for (size_t k = 0; k < node.size(); ++k) {
            if (node[k] == Node::Lit) {
                way[k] = 0;
                bool edge = false;
                neighbours(k, [&](size_t n, float) { edge = edge || node[n] == Node::Dark; });
                if (edge) {
                    next.emplace(0.f, std::uint32_t(k));
                }
            }
        }
        while (!next.empty()) {
            const auto [far, k] = next.top();
            next.pop();
            if (far > way[k]) {
                continue;
            }
            neighbours(k, [&, far = far](size_t n, float step) {
                if (node[n] == Node::Dark && far + step < way[n]) {
                    way[n] = far + step;
                    next.emplace(way[n], std::uint32_t(n));
                }
            });
        }
        day.resize(node.size());
        for (size_t k = 0; k < node.size(); ++k) {
            const float left = 1 - way[k] / reach;
            day[k] = left * left;
        }
    }
    /// Walls and floors have the light of the nearest free space, ring by ring outwards from it.
    void fillStructure() {
        std::vector<std::uint32_t> front;
        for (size_t k = 0; k < node.size(); ++k) {
            if (node[k] == Node::Structure) {
                day[k] = -1;
            }
        }
        const auto beside = [&](size_t k) { // the mean of the neighbours that have a light; -1 without
            const size_t w = size_t(width), i = k % w, j = k / w;
            float sum = 0;
            int count = 0;
            const auto take = [&](bool there, size_t n) {
                if (there && day[n] >= 0) {
                    sum += day[n];
                    ++count;
                }
            };
            take(i > 0, k - 1);
            take(i + 1 < w, k + 1);
            take(j > 0, k - w);
            take(j + 1 < size_t(height), k + w);
            return count ? sum / float(count) : -1.f;
        };
        for (int ring = 0; ring < structureCells; ++ring) {
            std::vector<std::pair<size_t, float>> found;
            for (size_t k = 0; k < node.size(); ++k) {
                if (day[k] < 0) {
                    if (const float light = beside(k); light >= 0) {
                        found.emplace_back(k, light);
                    }
                }
            }
            for (const auto& [k, light] : found) {
                day[k] = light;
            }
        }
        std::ranges::replace_if(day, [](float d) { return d < 0; }, 1.f);
    }

    static constexpr double inf = std::numeric_limits<double>::infinity();
    static constexpr Bounds nowhere{inf, -inf, inf, -inf};
    std::vector<Bounds> dark;
    std::vector<bool> darkHollow; ///< By hollow, building by building.
    WorldPoint corner{};
    int width = 0, height = 0;
    std::vector<Node> node;
    std::vector<float> day;
};

std::vector<Bounds> darkCaves(const LevelTerrain& terrain) {
    std::vector<Bounds> caves;
    if (terrain.scene.caves.w <= 0) {
        return caves;
    }
    for (const terrain::Cave& cave : terrain.description.parts.caves) {
        constexpr double inf = std::numeric_limits<double>::infinity();
        Bounds area{inf, -inf, inf, -inf};
        for (const terrain::Ring& ring : cave.rings) { // x and y one after the other
            for (size_t k = 0; k + 1 < ring.size(); k += 2) {
                const WorldPoint p = terrain.toMetres(ring[k], ring[k + 1]);
                area = {std::min(area.left, p.x), std::max(area.right, p.x), std::min(area.top, p.y),
                        std::max(area.bottom, p.y)};
            }
        }
        if (area.left <= area.right) {
            caves.push_back(area);
        }
    }
    return caves;
}
} // namespace

geometry::Daylight daylightIn(const LevelTerrain* terrain, std::span<const buildings::Building> built) {
    if (!terrain) {
        return {};
    }
    auto areas = darkCaves(*terrain);
    const bool caves = !areas.empty();
    const RoomLight rooms(*terrain, built);
    areas.insert(areas.end(), rooms.areas().begin(), rooms.areas().end());
    const auto light = [&](WorldPoint p) {
        geometry::DaylightSample sample;
        if (caves) {
            const terrain::Point u = terrain->toUnits(p);
            const auto s = terrain->scene.caves.at(u.x, u.y);
            sample = {s.sky, s.sun};
        }
        sample.day = rooms.at(p);
        return sample;
    };
    return geometry::sampleDaylight(light, areas);
}

std::shared_ptr<const geometry::Daylight>
LevelDaylight::update(const std::shared_ptr<const LevelTerrain>& terrain) {
    if (!latest || input != terrain) {
        latest = std::make_shared<const geometry::Daylight>(daylightIn(terrain.get(), {}));
        input = terrain;
    }
    return latest;
}
} // namespace prkos
