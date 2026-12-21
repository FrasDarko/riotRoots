#include "studio/masks.hpp"

#include "studio/hashing.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
float sampleGrid(const aether::Grid<float>& grid, const aether::GridMap& map, prkos::WorldPoint p) {
    if (grid.size.cells() == 0) {
        return 0;
    }
    return aether::CoverageMask{map, grid.cells}.sample(p);
}

std::uint64_t sourceKey(const MaskSource& s) {
    Hasher h;
    h.add(std::uint64_t(s.light) | std::uint64_t(s.collision) << 1 | std::uint64_t(s.front) << 2);
    h.add(s.transmission);
    for (const SolidPart& part : s.parts) {
        h.add(std::uint64_t(part.kind)).add(part.radiusM);
        for (const prkos::WorldPoint& p : part.points) {
            h.add(p.x).add(p.y);
        }
    }
    return h.value();
}

aether::PlaneRect unite(const aether::PlaneRect& a, const aether::PlaneRect& b) {
    if (a.empty()) {
        return b;
    }
    if (b.empty()) {
        return a;
    }
    return {std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
            std::max(a.bottom, b.bottom)};
}
} // namespace

aether::Obstacles ObstacleMasks::obstacles(std::uint64_t validFrame) const {
    aether::Obstacles o;
    if (light.size.cells() != 0) {
        o.light = {map, light.cells};
    }
    if (collision.size.cells() != 0) {
        o.collision = {map, collision.cells};
    }
    if (front.size.cells() != 0) {
        o.front = {map, front.cells};
    }
    o.validFrame = validFrame;
    return o;
}

float ObstacleMasks::lightAt(prkos::WorldPoint p) const {
    return sampleGrid(light, map, p);
}
float ObstacleMasks::collisionAt(prkos::WorldPoint p) const {
    return sampleGrid(collision, map, p);
}
float ObstacleMasks::frontAt(prkos::WorldPoint p) const {
    return sampleGrid(front, map, p);
}

double maskCellFor(const aether::TargetPlan& plan) {
    if (plan.transferOn && plan.transferCellM > 0) {
        return plan.transferCellM / 2;
    }
    if (plan.density.map.valid()) {
        return plan.density.map.cellWidth() / 2;
    }
    return .05; // no plan at all: 5 cm, fine enough for the test geometry
}

aether::GridMap maskGrid(const aether::PlaneRect& area, double cellM, std::size_t maxCells) {
    if (area.empty() || !(cellM > 0)) {
        return {};
    }
    double cell = cellM;
    for (;;) {
        const aether::LatticeGrid lattice = aether::snapToLattice(area, cell);
        if (lattice.map.size.cells() <= maxCells) {
            return lattice.map;
        }
        cell *= 2;
    }
}

std::uint64_t maskKey(std::span<const MaskSource> sources, const aether::GridMap& map) {
    Hasher h;
    h.add(map.area.left).add(map.area.top).add(map.area.right).add(map.area.bottom);
    h.add(std::uint64_t(map.size.width)).add(std::uint64_t(map.size.height));
    for (const MaskSource& s : sources) {
        h.add(sourceKey(s));
    }
    return h.value();
}

ObstacleMasks buildMasks(std::span<const MaskSource> sources, const aether::GridMap& map, int supersample,
                         MaskRoles roles) {
    ObstacleMasks masks;
    masks.map = map;
    masks.key = maskKey(sources, map);
    if (!map.valid()) {
        return masks;
    }
    const int n = std::clamp(supersample, 1, 8);
    const int samples = n * n;
    const bool anyLight = roles.light && std::any_of(sources.begin(), sources.end(), [](const MaskSource& s) {
                              return s.light && !s.parts.empty();
                          });
    const bool anyCollision =
        roles.collision && std::any_of(sources.begin(), sources.end(),
                                       [](const MaskSource& s) { return s.collision && !s.parts.empty(); });
    const bool anyFront = roles.front && std::any_of(sources.begin(), sources.end(), [](const MaskSource& s) {
                              return s.front && !s.parts.empty();
                          });
    // Light: the open share of each cell, multiplied down per occluder; collision and front: which samples
    // any obstacle covers (a bit per sample), so overlapping obstacles cover a sample once.
    aether::Grid<float> open;
    std::vector<std::uint64_t> collisionBits, frontBits;
    if (anyLight) {
        open.reset(map.size, 1.f);
    }
    if (anyCollision) {
        collisionBits.assign(map.size.cells(), 0);
    }
    if (anyFront) {
        frontBits.assign(map.size.cells(), 0);
    }
    const double w = map.cellWidth(), h = map.cellHeight();
    for (const MaskSource& s : sources) {
        const bool light = anyLight && s.light;
        const bool collision = anyCollision && s.collision;
        const bool front = anyFront && s.front;
        if (s.parts.empty() || !(light || collision || front)) {
            continue;
        }
        const aether::PlaneRect b = partsBounds(s.parts);
        const prkos::WorldPoint lo = map.toCells({b.left, b.top});
        const prkos::WorldPoint hi = map.toCells({b.right, b.bottom});
        const int i0 = std::max(0, int(std::floor(lo.x))), j0 = std::max(0, int(std::floor(lo.y)));
        const int i1 = std::min(map.size.width - 1, int(std::floor(hi.x)));
        const int j1 = std::min(map.size.height - 1, int(std::floor(hi.y)));
        const float blocked = float(1 - std::clamp(s.transmission, 0., 1.));
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                const double left = map.area.left + i * w, top = map.area.top + j * h;
                std::uint64_t bits = 0;
                for (int sy = 0; sy < n; ++sy) {
                    for (int sx = 0; sx < n; ++sx) {
                        const prkos::WorldPoint p{left + (sx + .5) * w / n, top + (sy + .5) * h / n};
                        for (const SolidPart& part : s.parts) {
                            if (partContains(part, p)) {
                                bits |= std::uint64_t(1) << (sy * n + sx);
                                break;
                            }
                        }
                    }
                }
                if (bits == 0) {
                    continue;
                }
                const std::size_t cell = std::size_t(j) * std::size_t(map.size.width) + std::size_t(i);
                if (light) {
                    const float c = float(std::popcount(bits)) / float(samples);
                    open.cells[cell] *= 1 - c * blocked; // 05.3: blocked share c (1 - tau)
                }
                if (collision) {
                    collisionBits[cell] |= bits;
                }
                if (front) {
                    frontBits[cell] |= bits;
                }
            }
        }
    }
    if (anyLight) {
        masks.light.reset(map.size);
        for (std::size_t k = 0; k < open.cells.size(); ++k) {
            masks.light.cells[k] = 1 - open.cells[k];
        }
    }
    auto coverage = [&](const std::vector<std::uint64_t>& bits, aether::Grid<float>& out) {
        out.reset(map.size);
        for (std::size_t k = 0; k < bits.size(); ++k) {
            out.cells[k] = float(std::popcount(bits[k])) / float(samples);
        }
    };
    if (anyCollision) {
        coverage(collisionBits, masks.collision);
    }
    if (anyFront) {
        coverage(frontBits, masks.front);
    }
    return masks;
}

const ObstacleMasks& MaskCache::get(std::span<const MaskSource> sources, const aether::GridMap& map,
                                    MaskRoles roles) {
    const std::uint64_t key = maskKey(sources, map);
    const std::uint64_t rk =
        std::uint64_t(roles.light) | std::uint64_t(roles.collision) << 1 | std::uint64_t(roles.front) << 2;
    lastRebuilt = !valid || key != masks.key || rk != rolesKey;
    if (!lastRebuilt) {
        return masks;
    }
    // The dirty rectangle: old and new bounds of every source that changed (or came or went).
    std::vector<std::uint64_t> keys;
    std::vector<aether::PlaneRect> bounds;
    aether::PlaneRect dirty{};
    for (std::size_t i = 0; i < sources.size(); ++i) {
        keys.push_back(sourceKey(sources[i]));
        bounds.push_back(partsBounds(sources[i].parts));
        if (i >= sourceKeys.size() || sourceKeys[i] != keys.back()) {
            dirty = unite(dirty, bounds.back());
            if (i < sourceBounds.size()) {
                dirty = unite(dirty, sourceBounds[i]);
            }
        }
    }
    for (std::size_t i = sources.size(); i < sourceBounds.size(); ++i) {
        dirty = unite(dirty, sourceBounds[i]);
    }
    if (valid && !(map.area == masks.map.area && map.size == masks.map.size)) {
        dirty = map.area; // a new grid: everything is new
    }
    masks = buildMasks(sources, map, 4, roles);
    masks.dirty = dirty;
    sourceKeys = std::move(keys);
    sourceBounds = std::move(bounds);
    rolesKey = rk;
    valid = true;
    return masks;
}

void MaskCache::clear() {
    masks = {};
    sourceKeys.clear();
    sourceBounds.clear();
    rolesKey = ~std::uint64_t{0};
    valid = false;
}
} // namespace michelsonMorley
