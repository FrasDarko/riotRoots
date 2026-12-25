#include "prkos/aether/medium.hpp"

#include "prkos/aether/random.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace prkos::aether {
namespace {
constexpr double twoPi = 6.283185307179586;

/// Smooth falloff from 1 at x = 0 to 0 at |x| = 1, with no kink at either end: (1 - x^2)^2.
double falloff(double x) {
    const double s = 1 - x * x;
    return s > 0 ? s * s : 0;
}

/// Bilinear sample between cell centres of a grid laid on `map`; edge cells extend outwards.
template <class T, class Lerp> T bilinear(const Grid<T>& g, const GridMap& map, WorldPoint p, Lerp lerp) {
    const WorldPoint c = map.toCells(p);
    const double fx = c.x - .5, fy = c.y - .5;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const double tx = fx - x0, ty = fy - y0;
    const T top = lerp(g.clampedAt(x0, y0), g.clampedAt(x0 + 1, y0), tx);
    const T bottom = lerp(g.clampedAt(x0, y0 + 1), g.clampedAt(x0 + 1, y0 + 1), tx);
    return lerp(top, bottom, ty);
}
float lerpFloat(float a, float b, double t) {
    return float(a + (b - a) * t);
}
math::Vec2 lerpVec(math::Vec2 a, math::Vec2 b, double t) {
    return a + (b - a) * t;
}

/// Advancing one column adds the same phase to a wave anywhere on the grid.
struct WavePhase {
    double cosine = 1, sine = 0;

    void set(double angle) {
        cosine = std::cos(angle);
        sine = std::sin(angle);
    }

    void advance(WavePhase step) {
        *this = {cosine * step.cosine - sine * step.sine, sine * step.cosine + cosine * step.sine};
    }
};
} // namespace

Medium::Medium(const MediumSettings& settings) : config(settings), cachedWaves(swirlWaves()) {}

void Medium::configure(const MediumSettings& settings) {
    config = settings;
    cachedWaves = swirlWaves();
}

void Medium::clear() {
    smoke = false;
    dynamic.fill(0);
    dynamicNext.fill(0);
    push.fill({});
    pushNext.fill({});
    flow.fill({});
}

std::size_t Medium::bytes() const {
    return (dynamic.cells.size() + dynamicNext.cells.size() + wallFine.cells.size()) * sizeof(float) +
           (push.cells.size() + pushNext.cells.size() + flow.cells.size()) * sizeof(math::Vec2) +
           wall.cells.size() * sizeof(float) + smokeRows.size() * sizeof(SmokeRange);
}

void Medium::shift(Grid<float>& field, Grid<float>& spare, CellShift by) {
    if (by.dx == 0 && by.dy == 0) {
        return;
    }
    spare.reset(field.size, 0.f);
    for (int j = 0; j < field.size.height; j++) {
        for (int i = 0; i < field.size.width; i++) {
            const std::int64_t ti = i + by.dx, tj = j + by.dy;
            if (ti >= 0 && tj >= 0 && ti < field.size.width && tj < field.size.height) {
                spare.at(int(ti), int(tj)) = field.at(i, j);
            }
        }
    }
    std::swap(field, spare);
}

void Medium::shift(Grid<math::Vec2>& field, Grid<math::Vec2>& spare, CellShift by) {
    if (by.dx == 0 && by.dy == 0) {
        return;
    }
    spare.reset(field.size, {});
    for (int j = 0; j < field.size.height; j++) {
        for (int i = 0; i < field.size.width; i++) {
            const std::int64_t ti = i + by.dx, tj = j + by.dy;
            if (ti >= 0 && tj >= 0 && ti < field.size.width && tj < field.size.height) {
                spare.at(int(ti), int(tj)) = field.at(i, j);
            }
        }
    }
    std::swap(field, spare);
}

void Medium::place(const PlaneRect& wanted, GridSize densitySize, GridSize velocitySize, bool cut) {
    const double cellM = cellLadder(wanted.width() / std::max(densitySize.width, 1));
    const double velocityCellM = cellM * double(densitySize.width) / double(std::max(velocitySize.width, 1));
    const LatticeGrid nextDensity = placeOnLattice(wanted, densitySize, cellM);
    const LatticeGrid nextVelocity = placeOnLattice(wanted, velocitySize, velocityCellM);

    const bool resized = densitySize != densityLattice.map.size || velocitySize != velocityLattice.map.size;
    const bool rescaled = std::abs(nextDensity.map.cellWidth() - densityLattice.map.cellWidth()) > 1e-12;
    if (!placed || cut) {
        smoke = false;
        dynamic.reset(densitySize, 0.f);
        dynamicNext.reset(densitySize, 0.f);
        push.reset(velocitySize, {});
        pushNext.reset(velocitySize, {});
    } else if (resized || rescaled) {
        // Another quality or a new rung of the zoom ladder: resample what there is. A change of quality must
        // not make the smoke vanish.
        dynamicNext.reset(densitySize, 0.f);
        for (int j = 0; j < densitySize.height; j++) {
            for (int i = 0; i < densitySize.width; i++) {
                dynamicNext.at(i, j) = sampleDensity(dynamic, nextDensity.map.cellCentre(i, j));
            }
        }
        std::swap(dynamic, dynamicNext);
        dynamicNext.reset(densitySize, 0.f);
        pushNext.reset(velocitySize, {});
        for (int j = 0; j < velocitySize.height; j++) {
            for (int i = 0; i < velocitySize.width; i++) {
                const WorldPoint c = nextVelocity.map.cellCentre(i, j);
                pushNext.at(i, j) = velocityLattice.map.area.contains(c.x, c.y)
                                        ? bilinear(push, velocityLattice.map, c, lerpVec)
                                        : math::Vec2{};
            }
        }
        std::swap(push, pushNext);
        pushNext.reset(velocitySize, {});
    } else {
        shift(dynamic, dynamicNext, shiftOf(densityLattice, nextDensity));
        shift(push, pushNext, shiftOf(velocityLattice, nextVelocity));
    }
    if (flow.size != velocitySize) {
        flow.reset(velocitySize, {});
        wall.reset(velocitySize, 0.f);
    }
    if (wallFine.size != densitySize) {
        wallFine.reset(densitySize, 0.f);
    }
    densityLattice = nextDensity;
    velocityLattice = nextVelocity;
    placed = true;
}

std::array<Medium::SwirlWave, 4> Medium::swirlWaves() const {
    // Four plane waves of a stream function psi; v = (dpsi/dy, -dpsi/dx) has no divergence, so the swirl
    // neither piles smoke up nor thins it out. Directions, phases and speeds come from the seed.
    static constexpr double scales[4] = {1, 1.73, 2.91, 4.37};
    static constexpr double weights[4] = {.6, .3, .15, .08};
    std::array<SwirlWave, 4> waves{};
    if (!(config.swirl > 0 && config.swirlSizeM > 0)) {
        return waves;
    }
    for (std::uint32_t k = 0; k < 4; k++) {
        const double angle = uniform(config.seed, 0xA1, k, Draw::Direction) * twoPi;
        SwirlWave& w = waves[k];
        w.phase = uniform(config.seed, 0xA1, k, Draw::Phase) * twoPi;
        w.omega =
            (.5 + uniform(config.seed, 0xA1, k, Draw::Speed)) * twoPi / std::max(config.swirlSeconds, 1e-3);
        const double wave = twoPi / config.swirlSizeM * scales[k];
        w.kx = wave * std::cos(angle);
        w.ky = wave * std::sin(angle);
        // Amplitude a = swirl * weight / |k| makes the speed of each wave swirl * weight; the velocity of a
        // wave is a * (ky, -kx) * cos(...).
        w.amplitude = config.swirl * weights[k] / wave;
    }
    return waves;
}

WorldPoint Medium::freeVelocity(WorldPoint p, double time) const {
    double vx = config.wind.x, vy = config.wind.y;
    if (config.swirl > 0 && config.swirlSizeM > 0) {
        for (const SwirlWave& w : cachedWaves) {
            const double c = std::cos(w.kx * p.x + w.ky * p.y + w.omega * time + w.phase);
            vx += w.amplitude * w.ky * c;
            vy -= w.amplitude * w.kx * c;
        }
    }
    return {vx, vy};
}

float Medium::atmosphereAt(WorldPoint p) const {
    const double a = config.atmosphere + config.atmosphereGradient * (p.y - config.atmosphereReferenceY);
    return float(a > 0 ? a : 0);
}

float Medium::sampleDensity(const Grid<float>& field, WorldPoint p) const {
    if (field.size.cells() == 0) {
        return 0;
    }
    // Outside the grid there is no dynamic smoke (not the edge value: that would smear it outwards).
    const WorldPoint c = densityLattice.map.toCells(p);
    if (c.x < 0 || c.y < 0 || c.x > field.size.width || c.y > field.size.height) {
        return 0;
    }
    return bilinear(field, densityLattice.map, p, lerpFloat);
}

WorldPoint Medium::sampleFlow(WorldPoint p) const {
    if (flow.size.cells() == 0 || !velocityLattice.map.area.contains(p.x, p.y)) {
        return freeVelocity(p, lastTime);
    }
    const math::Vec2 v = bilinear(flow, velocityLattice.map, p, lerpVec);
    return {v.x, v.y};
}

WorldPoint Medium::velocityAt(WorldPoint p) const {
    return sampleFlow(p);
}

float Medium::densityAt(WorldPoint p) const {
    return atmosphereAt(p) + sampleDensity(dynamic, p);
}

void Medium::step(double dt, double time, std::span<const MediumPush> pushes,
                  std::span<const DensitySplat> sources, const CoverageMask& walls, bool readVelocity,
                  bool adaptiveSmoke) {
    if (!placed || dt <= 0) {
        return;
    }
    lastTime = time;
    const GridMap& vmap = velocityLattice.map;
    const GridMap& dmap = densityLattice.map;

    // 1. Pushes fade (implicitly, stable for any step), then this step's pushes add to them.
    const double keep = 1 / (1 + config.pushFade * dt);
    for (math::Vec2& v : push.cells) {
        v = v * keep;
    }
    for (int j = 0; !pushes.empty() && j < vmap.size.height; j++) {
        for (int i = 0; i < vmap.size.width; i++) {
            const WorldPoint c = vmap.cellCentre(i, j);
            math::Vec2 add{};
            for (const MediumPush& m : pushes) {
                if (m.kind == MediumKind::Puff || m.kind == MediumKind::Source ||
                    m.kind == MediumKind::Hollow) {
                    continue;
                }
                const double dx = c.x - m.centre.x, dy = c.y - m.centre.y;
                const double reach = m.kind == MediumKind::Shockwave ? m.ringRadius + m.width : m.radius;
                if (std::abs(dx) > reach || std::abs(dy) > reach ||
                    (m.boundary && !m.boundary->contains(c))) {
                    continue;
                }
                const double rho = std::sqrt(dx * dx + dy * dy);
                // At the centre itself the outward direction is undefined: no push there.
                const math::Vec2 out = rho > 1e-9 ? math::Vec2{dx / rho, dy / rho} : math::Vec2{};
                switch (m.kind) {
                case MediumKind::Impulse:
                    add = add + out * (m.amount * falloff(rho / m.radius));
                    break;
                case MediumKind::Shockwave:
                    // The front passes a place in about width / speed seconds; scaling each step's share by
                    // speed * dt / width gives the same total push whatever the step.
                    if (m.ringRadius <= m.radius) {
                        add = add + out * (m.amount * falloff((rho - m.ringRadius) / m.width) *
                                           std::min(1.0, m.speed * dt / m.width));
                    }
                    break;
                case MediumKind::Wind:
                    // Per second; with the fade, the push settles at `amount`.
                    add = add + math::Vec2{std::cos(m.directionRad), std::sin(m.directionRad)} *
                                    (m.amount * config.pushFade * dt * falloff(rho / m.radius));
                    break;
                case MediumKind::Vortex:
                    add = add + math::Vec2{-out.y, out.x} *
                                    (m.amount * config.pushFade * dt * falloff(rho / m.radius) *
                                     std::min(1.0, rho / (.5 * m.radius)));
                    break;
                case MediumKind::Puff:
                case MediumKind::Source:
                case MediumKind::Hollow:
                    break; // density only
                }
            }
            push.at(i, j) = push.at(i, j) + add;
        }
    }

    const bool density = smoke || !sources.empty() || std::ranges::any_of(pushes, [](const MediumPush& p) {
                             return p.kind == MediumKind::Puff || p.kind == MediumKind::Source;
                         });
    if (!readVelocity && !density) {
        return;
    }

    // 2. The velocity of this step: wind and swirl, pushes, and walls.
    // Midpoints outside the velocity grid use freeVelocity. Bound each component there too.
    double speed = std::max(std::abs(config.wind.x), std::abs(config.wind.y));
    for (const auto& w : cachedWaves) {
        speed += std::abs(w.amplitude) * std::max(std::abs(w.kx), std::abs(w.ky));
    }
    const bool swirl = config.swirl > 0 && config.swirlSizeM > 0;
    std::array<WavePhase, 4> increment{}, phase{};
    if (swirl) {
        for (std::size_t k = 0; k < cachedWaves.size(); ++k) {
            increment[k].set(cachedWaves[k].kx * vmap.cellWidth());
        }
    }
    for (int j = 0; j < vmap.size.height; j++) {
        // Restart from the world-space phase on every row to bound accumulated error.
        if (swirl) {
            const WorldPoint start = vmap.cellCentre(0, j);
            for (std::size_t k = 0; k < cachedWaves.size(); ++k) {
                const auto& w = cachedWaves[k];
                phase[k].set(w.kx * start.x + w.ky * start.y + w.omega * time + w.phase);
            }
        }
        for (int i = 0; i < vmap.size.width; i++) {
            wall.at(i, j) = walls.sample(vmap.cellCentre(i, j));
            math::Vec2 v{config.wind.x, config.wind.y};
            if (swirl) {
                for (std::size_t k = 0; k < cachedWaves.size(); ++k) {
                    const auto& w = cachedWaves[k];
                    v.x += w.amplitude * w.ky * phase[k].cosine;
                    v.y -= w.amplitude * w.kx * phase[k].cosine;
                    phase[k].advance(increment[k]);
                }
            }
            flow.at(i, j) = v + push.at(i, j);
        }
    }
    for (int j = 0; j < vmap.size.height; j++) {
        for (int i = 0; i < vmap.size.width; i++) {
            math::Vec2& v = flow.at(i, j);
            if (wall.at(i, j) >= .5f) {
                v = {};
                continue;
            }
            // The gradient of the wall's coverage points into the wall: take away what moves along it.
            const math::Vec2 g{double(wall.clampedAt(i + 1, j) - wall.clampedAt(i - 1, j)),
                               double(wall.clampedAt(i, j + 1) - wall.clampedAt(i, j - 1))};
            const double len = math::length(g);
            if (len > 1e-6) {
                const math::Vec2 n = g * (1 / len);
                const double into = math::dot(v, n);
                if (into > 0) {
                    v = v - n * into;
                }
            }
            speed = std::max(speed, std::max(std::abs(v.x), std::abs(v.y)));
        }
    }

    // Particles can still follow the velocity above when the only fog is the analytic atmosphere.
    if (!density) {
        return;
    }

    // 3. Only a point within one step of nonzero density can receive smoke. Find the bounds
    // after any shift or resampling. Leave a cell for the bilinear filter at the trace end.
    const auto [width, height] = dmap.size;
    const double cell = dmap.cellWidth();
    if (smoke) {
        const int reach = int(std::min(std::ceil(speed * dt / cell), double(std::max(width, height)))) + 1;
        smokeRows.assign(std::size_t(height), {width, 0});
        for (int j = 0; j < height; ++j) {
            int left = 0, right = width;
            while (left < width && dynamic.at(left, j) <= 0) {
                ++left;
            }
            if (left == width) {
                continue;
            }
            while (right > left + 1 && dynamic.at(right - 1, j) <= 0) {
                --right;
            }
            // Each source row can feed its neighbours, including across empty rows.
            left = std::max(0, left - reach);
            right = std::min(width, right + reach);
            for (int y = std::max(0, j - reach); y < std::min(height, j + reach + 1); ++y) {
                auto& range = smokeRows[std::size_t(y)];
                range.left = std::min(range.left, left);
                range.right = std::max(range.right, right);
            }
        }
        dynamicNext.fill(0);
    }
    // Sample collision only where smoke travels or a source adds density. A trace can reach
    // outside the destination bounds, so cache by the cell it actually visits.
    wallFine.fill(-1.f);
    const auto solid = [&](int x, int y) {
        auto& coverage = wallFine.at(x, y);
        if (coverage < 0) {
            coverage = walls.sample(dmap.cellCentre(x, y));
        }
        return coverage >= .5f;
    };
    const auto blocked = [&](WorldPoint p) {
        const WorldPoint c = dmap.toCells(p);
        const int x = int(std::floor(c.x)), y = int(std::floor(c.y));
        return wallFine.inside(x, y) && solid(x, y);
    };
    const float fade = float(std::exp(-config.decay * dt));
    for (int j = 0; smoke && j < height; j++) {
        const auto [left, right] = smokeRows[std::size_t(j)];
        if (left >= right)
            continue;
        // Protect the central six metres and active plumes. Compute their span once per row.
        double fineLeft = 0, fineRight = width;
        if (adaptiveSmoke) {
            fineLeft = width * .5 - 3 / dmap.cellWidth();
            fineRight = width - fineLeft;
            const auto preserve = [&](WorldPoint centre, double radius) {
                if (std::abs(centre.y - dmap.cellCentre(0, j).y) > radius)
                    return;
                const double x = dmap.toCells(centre).x;
                fineLeft = std::min(fineLeft, x - radius / dmap.cellWidth());
                fineRight = std::max(fineRight, x + radius / dmap.cellWidth());
            };
            for (const auto& pushEvent : pushes)
                preserve(pushEvent.centre,
                         1 + std::max(pushEvent.radius, pushEvent.ringRadius + pushEvent.width));
            for (const auto& source : sources)
                preserve(source.centre, source.radius + 1);
        }
        for (int i = left; i < right; i++) {
            if (solid(i, j)) {
                continue;
            }
            const WorldPoint p = dmap.cellCentre(i, j);
            const WorldPoint v1 = sampleFlow(p);
            const WorldPoint mid{p.x - v1.x * dt / 2, p.y - v1.y * dt / 2};
            // Only drop the midpoint sample in thin smoke. Keep every wall substep.
            const bool far = i + .5 < fineLeft || i + .5 > fineRight;
            const WorldPoint v2 = far && dynamic.at(i, j) < .15f ? v1 : sampleFlow(mid);
            const double dx = v2.x * dt, dy = v2.y * dt;
            // Substeps of at most half a cell, so that a wall one cell thick is always seen.
            const int steps = std::max(1, int(std::ceil(std::sqrt(dx * dx + dy * dy) / (.5 * cell))));
            WorldPoint q = p;
            for (int s = 0; s < steps; s++) {
                const WorldPoint next{q.x - dx / steps, q.y - dy / steps};
                if (blocked(next)) {
                    break;
                }
                q = next;
            }
            dynamicNext.at(i, j) = sampleDensity(dynamic, q) * fade;
        }
    }
    if (smoke) {
        std::swap(dynamic, dynamicNext);
    }

    // 4. Work on one strip at a time. Only visit a source's footprint, still accumulating in
    // double in the authored order (in particular, a hollow after a puff must affect that puff).
    constexpr int strip = 256;
    std::array<double, strip> row;
    smoke = false;
    for (int j = 0; j < dmap.size.height; j++) {
        const double y = dmap.cellCentre(0, j).y;
        for (int start = 0; start < dmap.size.width; start += strip) {
            const int end = std::min(start + strip, dmap.size.width);
            for (int i = start; i < end; i++) {
                row[std::size_t(i - start)] = dynamic.at(i, j);
            }
            const auto disc = [&](WorldPoint centre, double radius, const auto& boundary, auto apply) {
                const double dy = y - centre.y;
                if (std::abs(dy) >= radius) {
                    return;
                }
                const auto edge = [&](double x) {
                    return std::clamp((x - dmap.area.left) / cell, double(start), double(end));
                };
                const int lo = int(std::floor(edge(centre.x - radius)));
                const int hi = int(std::ceil(edge(centre.x + radius)));
                for (int i = lo; i < hi; i++) {
                    const auto p = dmap.cellCentre(i, j);
                    if (boundary && !boundary->contains(p))
                        continue;
                    const double dx = p.x - centre.x;
                    apply(row[std::size_t(i - start)], falloff(std::sqrt(dx * dx + dy * dy) / radius));
                }
            };
            for (const MediumPush& m : pushes) {
                if (m.kind == MediumKind::Puff) {
                    disc(m.centre, m.radius, m.boundary, [&](double& d, double g) { d += m.amount * g; });
                } else if (m.kind == MediumKind::Source) {
                    disc(m.centre, m.radius, m.boundary,
                         [&](double& d, double g) { d += m.amount * g * dt; });
                } else if (m.kind == MediumKind::Hollow) {
                    disc(m.centre, m.radius, m.boundary,
                         [&](double& d, double g) { d *= 1 - clampFinite(m.amount, 0., 1.) * g; });
                }
            }
            for (const DensitySplat& s : sources) {
                disc(s.centre, std::max(s.radius, .5 * cell), s.boundary,
                     [&](double& d, double g) { d += s.perSecond * dt * g; });
            }
            for (int i = start; i < end; i++) {
                const double d = row[std::size_t(i - start)];
                const float value =
                    d > 0 && !solid(i, j) ? float(clampFinite(d, 0., config.maxDensity)) : 0.f;
                dynamic.at(i, j) = value;
                smoke = smoke || value > 0;
            }
        }
    }
}
} // namespace prkos::aether
