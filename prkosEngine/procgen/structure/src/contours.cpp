#include "planner.hpp"
#include "prkos/procgen/structure/sections.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

namespace prkos::organic {
namespace {
constexpr double band = .18;
constexpr int tileSize = 32;
struct Tile {
    int x, y;
    std::array<float, tileSize * tileSize> values;
};
using TileKey = std::pair<int, int>;
class DistanceField {
    std::map<TileKey, size_t> indices;
    std::vector<Tile> tiles; // Traversal follows first occupied sample, including at negative coordinates.

    static TileKey key(int x, int y) {
        return {int(std::floor(double(x) / tileSize)), int(std::floor(double(y) / tileSize))};
    }
    static size_t slot(const Tile& tile, int x, int y) {
        return (y - tile.y) * tileSize + x - tile.x;
    }

public:
    // Iterate tiles in creation order; a sorted map iteration would change the ring fingerprints.
    std::span<const Tile> occupiedTiles() const {
        return tiles;
    }
    void blend(int x, int y, double value) {
        const auto coord = key(x, y);
        auto [it, inserted] = indices.try_emplace(coord, tiles.size());
        if (inserted) {
            auto& tile = tiles.emplace_back(Tile{coord.first * tileSize, coord.second * tileSize, {}});
            tile.values.fill(static_cast<float>(-band));
        }
        auto& tile = tiles[it->second];
        auto& sample = tile.values[slot(tile, x, y)];
        // The soft maximum fuses overlapping material. Round only on assignment to the Float32 tile.
        constexpr double blendWidth = .17;
        const double h = std::max(0., blendWidth - std::abs(value - sample)) / blendWidth;
        sample =
            static_cast<float>(std::min(band, std::max<double>(sample, value) + h * h * blendWidth * .25));
    }
    double get(int x, int y) const {
        auto it = indices.find(key(x, y));
        if (it == indices.end()) {
            return -band;
        }
        const auto& tile = tiles[it->second];
        return tile.values[slot(tile, x, y)];
    }
};
int firstSample(double meters) {
    return int(std::ceil(meters / gridStep));
}
int lastSample(double meters) {
    return int(std::floor(meters / gridStep));
}

void rasterize(DistanceField& field, const Part& part) {
    if (part.outline.empty()) {
        return;
    }
    const auto [left, right] = std::minmax_element(part.outline.begin(), part.outline.end(),
                                                   [](auto a, auto b) { return a.x < b.x; });
    const auto [top, bottom] = std::minmax_element(part.outline.begin(), part.outline.end(),
                                                   [](auto a, auto b) { return a.y < b.y; });
    const int x0 = lastSample(left->x - band), y0 = lastSample(top->y - band);
    const int nx = firstSample(right->x + band) - x0 + 1, ny = firstSample(bottom->y + band) - y0 + 1;
    std::vector<std::vector<double>> rows(ny);
    std::vector<float> distance(size_t(nx) * ny, static_cast<float>(band));
    // Accumulate parity crossings for the whole casting. Distances need evaluation only near each edge.
    auto scan = [&](const Ring& ring) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
            // Segments shorter than 1e-8 m do not define a stable projection direction.
            if (len2 < 1e-16) {
                continue;
            }
            const auto [lo, hi] = std::minmax(a.y, b.y);
            for (int j = firstSample(lo); j * gridStep < hi; ++j) {
                rows[j - y0].push_back((a.x + dx * (j * gridStep - a.y) / dy) / gridStep - x0);
            }
            for (int j = std::max(y0, firstSample(lo - band));
                 j <= std::min(y0 + ny - 1, lastSample(hi + band)); ++j) {
                const double y = j * gridStep;
                const double first = dy ? clampValue((y - band - a.y) / dy, 0, 1) : 0;
                const double last = dy ? clampValue((y + band - a.y) / dy, 0, 1) : 1;
                const double start = a.x + dx * first, end = a.x + dx * last;
                for (int i = std::max(x0, firstSample(std::min(start, end) - band));
                     i <= std::min(x0 + nx - 1, lastSample(std::max(start, end) + band)); ++i) {
                    const double x = i * gridStep,
                                 t = clampValue(((x - a.x) * dx + (y - a.y) * dy) / len2, 0, 1);
                    const double d = std::hypot(x - a.x - t * dx, y - a.y - t * dy);
                    auto& cell = distance[(j - y0) * nx + i - x0];
                    if (d < cell) {
                        cell = static_cast<float>(d);
                    }
                }
            }
        }
    };
    scan(part.outline);
    for (const auto& hole : part.holes) {
        scan(hole);
    }
    for (int j = 0; j < ny; ++j) {
        auto& crossings = rows[j];
        std::sort(crossings.begin(), crossings.end());
        size_t next = 0;
        // Half-open scan intervals include the left sample and exclude the right one.
        for (int i = 0; i < nx; ++i) {
            while (next < crossings.size() && i >= std::ceil(crossings[next])) {
                ++next;
            }
            const double d = distance[j * nx + i], value = next % 2 ? d : -d;
            // Ignore the constant empty exterior. The 10 micrometer margin is part of 4.2.
            if (value > -band + .00001) {
                field.blend(x0 + i, y0 + j, value);
            }
        }
    }
}
using EdgeKey = std::tuple<int, int, bool>;
struct Crossing {
    EdgeKey key;
    WorldPoint point;
};
struct Vertex {
    WorldPoint point;
    std::vector<size_t> adjacent;
};
std::vector<Ring> extract(const DistanceField& field) {
    std::map<EdgeKey, size_t> indices;
    std::vector<Vertex> vertices;
    auto registerHit = [&](const Crossing& hit) {
        auto [it, inserted] = indices.try_emplace(hit.key, vertices.size());
        if (inserted) {
            vertices.emplace_back();
        }
        vertices[it->second].point = hit.point;
        return it->second;
    };
    for (const auto& tile : field.occupiedTiles()) {
        for (int j = tile.y; j < tile.y + tileSize; ++j) {
            for (int i = tile.x; i < tile.x + tileSize; ++i) {
                const std::array<int, 4> x{i, i + 1, i + 1, i}, y{j, j, j + 1, j + 1};
                std::array<double, 4> values;
                for (int k = 0; k < 4; ++k) {
                    const double d = field.get(x[k], y[k]);
                    // Resolve points on the zero contour toward empty space, as in the reference.
                    values[k] = std::abs(d) < 1e-7 ? -1e-7 : d;
                }
                std::array<Crossing, 4> hits;
                int count = 0;
                for (int k = 0; k < 4; ++k) {
                    const int n = (k + 1) % 4;
                    if ((values[k] > 0) == (values[n] > 0)) {
                        continue;
                    }
                    const double u = values[k] / (values[k] - values[n]);
                    hits[count++] = {
                        {std::min(x[k], x[n]), std::min(y[k], y[n]), x[k] == x[n]},
                        {(x[k] + u * (x[n] - x[k])) * gridStep, (y[k] + u * (y[n] - y[k])) * gridStep}};
                }
                // A saddle has two possible pairings. The signed cell center selects the approved diagonal.
                if (count == 4 && values[0] * (values[0] + values[1] + values[2] + values[3]) < 0) {
                    std::rotate(hits.begin(), hits.begin() + 1, hits.end());
                }
                for (int k = 0; k < count; k += 2) {
                    const size_t a = registerHit(hits[k]), b = registerHit(hits[k + 1]);
                    vertices[a].adjacent.push_back(b);
                    vertices[b].adjacent.push_back(a);
                }
            }
        }
    }
    // Lattice-edge identity survives opposite interpolation directions on neighboring cells.
    // Preserve insertion order for both the first vertex and the direction of every closed ring.
    std::vector<bool> seen(vertices.size());
    std::vector<Ring> rings;
    for (size_t first = 0; first < vertices.size(); ++first) {
        if (seen[first]) {
            continue;
        }
        Ring ring;
        size_t previous = vertices.size(), current = first;
        do {
            const auto& vertex = vertices[current];
            if (seen[current] || vertex.adjacent.size() != 2) {
                throw std::logic_error("Open casting contour");
            }
            seen[current] = true;
            ring.push_back(vertex.point);
            const auto next = vertex.adjacent[vertex.adjacent[0] == previous ? 1 : 0];
            previous = current;
            current = next;
        } while (current != first);
        if (ring.size() >= 3) {
            rings.push_back(std::move(ring));
        }
    }
    return rings;
}
} // namespace
std::vector<Ring> unite(std::span<const Part> parts) {
    DistanceField field;
    for (const auto& part : parts) {
        rasterize(field, part);
    }
    return extract(field);
}
Structure generate(const Input& input, Timings* timings) {
    using Clock = std::chrono::steady_clock;
    const auto start = timings ? Clock::now() : Clock::time_point{};
    auto world = planStructure(input, timings);
    const auto unionStart = timings ? Clock::now() : start;
    world.contours = unite(world.parts);
    if (timings) {
        const auto end = Clock::now();
        timings->unionMs = std::chrono::duration<double, std::milli>(end - unionStart).count();
        timings->totalMs = std::chrono::duration<double, std::milli>(end - start).count();
    }
    return world;
}
} // namespace prkos::organic
