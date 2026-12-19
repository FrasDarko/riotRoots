// The fields of the OchreV1 look: the bedding of the rock and its compactness (visualField.hpp).
// Numbers follow DETERMINISM.md: doubles, jsm:: for anything transcendental, no hidden state.
#include "prkos/procgen/terrain/visualField.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::visual {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using Channels = VisualChannels;

/// The datum is sampled this often, units (half a metre), and runs this far past the ends of its curve, the
/// first and the last height held, units (the rock under a tall free end is bedded like its curve).
constexpr double datumStep = 12, datumReach = 40 * unitsPerMetre;
/// The datum is the curve smoothed twice by a moving average of +-this many samples (about +-4 m).
constexpr int smoothRadius = 8;
/// A point this far above the datum (units) still counts as below it, so the cap plates at the surface keep
/// the surface's layers.
constexpr double datumSlack = 12;
/// Layers are laid down to this depth below the datum, metres: more than any terrain is deep.
constexpr double bedDepthM = 400;
/// Thickness of a primary layer, metres; the wander of a boundary is this share of the thinner neighbour.
constexpr double layerMin = 2, layerMax = 6, wanderShare = 0.28, wanderWavelengthM = 20;
/// Half width of the change of hardness at a layer's top, metres: a full width of 0.15 to 0.4 m.
constexpr double bandMin = 0.075, bandMax = 0.2;

/// The curve as a function of x, sampled every datumStep from `x0`, with its ends held beyond itself.
std::vector<double> sampleCurve(const std::vector<Point>& curve, double x0, int n) {
    std::vector<double> y(static_cast<std::size_t>(n));
    std::size_t j = 0;
    for (int i = 0; i < n; i++) {
        const double x = x0 + i * datumStep;
        while (j + 1 < curve.size() && curve[j + 1].x <= x) {
            j++;
        }
        double value = curve.front().y;
        if (x >= curve.back().x) {
            value = curve.back().y;
        } else if (x > curve.front().x && j + 1 < curve.size()) {
            const Point &a = curve[j], &b = curve[j + 1];
            value = b.x > a.x ? a.y + (b.y - a.y) * ((x - a.x) / (b.x - a.x)) : b.y;
        }
        y[static_cast<std::size_t>(i)] = value;
    }
    return y;
}

/// A moving average of +-radius samples with the end values held.
std::vector<double> movingAverage(const std::vector<double>& v, int radius) {
    const int n = static_cast<int>(v.size());
    std::vector<double> out(v.size());
    for (int i = 0; i < n; i++) {
        double sum = 0;
        for (int k = -radius; k <= radius; k++) {
            sum += v[static_cast<std::size_t>(std::clamp(i + k, 0, n - 1))];
        }
        out[static_cast<std::size_t>(i)] = sum / (2 * radius + 1);
    }
    return out;
}

/// Index of the layer that contains depth t (the last k with top[k] <= t).
std::size_t layerAt(const std::vector<double>& top, double t) {
    const auto above = std::upper_bound(top.begin(), top.end(), t);
    return above == top.begin() ? 0 : static_cast<std::size_t>(above - top.begin()) - 1;
}
} // namespace

Bedding::Bedding(std::span<const std::vector<Point>> curves, std::span<const std::uint64_t> surfaceIds,
                 std::uint32_t seed) {
    surfaces_.reserve(curves.size());
    for (std::size_t c = 0; c < curves.size(); c++) {
        Surface surface;
        const std::vector<Point>& curve = curves[c];
        const std::uint64_t id = c < surfaceIds.size() && surfaceIds[c] != 0 ? surfaceIds[c] : c + 1;
        surface.seed = detailSeed(seed, id, 0, 0);
        if (curve.size() >= 2) {
            double left = curve.front().x, right = curve.front().x;
            for (const Point& p : curve) {
                left = std::min(left, p.x);
                right = std::max(right, p.x);
            }
            surface.x0 = std::floor((left - datumReach) / datumStep) * datumStep;
            surface.step = datumStep;
            const int n = static_cast<int>(std::ceil((right + datumReach - surface.x0) / datumStep)) + 1;
            surface.y =
                movingAverage(movingAverage(sampleCurve(curve, surface.x0, n), smoothRadius), smoothRadius);
            surface.s.assign(surface.y.size(), 0.0);
            for (std::size_t i = 1; i < surface.y.size(); i++) {
                surface.s[i] =
                    surface.s[i - 1] + jsm::hypot(datumStep, surface.y[i] - surface.y[i - 1]) / unitsPerMetre;
            }
        }
        // the layers: from the datum down, each its own thickness, hardness and softness of its top
        double depth = 0;
        for (std::uint32_t k = 0; depth < bedDepthM; k++) {
            surface.top.push_back(depth);
            surface.hard.push_back(U(surface.seed, static_cast<std::int32_t>(k), 0, Channels::layerHardness));
            surface.band.push_back(lerp(
                bandMin, bandMax, U(surface.seed, static_cast<std::int32_t>(k), 0, Channels::layerBand)));
            depth += lerp(layerMin, layerMax,
                          U(surface.seed, static_cast<std::int32_t>(k), 0, Channels::layerThickness));
        }
        surface.top.push_back(depth);
        surfaces_.push_back(std::move(surface));
    }
}

std::uint64_t Bedding::key() const {
    std::uint64_t state = 14695981039346656037ull;
    const auto add = [&state](const auto& value) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
        for (std::size_t k = 0; k < sizeof value; k++) {
            state = (state ^ bytes[k]) * 1099511628211ull;
        }
    };
    for (const Surface& surface : surfaces_) {
        add(surface.x0);
        add(surface.step);
        add(surface.seed);
        for (const std::vector<double>* values :
             {&surface.y, &surface.s, &surface.top, &surface.hard, &surface.band}) {
            add(values->size());
            for (const double v : *values) {
                add(v);
            }
        }
    }
    return state;
}

BedSample Bedding::at(double x, double y) const {
    BedSample sample;
    // the surface whose datum is nearest above the point; failing that the highest one that covers x
    int best = -1, highest = -1;
    double bestY = -INFINITY, highestY = INFINITY, bestFi = 0, highestFi = 0;
    for (std::size_t i = 0; i < surfaces_.size(); i++) {
        const Surface& surface = surfaces_[i];
        if (surface.y.size() < 2) {
            continue;
        }
        const double fi = (x - surface.x0) / surface.step;
        if (!(fi >= 0 && fi <= static_cast<double>(surface.y.size() - 1))) {
            continue;
        }
        const std::size_t j = std::min(static_cast<std::size_t>(fi), surface.y.size() - 2);
        const double u = fi - static_cast<double>(j);
        const double datum = surface.y[j] + (surface.y[j + 1] - surface.y[j]) * u;
        if (datum <= y + datumSlack && datum > bestY) {
            best = static_cast<int>(i);
            bestY = datum;
            bestFi = fi;
        }
        if (datum < highestY) {
            highest = static_cast<int>(i);
            highestY = datum;
            highestFi = fi;
        }
    }
    if (best < 0) {
        best = highest;
        bestY = highestY;
        bestFi = highestFi;
    }
    if (best < 0) {
        return sample; // no surface covers this x
    }
    const Surface& surface = surfaces_[static_cast<std::size_t>(best)];
    const std::size_t j = std::min(static_cast<std::size_t>(bestFi), surface.y.size() - 2);
    const double u = bestFi - static_cast<double>(j);
    sample.surface = best;
    sample.seed = surface.seed;
    sample.s = surface.s[j] + (surface.s[j + 1] - surface.s[j]) * u;
    sample.t = std::max(0.0, (y - bestY) / unitsPerMetre);
    sample.slopeDeg = jsm::atan((surface.y[j + 1] - surface.y[j]) / surface.step) * 180 / jsm::PI;

    // the layer: the boundaries wander along the surface, each by at most a share of its thinner neighbour,
    // so that no two cross; the layer of the undisturbed depth is at most one off
    const auto boundary = [&](std::size_t k) {
        if (k == 0) {
            return 0.0;
        }
        if (k >= surface.top.size()) {
            return surface.top.back() + 1;
        }
        const double thin = std::min(surface.top[k] - surface.top[k - 1],
                                     k + 1 < surface.top.size() ? surface.top[k + 1] - surface.top[k]
                                                                : surface.top[k] - surface.top[k - 1]);
        const double wander = wanderShare * thin *
                              (2 * N(surface.seed, sample.s / wanderWavelengthM,
                                     static_cast<double>(k) * 1.37, Channels::layerWander) -
                               1);
        return surface.top[k] + wander;
    };
    std::size_t k = layerAt(surface.top, sample.t);
    if (k > 0 && sample.t < boundary(k)) {
        k--;
    } else if (k + 1 < surface.top.size() && sample.t >= boundary(k + 1)) {
        k++;
    }
    k = std::min(k, surface.hard.size() - 1);
    const double top = boundary(k), bottom = boundary(k + 1);
    sample.layer = static_cast<int>(k);
    sample.layerTop = top;
    sample.layerThickness = bottom - top;
    // hardness: the layer's own, blended into the neighbour across the change at the top and at the bottom
    double hard = surface.hard[k];
    if (k > 0) {
        hard = lerp(surface.hard[k - 1], hard, smoothstep(-surface.band[k], surface.band[k], sample.t - top));
    }
    if (k + 1 < surface.hard.size()) {
        hard = lerp(hard, surface.hard[k + 1],
                    smoothstep(-surface.band[k + 1], surface.band[k + 1], sample.t - bottom));
    }
    sample.bedHardness = hard;
    sample.boundaryDistance = std::abs(sample.t - bottom);
    if (k > 0) {
        sample.boundaryDistance = std::min(sample.boundaryDistance, std::abs(sample.t - top));
    }
    return sample;
}

double hardAt(std::uint32_t seed, double bedHardness, double xm, double ym) {
    return clamp(0.65 * bedHardness + 0.35 * N(seed, xm / 6, ym / 6, Channels::hardness), 0, 1);
}

Compactness compactnessAt(const VisualParamsV2& params, std::uint32_t seed, double xm, double ym,
                          double bedHardness) {
    Compactness out;
    const double size = params.zoneM;
    out.zone = 0.72 * N(seed, xm / size, ym / size, Channels::zoneLarge) +
               0.28 * N(seed, xm / (0.444444 * size), ym / (0.444444 * size), Channels::zoneSmall);
    out.hard = hardAt(seed, bedHardness, xm, ym);
    const double raw = out.zone + 0.18 * (out.hard - 0.5);
    out.C = clamp(params.compactness + params.variation * (raw - 0.5) * 2, 0, 1);
    return out;
}

Zone zoneOf(double compactness) {
    // the limits that give 35, 30, 25 and 10 per cent at the default parameters (see visualTests)
    constexpr double wholeFrom = 0.75, weakFrom = 0.55, mediumFrom = 0.34;
    return compactness >= wholeFrom    ? Zone::AlmostWhole
           : compactness >= weakFrom   ? Zone::Weak
           : compactness >= mediumFrom ? Zone::Medium
                                       : Zone::Eroded;
}
} // namespace prkos::terrain::visual
