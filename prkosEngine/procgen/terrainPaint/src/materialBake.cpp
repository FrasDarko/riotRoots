// Port of src/materialbake.js (Rock.materialbake): the procedurally baked default DETAIL and FACET
// textures of the rock material. Pure; the bytes are checked against a fixture by their hash.
// Keep the order of floating-point operations (see prkosEngine/procgen/terrain/DETERMINISM.md).
#include "prkos/procgen/terrainPaint/material.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"

#include <cmath>

namespace prkos::terrain::paint {
namespace {
using core::clamp;
using core::ihash;
using core::smoothstep;

constexpr double GX[8] = {1, -1, 0, 0, 0.7071, -0.7071, 0.7071, -0.7071};
constexpr double GY[8] = {0, 0, 1, -1, 0.7071, 0.7071, -0.7071, -0.7071};
// ((a % p) + p) % p: JavaScript's % on numbers is fmod
double wrap(double a, double p) {
    return std::fmod(std::fmod(a, p) + p, p);
}
// A value stored in a Uint8ClampedArray: clamped to 0..255 and rounded to the nearest integer, halves to
// the even one.
std::uint8_t toUint8Clamp(double x) {
    if (!(x > 0)) {
        return 0; // also NaN
    }
    if (x >= 255) {
        return 255;
    }
    const double f = std::floor(x), rest = x - f;
    const int i = static_cast<int>(f);
    if (rest < 0.5) {
        return static_cast<std::uint8_t>(i);
    }
    if (rest > 0.5) {
        return static_cast<std::uint8_t>(i + 1);
    }
    return static_cast<std::uint8_t>(i % 2 == 0 ? i : i + 1);
}

// periodic gradient noise: lattice periods (px, py), range about [-1, 1]
double pnoise(double x, double y, double px, double py, double s) {
    const double ix = std::floor(x), iy = std::floor(y), fx = x - ix, fy = y - iy;
    const auto h = [px, py, s](double a, double b) { return ihash(wrap(a, px), wrap(b, py), s) & 7u; };
    const unsigned h00 = h(ix, iy), h10 = h(ix + 1, iy), h01 = h(ix, iy + 1), h11 = h(ix + 1, iy + 1);
    const double n00 = GX[h00] * fx + GY[h00] * fy, n10 = GX[h10] * (fx - 1) + GY[h10] * fy;
    const double n01 = GX[h01] * fx + GY[h01] * (fy - 1), n11 = GX[h11] * (fx - 1) + GY[h11] * (fy - 1);
    const double u = fx * fx * fx * (fx * (fx * 6 - 15) + 10), v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    const double a = n00 + (n10 - n00) * u, b = n01 + (n11 - n01) * u;
    return (a + (b - a) * v) * 1.4;
}
// fractal sum over octaves; (u, v) in tiles [0, 1), cells = lattice cells per tile in x / y at octave 0
double fbm(double u, double v, double cx, double cy, int oct, double s) {
    double sum = 0, amp = 1, norm = 0;
    for (int o = 0; o < oct; o++) {
        sum += amp * pnoise(u * cx, v * cy, cx, cy, s + o * 101);
        norm += amp;
        amp *= 0.5;
        cx *= 2;
        cy *= 2;
    }
    return sum / norm;
}
// periodic Voronoi with n x ny cells per tile: distance (in tiles) to the nearest cell edge and the hash of
// the pair of cells that share it
struct VoronoiEdge {
    double dist, edge;
    std::uint32_t pair, cell, cell2;
};
VoronoiEdge voronoiEdge(double u, double v, double n, double s, double ny) {
    const double qx = u * n, qy = v * ny, ix = std::floor(qx), iy = std::floor(qy);
    double d1 = 1e9, d2 = 1e9, p1x = 0, p1y = 0, p2x = 0, p2y = 0;
    std::uint32_t h1 = 0, h2 = 0;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            const double cx = ix + i, cy = iy + j;
            const std::uint32_t h = ihash(wrap(cx, n), wrap(cy, ny), s);
            const double fx = cx + 0.15 + 0.7 * ((h & 0xffffu) / 65535.0),
                         fy = cy + 0.15 + 0.7 * ((h >> 16) / 65535.0);
            const double d = (fx - qx) * (fx - qx) + (fy - qy) * (fy - qy);
            if (d < d1) {
                d2 = d1;
                p2x = p1x;
                p2y = p1y;
                h2 = h1;
                d1 = d;
                p1x = fx;
                p1y = fy;
                h1 = h;
            } else if (d < d2) {
                d2 = d;
                p2x = fx;
                p2y = fy;
                h2 = h;
            }
        }
    }
    const double bx = p2x - p1x, by = p2y - p1y, length = jsm::hypot(bx, by),
                 bl = length != 0 ? length : 1e-6;
    const double edge = ((qx - (p1x + p2x) / 2) * bx + (qy - (p1y + p2y) / 2) * by) / bl; // <= 0 on p1's side
    return {std::abs(edge) / n, std::abs(edge), h1 ^ h2, h1, h2};
}
} // namespace

Texture bakeDetail(int size, double seed) {
    const int N = size;
    Texture out{N, N, std::vector<std::uint8_t>(static_cast<size_t>(N) * static_cast<size_t>(N) * 4)};
    const double px = 1.0 / N;
    for (int y = 0; y < N; y++) {
        for (int x = 0; x < N; x++) {
            const double u = (x + 0.5) * px, v = (y + 0.5) * px;
            // R: mottling
            const double m = fbm(u, v, 4, 4, 4, seed + 11);
            // G: streaks - long strokes along x, darker ones where a second layer peaks
            const double st = fbm(u, v, 3, 18, 3, seed + 23);
            const double dark = smoothstep(0.35, 0.7, pnoise(u * 5, v * 40, 5, 40, seed + 29)) *
                                smoothstep(-0.1, 0.4, pnoise(u * 2, v * 6, 2, 6, seed + 31));
            const double g = st * 0.7 - dark * 0.9;
            // B: grain and pits
            const double gr = pnoise(u * 96, v * 96, 96, 96, seed + 41) * 0.6 +
                              pnoise(u * 48, v * 48, 48, 48, seed + 43) * 0.4;
            const double pit = smoothstep(0.55, 0.85, pnoise(u * 36, v * 36, 36, 36, seed + 47)) *
                               smoothstep(0, 0.5, fbm(u, v, 3, 3, 2, seed + 53));
            const double b = gr * 0.6 - pit * 1.2;
            // A: cracks - some Voronoi edges, width varying along them
            // domain-warped Voronoi: crooked cracks instead of straight polygon edges
            const double wu = u + 0.035 * fbm(u, v, 6, 6, 3, seed + 71),
                         wv = v + 0.035 * fbm(u, v, 6, 6, 3, seed + 73);
            const VoronoiEdge ve = voronoiEdge(wrap(wu, 1), wrap(wv, 1), 7, seed + 61, 7);
            const bool keep = (ve.pair % 1000u) / 1000.0 < 0.3;
            const double wdt = (0.9 + 0.8 * pnoise(u * 20, v * 20, 20, 20, seed + 67)) * px;
            const double crack = keep ? 1 - smoothstep(0, std::max(0.2 * px, wdt), ve.dist) : 0;
            const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)) * 4;
            out.rgba[i] = toUint8Clamp(clamp(128 + m * 150, 0, 255));
            out.rgba[i + 1] = toUint8Clamp(clamp(128 + g * 140, 0, 255));
            out.rgba[i + 2] = toUint8Clamp(clamp(128 + b * 150, 0, 255));
            out.rgba[i + 3] = toUint8Clamp(clamp(255 - crack * 127, 128, 255));
        }
    }
    return out;
}

Texture bakeFacets(int size, double seed, std::array<int, 2> cells) {
    const int N = size;
    Texture out{N, N, std::vector<std::uint8_t>(static_cast<size_t>(N) * static_cast<size_t>(N) * 4)};
    // tilt and value of a cell
    const auto cellOf = [seed](std::uint32_t h) {
        const std::uint32_t g = ihash(h & 0xffffu, h >> 16, seed + 97);
        return std::array<double, 3>{((g & 255u) / 255.0 - 0.5) * 2, (((g >> 8) & 255u) / 255.0 - 0.5) * 2,
                                     ((g >> 16) & 255u) / 255.0 - 0.5};
    };
    for (int y = 0; y < N; y++) {
        for (int x = 0; x < N; x++) {
            const double u = (x + 0.5) / N, v = (y + 0.5) / N;
            // slightly warped cells: facets with irregular outlines
            const double wu = u + 0.02 * fbm(u, v, 5, 5, 2, seed + 81),
                         wv = v + 0.02 * fbm(u, v, 5, 5, 2, seed + 83);
            const VoronoiEdge ve = voronoiEdge(wrap(wu, 1), wrap(wv, 1), cells[0], seed + 91, cells[1]);
            // near the edge blended with the neighbour cell (soft facet edges)
            const std::array<double, 3> a = cellOf(ve.cell), b = cellOf(ve.cell2);
            const double t = 0.5 + 0.5 * smoothstep(0, 0.18, ve.edge);
            const double tx = b[0] + (a[0] - b[0]) * t, ty = b[1] + (a[1] - b[1]) * t,
                         val = b[2] + (a[2] - b[2]) * t;
            const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)) * 4;
            out.rgba[i] = toUint8Clamp(clamp(128 + tx * 127, 0, 255));
            out.rgba[i + 1] = toUint8Clamp(clamp(128 + ty * 127, 0, 255));
            out.rgba[i + 2] = toUint8Clamp(clamp(128 + val * 254, 0, 255));
            // cell-space distance, 0.5 cell = far
            out.rgba[i + 3] = toUint8Clamp(clamp(128 + std::min(1.0, ve.edge * 2) * 127, 128, 255));
        }
    }
    return out;
}
} // namespace prkos::terrain::paint
