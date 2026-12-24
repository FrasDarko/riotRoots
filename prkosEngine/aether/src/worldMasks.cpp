#include "prkos/aether/worldMasks.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::aether {
namespace {
// First sample centre at or after this edge. Clip before converting very distant edges to integers.
int edge(double x, int n) {
    return int(std::clamp(std::ceil(x - .5), 0., double(n)));
}
struct Crossing {
    double x;
    int winding;
};
} // namespace

TargetPlan worldTargets(const FrameContext& frame, const WorldQuality& q) {
    const double scale =
        std::min(1., double(q.outputWidth) / std::max({1, frame.output.width, frame.output.height}));
    const GridSize size{std::max(1, int(std::lround(frame.output.width * scale))),
                        std::max(1, int(std::lround(frame.output.height * scale)))};
    return planTargets({.profile = Profile(q.profile),
                        .memoryBytes = std::uint64_t(q.memoryMiB) << 20,
                        .transferLimit = {q.lightLimit, q.lightLimit}},
                       size, visibleRect(frame.current), frame.marginM, q.step);
}

void WorldMasks::rasterise() {
    const auto [w, h] = map.size;
    solid.reset(map.size);
    if (geometry.daylight) {
        sky.reset(map.size);
        daylight.reset(map.size);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto availability = geometry.daylight->at(map.cellCentre(x, y));
                sky.at(x, y) = float(availability.sky);
                daylight.at(x, y) = float(availability.sun);
            }
        }
    }
    projectSolids(geometry, map, [&](int y, int left, int right, bool covered) {
        auto line = solid.cells.begin() + y * w;
        std::fill(line + left, line + right, covered ? 1.f : 0.f);
    });
}

void projectSolids(const WorldGeometry& geometry, const GridMap& map,
                   const std::function<void(int, int, int, bool)>& write) {
    const auto [w, h] = map.size;
    if (geometry.rock.empty() && geometry.structures.empty()) {
        return;
    }
    std::vector<std::vector<Crossing>> rows(static_cast<std::size_t>(h));
    int first = h, last = 0;
    auto trace = [&](const Ring& ring) {
        if (ring.size() < 3) {
            return;
        }
        auto a = map.toCells(ring.back());
        for (auto point : ring) {
            const auto b = map.toCells(point);
            const int start = edge(std::min(a.y, b.y), h), end = edge(std::max(a.y, b.y), h);
            for (int y = start; y < end; ++y) {
                const double x = a.x + (b.x - a.x) * ((y + .5 - a.y) / (b.y - a.y));
                rows[std::size_t(y)].push_back({x, b.y > a.y ? 1 : -1});
            }
            first = std::min(first, start);
            last = std::max(last, end);
            a = b;
        }
    };
    auto fill = [&](bool evenOdd, bool value) {
        for (int y = first; y < last; ++y) {
            auto& row = rows[std::size_t(y)];
            std::ranges::sort(row, {}, &Crossing::x);
            int winding = 0, left = 0;
            for (const auto& hit : row) {
                const int right = edge(hit.x, w);
                if (left < right && (evenOdd ? (winding % 2 != 0) : winding != 0)) {
                    write(y, left, right, value);
                }
                winding += hit.winding;
                left = right;
            }
            row.clear();
        }
        first = h;
        last = 0;
    };
    for (const auto& region : geometry.rock) {
        if (!region || region->bounds.right < map.area.left || region->bounds.left > map.area.right ||
            region->bounds.bottom < map.area.top || region->bounds.top > map.area.bottom) {
            continue;
        }
        trace(region->exterior);
        for (const auto& hole : region->holes) {
            trace(hole);
        }
        fill(true, true);
    }
    for (const auto& cut : geometry.cuts) {
        trace(cut);
    }
    fill(false, false);
    for (const auto& building : geometry.structures) {
        for (const auto& ring : building) {
            trace(ring);
        }
        fill(false, true);
    }
}

void WorldMasks::stamp(const ObstacleShape& shape) {
    const bool box = shape.kind == ObstacleKind::Box;
    const auto a = shape.centre, b = shape.kind == ObstacleKind::Segment ? shape.to : a;
    const double r = std::max(shape.radius, .5 * map.cellWidth());
    const WorldPoint half = box ? shape.halfSize : WorldPoint{r, r};
    const auto lo = map.toCells({std::min(a.x, b.x) - half.x, std::min(a.y, b.y) - half.y});
    const auto hi = map.toCells({std::max(a.x, b.x) + half.x, std::max(a.y, b.y) + half.y});
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    const float opacity = std::clamp(shape.coverage, 0.f, 1.f);
    for (int y = edge(lo.y, map.size.height); y < edge(hi.y, map.size.height); ++y) {
        for (int x = edge(lo.x, map.size.width); x < edge(hi.x, map.size.width); ++x) {
            if (!box) {
                const auto p = map.cellCentre(x, y);
                const double t =
                    len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0., 1.) : 0.;
                const double u = p.x - a.x - t * dx, v = p.y - a.y - t * dy;
                if (u * u + v * v > r * r) {
                    continue;
                }
            }
            if (shape.blocksLight) {
                light.at(x, y) = std::max(light.at(x, y), opacity);
            }
            if (shape.collides) {
                collision.at(x, y) = 1;
            }
            if (shape.hidesMedium) {
                front.at(x, y) = std::max(front.at(x, y), opacity);
            }
        }
    }
}

// Parallel light from the sky. Each row samples the preceding row along the projected direction.
// Interpolation softens distant edges. Cave attenuation is applied once at each receiver.
void WorldMasks::castSun(WorldPoint direction) {
    sun.reset(map.size, 1.f);
    const double dx = direction.x / map.cellWidth(), dy = direction.y / map.cellHeight();
    const bool horizontal = std::abs(dx) > std::abs(dy);
    const int n = horizontal ? map.size.width : map.size.height;
    const int m = horizontal ? map.size.height : map.size.width;
    const double main = horizontal ? dx : dy;
    const double offset = (horizontal ? dy : dx) / std::abs(main);
    const int d = main > 0 ? 1 : -1;
    auto cell = [&](int i, int j) { return horizontal ? j * map.size.width + i : i * map.size.width + j; };
    for (int k = 0; k < n; ++k) {
        const int i = d == 1 ? n - 1 - k : k;
        auto ray = [&](int j) { return k && j >= 0 && j < m ? sun.cells[std::size_t(cell(i + d, j))] : 1.f; };
        for (int j = 0; j < m; ++j) {
            const auto index = std::size_t(cell(i, j));
            const float a = ray(j), b = ray(j + (offset > 0 ? 1 : -1));
            sun.cells[index] = (a + float(std::abs(offset)) * (b - a)) * (1 - light.cells[index]);
        }
    }
    if (geometry.daylight) {
        for (int y = 0; y < map.size.height; ++y) {
            for (int x = 0; x < map.size.width; ++x) {
                sun.at(x, y) *= daylight.at(x, y);
            }
        }
    }
}

Obstacles WorldMasks::prepare(const TargetPlan& plan, std::uint64_t frame,
                              std::span<const ObstacleShape> moving, const MaskSettings& settings) {
    Obstacles result{};
    result.validFrame = frame;
    auto next = plan.transferOn ? plan.light.map : plan.density.map;
    if (!next.valid()) {
        return result;
    }
    // Supersample the optical coverage so thin floors survive the transfer's reduction.
    if (std::max(next.size.width, next.size.height) <= 512) {
        next.size.width *= 2;
        next.size.height *= 2;
    }
    if (map.area != next.area || map.size != next.size) {
        map = next;
        rasterise();
    }
    // Geometry switches in the shadow panel affect visibility to lamps, never particle collisions.
    collision = front = solid;
    if (settings.level) {
        light = solid;
    } else {
        light.reset(map.size);
    }
    for (const auto& shape : moving) {
        stamp(shape);
    }
    for (const auto& point : settings.apertures) {
        const auto p = map.toCells(point);
        const int r = std::max(1, int(std::ceil(.06 / map.cellWidth())));
        if (p.x < -r || p.y < -r || p.x >= map.size.width + r || p.y >= map.size.height + r) {
            continue;
        }
        for (int j = int(p.y) - r; j <= int(p.y) + r; ++j) {
            for (int i = int(p.x) - r; i <= int(p.x) + r; ++i) {
                if (light.inside(i, j)) {
                    light.at(i, j) = settings.level ? collision.at(i, j) : 0.f;
                }
            }
        }
    }
    const float opacity = std::clamp(settings.opacity, 0.f, 1.f);
    if (opacity != 1) {
        for (auto& value : light.cells) {
            value *= opacity;
        }
    }
    if (opacity > 0 && (settings.level || !moving.empty())) {
        result.light = {map, light.cells};
    }
    result.collision = {map, collision.cells};
    result.front = {map, front.cells};
    if (geometry.daylight) {
        result.sky = {map, sky.cells};
    }
    if (settings.sunlight.peak() > 0 && (settings.towardsSun.x || settings.towardsSun.y)) {
        castSun(settings.towardsSun);
        result.sun = {map, sun.cells};
        result.sunlight = settings.sunlight;
    }
    return result;
}
} // namespace prkos::aether
