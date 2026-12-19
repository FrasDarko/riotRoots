#include "prkos/procgen/buildings/material.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

// The arithmetic is the shaders', step by step and in the same precision (spaceNoise.glsl,
// buildingMaterial.glsl, buildingSkin.frag): change both.
namespace prkos::buildings {
namespace {
using Vec3 = std::array<float, 3>;

// The lattice of the noises is turned against the axes: walls, floors and fronts are square to those, and
// would lie in planes of it, where a gradient noise is zero at every node.
Vec3 turned(const Vec3& p) {
    return {.8f * p[0] + .36f * p[1] + .48f * p[2], -.6f * p[0] + .48f * p[1] + .64f * p[2],
            -.8f * p[1] + .6f * p[2]};
}
// Three numbers from -1 to 1 at a node of the lattice.
Vec3 randomAt(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t seed) {
    std::uint32_t h = std::uint32_t(x) * 0x8DA6B343u ^ std::uint32_t(y) * 0xD8163841u ^
                      std::uint32_t(z) * 0xCB1AB31Fu ^ seed * 0x9E3779B9u;
    h ^= h >> 16;
    h *= 0x45D9F3B5u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 16;
    const auto part = [](std::uint32_t bits) { return float(bits & 1023u) / 511.5f - 1.f; };
    return {part(h), part(h >> 10), part(h >> 20)};
}
struct Cell {
    std::array<std::int32_t, 3> node;
    Vec3 f, u; // within the cell, and eased so that the second derivative is continuous too
};
Cell cellOf(const Vec3& p) {
    Cell c{};
    for (size_t k = 0; k < 3; ++k) {
        const float whole = std::floor(p[k]);
        c.node[k] = std::int32_t(whole);
        c.f[k] = p[k] - whole;
        c.u[k] = c.f[k] * c.f[k] * c.f[k] * (c.f[k] * (c.f[k] * 6.f - 15.f) + 10.f);
    }
    return c;
}
// How much the corner (i, j, k) of a cell counts.
float weight(const Cell& c, int i, int j, int k) {
    return (i ? c.u[0] : 1 - c.u[0]) * (j ? c.u[1] : 1 - c.u[1]) * (k ? c.u[2] : 1 - c.u[2]);
}
// A smooth noise about 1 wide, mostly from -0.5 to 0.5.
float gradientNoise(const Vec3& p, std::uint32_t seed) {
    const Cell c = cellOf(p);
    float sum = 0;
    for (int n = 0; n < 8; ++n) {
        const int i = n & 1, j = n >> 1 & 1, k = n >> 2;
        const Vec3 g = randomAt(c.node[0] + i, c.node[1] + j, c.node[2] + k, seed);
        sum += weight(c, i, j, k) *
               (g[0] * (c.f[0] - float(i)) + g[1] * (c.f[1] - float(j)) + g[2] * (c.f[2] - float(k)));
    }
    return sum;
}
// Three smooth noises from -1 to 1. `slopes`: how they change along each axis.
Vec3 valueNoise(const Vec3& p, std::uint32_t seed, std::array<Vec3, 3>* slopes = nullptr) {
    const Cell c = cellOf(p);
    Vec3 sum{}, steep{};
    for (size_t axis = 0; axis < 3; ++axis) {
        steep[axis] = 30 * c.f[axis] * c.f[axis] * (c.f[axis] - 1) * (c.f[axis] - 1);
    }
    for (int n = 0; n < 8; ++n) {
        const std::array<int, 3> corner{n & 1, n >> 1 & 1, n >> 2};
        const Vec3 g = randomAt(c.node[0] + corner[0], c.node[1] + corner[1], c.node[2] + corner[2], seed);
        for (size_t part = 0; part < 3; ++part) {
            sum[part] += weight(c, corner[0], corner[1], corner[2]) * g[part];
        }
        for (size_t axis = 0; slopes && axis < 3; ++axis) {
            const size_t a = (axis + 1) % 3, b = (axis + 2) % 3;
            const float w = (corner[axis] ? steep[axis] : -steep[axis]) * (corner[a] ? c.u[a] : 1 - c.u[a]) *
                            (corner[b] ? c.u[b] : 1 - c.u[b]);
            for (size_t part = 0; part < 3; ++part) {
                (*slopes)[axis][part] += w * g[part];
            }
        }
    }
    return sum;
}
Vec3 scaled(const Vec3& p, float s) {
    return {p[0] * s, p[1] * s, p[2] * s};
}
float smoothstep(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
float dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Vec3 minus(const Vec3& a, const Vec3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
void add(Vec3& sum, float times, const Vec3& v) {
    for (size_t k = 0; k < 3; ++k) {
        sum[k] += times * v[k];
    }
}
// turned(), undone.
Vec3 turnedBack(const Vec3& p) {
    return {.8f * p[0] - .6f * p[1], .36f * p[0] + .48f * p[1] - .8f * p[2],
            .48f * p[0] + .64f * p[1] + .6f * p[2]};
}

// The nearest border between two cells of the points strewn one to each cube of the unit lattice, .15 to .85
// along it: how far it is and which way is straight away from it. Nothing nearer than `reach`: `reach`, and
// no way.
struct Border {
    float distance;
    Vec3 away;
};
Border borderAt(const Vec3& q, float reach, std::uint32_t seed) {
    // The four cubes along each axis round `q`, which lies in the middle two: every point within 1.65 of it.
    std::array<std::int32_t, 3> first{};
    Vec3 f{};
    for (size_t k = 0; k < 3; ++k) {
        first[k] = std::int32_t(std::floor(q[k] - .5f)) - 1;
        f[k] = q[k] - float(first[k]);
    }
    const auto point = [&](int n) { // from q
        const int x = n & 3, y = n >> 2 & 3, z = n >> 4;
        const Vec3 r = randomAt(first[0] + x, first[1] + y, first[2] + z, seed);
        return Vec3{float(x) + .5f + .35f * r[0] - f[0], float(y) + .5f + .35f * r[1] - f[1],
                    float(z) + .5f + .35f * r[2] - f[2]};
    };
    float least = std::numeric_limits<float>::max();
    Vec3 nearest{};
    for (int n = 0; n < 64; ++n) {
        const Vec3 v = point(n);
        if (dot(v, v) < least) {
            least = dot(v, v);
            nearest = v;
        }
    }
    // The border with another point lies on the plane halfway between the two; its distance changes straight
    // along the line between them. (The shader skips the points further than the nearest plus twice the
    // reach: their planes lie beyond it.)
    Border border{reach, {}};
    for (int n = 0; n < 64; ++n) {
        const Vec3 v = point(n), between = minus(nearest, v);
        const float apart = dot(between, between);
        if (apart < 1e-6f) {
            continue; // the nearest itself
        }
        const float distance = .5f * (dot(v, v) - least) / std::sqrt(apart);
        if (distance < border.distance) {
            border = {std::max(distance, 0.f), scaled(between, 1 / std::sqrt(apart))};
        }
    }
    return border;
}
// The same in metres at `at` (turned()), with the displacement; `away` is the distance's gradient there, in
// the level's frame.
Border networkAt(const Vec3& at, const ReliefSizes::Network& network, float withinM, std::uint32_t seed) {
    const float warpM = float(network.warpM), perWave = float(1 / network.warpScaleM);
    std::array<Vec3, 3> slopes{};
    Vec3 q = at;
    add(q, warpM, valueNoise(scaled(at, perWave), seed + 11, &slopes));
    const Border border =
        borderAt(scaled(q, float(1 / network.cellM)), withinM * float(1 / network.cellM), seed);
    Vec3 away = border.away;
    for (size_t axis = 0; axis < 3; ++axis) {
        away[axis] += warpM * perWave * dot(slopes[axis], border.away);
    }
    return {border.distance * float(network.cellM), turnedBack(away)};
}
float groove(float distance, float width) {
    return 1 - smoothstep(0, width, std::abs(distance));
}
// What is left of a network whose cells are `cellM` apart, over pixels `pixelM` wide.
float unfaded(float pixelM, double cellM) {
    return 1 - smoothstep(float(reliefField.fadeFrom), float(reliefField.fadeTo), pixelM / float(cellM));
}
// How crackled the glaze is at `at` (turned()), and how that changes there, in the level's frame.
float zoneAt(const Vec3& at, double above, std::uint32_t seed, Vec3& slope) {
    constexpr auto& f = reliefField;
    std::array<Vec3, 3> slopes{};
    const float field = .5f + .5f * valueNoise(scaled(at, float(1 / f.zoneM)), seed + f.zoneSeed, &slopes)[0];
    const float t = std::clamp((field - float(above - f.zoneEdge)) / float(2 * f.zoneEdge), 0.f, 1.f);
    slope = turnedBack(scaled({slopes[0][0], slopes[1][0], slopes[2][0]},
                              6 * t * (1 - t) / float(2 * f.zoneEdge) * .5f * float(1 / f.zoneM)));
    return t * t * (3 - 2 * t);
}
} // namespace

std::optional<std::uint32_t> paletteIndex(std::string_view id) {
    const auto found = std::ranges::find(palettes, id, &Palette::id);
    return found == palettes.end() ? std::nullopt : std::optional(std::uint32_t(found - palettes.begin()));
}

bool Material::valid() const {
    const auto within = [](double v, double low, double high) { return v >= low && v <= high; };
    return palette < palettes.size() && within(patchM, 1, 8) && within(strength, 0, 1) &&
           within(relief, 0, 2) && within(wear, 0, 1) && within(cellM, .6, 1.2) &&
           within(cellReliefM, 0, .006) && within(crackleM, .08, .2) && within(crackleStrength, 0, 2) &&
           within(crackleCoverage, 0, 1);
}

std::array<float, 2> pigmentFields(const Material& material, const std::array<float, 3>& at) {
    constexpr auto& f = pigmentField;
    const std::uint32_t seed = material.seed * 8;
    const Vec3 p = turned(at);
    const Vec3 warp = valueNoise(scaled(p, float(1 / f.warpScaleM)), seed);
    Vec3 q{};
    for (size_t k = 0; k < 3; ++k) {
        q[k] = (p[k] + float(f.warpM) * warp[k]) * float(1 / material.patchM);
    }
    const float rim = float(f.rim) * gradientNoise(scaled(p, float(1 / f.rimM)), seed + 1);
    return {float(f.patches) * gradientNoise(q, seed + 2) +
                float(f.detail) * gradientNoise(scaled(q, 2), seed + 3) + rim,
            gradientNoise(scaled(q, float(f.rareScale)), seed + 4) + rim};
}

std::array<float, pigmentCount> pigmentShares(const Material& material, const std::array<float, 3>& p) {
    constexpr auto& f = pigmentField;
    const auto [field, rareField] = pigmentFields(material, p);
    const auto above = [](float value, double threshold) {
        return smoothstep(float(threshold - f.edge), float(threshold + f.edge), value);
    };
    const float rare = above(rareField, f.rareAbove), rest = 1 - rare;
    const float secondary = (1 - above(field, f.secondaryBelow)) * rest;
    const float accent = above(field, f.accentAbove) * rest;
    return {rest - secondary - accent, secondary, accent, rare};
}

ReliefSizes reliefSizes(const Material& material) {
    constexpr auto& f = reliefField;
    const auto sized = [](const CellNetwork& network, double cellM) {
        return ReliefSizes::Network{cellM, network.warp * cellM, network.warpScale * cellM,
                                    network.reach * cellM};
    };
    return {.cells = sized(f.cells, material.cellM),
            .crackle = sized(f.crackle, material.crackleM),
            .riseM = f.rise * material.cellM,
            .fineCrackM = std::min(f.fineCrack * material.crackleM, f.fineCrackMostM),
            .zonesAbove = zoneThreshold(material.crackleCoverage)};
}

double zoneThreshold(double coverage) {
    if (coverage > .5) {
        return 1 - zoneThreshold(1 - coverage); // the field is as often high as low
    }
    // The field's quantiles over space from its highest values down, a twentieth of it to a step. At the end
    // the whole edge of a zone lies outside the field, so that nothing is crackled.
    constexpr std::array<double, 11> above{
        1 + reliefField.zoneEdge, .8319, .7693, .7222, .6826, .6474, .6152, .5850, .5561, .5278, .5};
    const double at = std::max(coverage, 0.) * 20;
    const size_t step = std::min(size_t(at), above.size() - 2);
    return std::lerp(above[step], above[step + 1], at - double(step));
}

float crackledAt(const Material& material, const std::array<float, 3>& p) {
    Vec3 slope{};
    return zoneAt(turned(p), zoneThreshold(material.crackleCoverage), material.seed * 8, slope);
}

Relief reliefAt(const Material& material, const std::array<float, 3>& p, const PixelOnSurface& pixel) {
    constexpr auto& f = reliefField;
    const ReliefSizes sizes = reliefSizes(material);
    const std::uint32_t seed = material.seed * 8;
    const Vec3 at = turned(p);
    const float across = std::sqrt(dot(pixel.across, pixel.across)),
                down = std::sqrt(dot(pixel.down, pixel.down));
    const float narrow = std::min(across, down), wide = std::max(across + down, float(f.finestM));

    Vec3 zoneSlope{};
    const float zone = zoneAt(at, sizes.zonesAbove, seed, zoneSlope);
    Relief relief;
    // Adds the height `profile` gives by the distance to a border of `network`, level from `levelM` on.
    // `byZone`: how the height changes with the zone.
    const auto addNetwork = [&](const ReliefSizes::Network& network, std::uint32_t networkSeed, float levelM,
                                const auto& profile, const auto& byZone) {
        const float withinM = std::min(levelM + .5f * wide, float(network.reachM));
        const Border border = networkAt(at, network, withinM, seed + networkSeed);
        // The mean slope over the pixel: the profile's rise from one side of it to the other, across the
        // border, which the profile goes on behind as in a mirror.
        const float there = std::abs(dot(border.away, pixel.across)) + std::abs(dot(border.away, pixel.down));
        const float over = std::clamp(there, float(f.finestM), 2 * (withinM - levelM));
        const float left = unfaded(narrow, network.cellM) * unfaded(there, network.cellM);
        relief.height += left * profile(border.distance);
        add(relief.slope,
            left * (profile(border.distance + .5f * over) - profile(border.distance - .5f * over)) / over,
            border.away);
        add(relief.slope, left * byZone(border.distance), zoneSlope);
    };
    const float crack = float(material.crackleStrength * f.crackDepthM), rest = float(f.restCracks);
    const float fine = float(material.crackleStrength * f.fineCrackDepthM);
    addNetwork(
        sizes.cells, f.cells.seed, float(sizes.riseM),
        [&](float d) {
            return -float(material.cellReliefM) * (1 - groove(d, float(sizes.riseM))) -
                   (rest + (1 - rest) * zone) * crack * groove(d, float(f.crackM));
        },
        [&](float d) { return -(1 - rest) * crack * groove(d, float(f.crackM)); });
    addNetwork(
        sizes.crackle, f.crackle.seed, float(sizes.fineCrackM),
        [&](float d) { return -zone * fine * groove(d, float(sizes.fineCrackM)); },
        [&](float d) { return -fine * groove(d, float(sizes.fineCrackM)); });
    return relief;
}
} // namespace prkos::buildings
