#include "prkos/aether/composite.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::aether {
namespace {
float finiteOr0(float v) {
    return std::isfinite(v) ? v : 0.f;
}
Rgb finiteRgb(Rgb c) {
    return {std::max(finiteOr0(c.r), 0.f), std::max(finiteOr0(c.g), 0.f), std::max(finiteOr0(c.b), 0.f)};
}

/// Bilinear corners of `p` between cell centres: the four cells and their weights.
struct Corners {
    int x0 = 0, y0 = 0;
    float tx = 0, ty = 0;
};
Corners cornersOf(const GridMap& map, WorldPoint p) {
    const WorldPoint c = map.toCells(p);
    const double fx = c.x - .5, fy = c.y - .5;
    Corners k;
    k.x0 = int(std::floor(fx));
    k.y0 = int(std::floor(fy));
    k.tx = float(fx - k.x0);
    k.ty = float(fy - k.y0);
    return k;
}
} // namespace

Rgba fogFilm(const FogLook& look, float density, float front, Rgb light) {
    const float rho = std::max(finiteOr0(density), 0.f);
    const float m = std::clamp(finiteOr0(front), 0.f, 1.f);
    const float tView = std::exp(-std::max(look.sigmaView, 0.f) * rho * std::max(look.depthM, 0.f));
    const float a = (1 - tView) * (1 - m);
    const Rgb lit = finiteRgb(look.ambient) + finiteRgb(look.scatterColour) *
                                                  std::max(finiteOr0(look.scatterGain), 0.f) *
                                                  finiteRgb(light);
    const Rgb c = finiteRgb(lit) * a;
    return {c.r, c.g, c.b, a};
}

FilmHalves splitFilm(Rgba film) {
    // Two equal halves h with h + (1 - h.a) h == film: alpha 1 - sqrt(1 - A), colour C / (2 - alpha).
    const float a = std::clamp(film.a, 0.f, 1.f);
    const float half = 1 - std::sqrt(1 - a);
    const float k = 1 / (2 - half);
    const Rgba h{film.r * k, film.g * k, film.b * k, half};
    return {h, h};
}

Paint composeLayers(Paint behind, const FilmHalves& film, Paint inside, Paint front, float frontMask,
                    float filmBloomScale) {
    const float keep = 1 - std::clamp(finiteOr0(frontMask), 0.f, 1.f);
    Paint out = scaled(behind, keep);
    out = paintOver(asPaint(film.back, filmBloomScale), out);
    out = paintOver(scaled(inside, keep), out);
    out = paintOver(asPaint(film.front, filmBloomScale), out);
    return paintOver(front, out);
}

Rgb upsampleLight(const Grid<Rgb>& light, const Grid<float>& coverage, const GridMap& map, WorldPoint p,
                  float here, const EdgeGuide& guide) {
    if (light.size.cells() == 0 || coverage.size != light.size) {
        return {};
    }
    const Corners k = cornersOf(map, p);
    Rgb sum{};
    float total = 0;
    float bestDifference = 2;
    Rgb best{};
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            const int x = std::clamp(k.x0 + dx, 0, light.size.width - 1);
            const int y = std::clamp(k.y0 + dy, 0, light.size.height - 1);
            const float w = (dx ? k.tx : 1 - k.tx) * (dy ? k.ty : 1 - k.ty);
            const float difference = std::abs(coverage.at(x, y) - here);
            const float like = std::exp(-guide.sharpness * difference);
            sum += light.at(x, y) * (w * like);
            total += w * like;
            if (difference < bestDifference) {
                bestDifference = difference;
                best = light.at(x, y);
            }
        }
    }
    // No coarse cell is like the pixel (it sits on a feature the coarse grid lost): the most alike neighbour,
    // not a blend across the edge.
    return total > guide.floor ? sum * (1 / total) : best;
}

Paint samplePaint(const Grid<Paint>& image, const GridMap& map, WorldPoint p) {
    if (image.size.cells() == 0) {
        return {};
    }
    const Corners k = cornersOf(map, p);
    Paint out;
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            const int x = k.x0 + dx, y = k.y0 + dy;
            if (x < 0 || y < 0 || x >= image.size.width || y >= image.size.height) {
                continue;
            }
            const float w = (dx ? k.tx : 1 - k.tx) * (dy ? k.ty : 1 - k.ty);
            const Paint& c = image.at(x, y);
            out.colour = {out.colour.r + c.colour.r * w, out.colour.g + c.colour.g * w,
                          out.colour.b + c.colour.b * w, out.colour.a + c.colour.a * w};
            out.bloom += c.bloom * w;
        }
    }
    return out;
}

float sampleField(const Grid<float>& image, const GridMap& map, WorldPoint p) {
    if (image.size.cells() == 0) {
        return 0;
    }
    const Corners k = cornersOf(map, p);
    float out = 0;
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            const int x = std::clamp(k.x0 + dx, 0, image.size.width - 1);
            const int y = std::clamp(k.y0 + dy, 0, image.size.height - 1);
            out += image.at(x, y) * ((dx ? k.tx : 1 - k.tx) * (dy ? k.ty : 1 - k.ty));
        }
    }
    return out;
}
} // namespace prkos::aether
