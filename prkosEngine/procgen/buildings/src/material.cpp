#include "prkos/procgen/buildings/material.hpp"

#include <algorithm>
#include <cmath>

// The arithmetic is the shader's, step by step and in the same precision (buildingMaterial.glsl): change
// both.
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
// Three smooth noises from -1 to 1.
Vec3 valueNoise(const Vec3& p, std::uint32_t seed) {
    const Cell c = cellOf(p);
    Vec3 sum{};
    for (int n = 0; n < 8; ++n) {
        const int i = n & 1, j = n >> 1 & 1, k = n >> 2;
        const Vec3 g = randomAt(c.node[0] + i, c.node[1] + j, c.node[2] + k, seed);
        for (size_t axis = 0; axis < 3; ++axis) {
            sum[axis] += weight(c, i, j, k) * g[axis];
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
} // namespace

std::optional<std::uint32_t> paletteIndex(std::string_view id) {
    const auto found = std::ranges::find(palettes, id, &Palette::id);
    return found == palettes.end() ? std::nullopt : std::optional(std::uint32_t(found - palettes.begin()));
}

bool Material::valid() const {
    const auto within = [](double v, double low, double high) { return v >= low && v <= high; };
    return palette < palettes.size() && within(patchM, 1, 8) && within(strength, 0, 1) &&
           within(relief, 0, 2) && within(wear, 0, 1);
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
} // namespace prkos::buildings
