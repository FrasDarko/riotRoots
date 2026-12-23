// Walk plates. Trace each crack once across the unfolded lip. A bedding plane can arrest it, turn
// it along the grain, or pass a narrower, deflected crack on to the next bed.
#include "plateDetail.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint::sediment {
namespace {
using core::lerp;
using core::Mulberry32;
using core::smoothstep;
using visual::N;
constexpr double stripWidth = 8;
constexpr double crackReach = 5; // Includes both bevels and the gentle tilt of the adjacent faces.

// The upper envelope follows the actual front rim, including changes of slope within a plate.
// The typical thickness sets the scale of the beds. Let the underside cut across them at thin ends.
double traceLip(Plate& plate, const Ring& ring, double width) {
    const int steps = std::max(1, static_cast<int>(std::ceil(width)));
    plate.lip.assign(steps + 1, 1e30);
    std::vector<double> bottom(steps + 1, -1e30);
    for (size_t j = ring.size() - 2, i = 0; i < ring.size(); j = i, i += 2) {
        const double a = ring[j] - plate.left, b = ring[i] - plate.left;
        if (std::abs(a - b) < 1e-6) {
            continue;
        }
        for (int k = static_cast<int>(std::ceil(std::min(a, b))); k <= std::max(a, b); ++k) {
            const double y = lerp(ring[j + 1], ring[i + 1], (k - a) / (b - a));
            plate.lip[k] = std::min(plate.lip[k], y);
            bottom[k] = std::max(bottom[k], y);
        }
    }
    double thickness = 0;
    for (int k = 0; k <= steps; ++k) {
        if (plate.lip[k] == 1e30) {
            plate.lip[k] = k ? plate.lip[k - 1] : ring[1];
        }
        thickness += std::max(0.0, bottom[k] - plate.lip[k]);
    }
    // At a slanting broken end the upper envelope follows the cut down the end of the stone.
    // Limit the slope so the beds extend through that cut.
    const double slope = plate.lower ? 0.56 : 0.83;
    for (int k = 1; k <= steps; ++k) {
        plate.lip[k] = std::min(plate.lip[k], plate.lip[k - 1] + slope);
    }
    for (int k = steps; k > 0; --k) {
        plate.lip[k - 1] = std::min(plate.lip[k - 1], plate.lip[k] + slope);
    }
    // Older layers follow the broad slope under the ledge. Blur relative heights so a piece
    // moved within the level keeps the same profile when blur1D reads single precision.
    plate.offset.resize(plate.lip.size());
    for (int k = 0; k <= steps; ++k) {
        plate.offset[k] = plate.lip[k] - ring[1];
    }
    core::blur1D(plate.offset, plate.lower ? 12 : 6);
    for (int k = 0; k <= steps; ++k) {
        plate.offset[k] = std::clamp(plate.offset[k] + ring[1] - plate.lip[k], -2.6, 2.6);
    }
    return std::max(3.0, thickness / steps);
}

int strip(const Plate& plate, double x) {
    return std::clamp(static_cast<int>(x / stripWidth), 0, static_cast<int>(plate.strips.size()) - 1);
}

// Widths are half widths. A tapered run of facets can also represent a flake splitting off a corner.
void fracture(Plate& plate, Mulberry32& rnd, Point a, Point b, double wa, double wb) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double length = std::sqrt(dx * dx + dy * dy);
    const int steps = 2 + static_cast<int>(length / 4.0);
    Point p = a;
    double w = wa;
    for (int i = 1; i <= steps; ++i) {
        const double t = i == steps ? 1 : (i + 0.6 * (rnd() - 0.5)) / steps;
        const double jag = i == steps ? 0 : (rnd() - 0.5) * 0.57 / steps;
        const Point q{a.x + t * dx - jag * dy, a.y + t * dy + jag * dx};
        const double r = lerp(wa, wb, t) * (i == steps ? 1 : 0.46 + 0.9 * rnd());
        const double du = q.x - p.x, dv = q.y - p.y, d2 = du * du + dv * dv;
        if (d2 > 1e-8) {
            const int last = strip(plate, std::max(p.x, q.x) + crackReach);
            for (int k = strip(plate, std::min(p.x, q.x) - crackReach); k <= last; ++k) {
                plate.strips[k].push_back({p.x, p.y, du, dv, 1 / d2, w, r});
            }
        }
        p = q;
        w = r;
    }
}

// Work out from the lip, so both faces share even a broken-out mouth. A fork starts at a real
// vertex. Changing the odds below the lip leaves the drawing on top alone.
void splitTop(Plate& plate, Mulberry32& rnd, double depth, double x, double width, double lean) {
    const double run = depth * (0.17 + 1.28 * rnd());
    const double bend = run * (0.23 + 0.38 * rnd());
    const Point joint{x + bend * lean, -bend};
    const double w = width * (0.31 + 0.66 * rnd());
    fracture(plate, rnd, {x, 0}, joint, width, w);
    const double turn = lean + 1.75 * (rnd() - 0.5);
    const Point tip{joint.x + (run - bend) * turn, -run};
    fracture(plate, rnd, joint, tip, w, run < depth ? 0 : 0.65 * w);
    if (rnd() < 0.48) {
        const double reach = 4 + 22 * rnd();
        const double sign = turn > 0 ? -1 : 1;
        const Point fork{joint.x + sign * reach, std::min(0.0, joint.y - reach * (1.74 * rnd() - 0.45))};
        fracture(plate, rnd, joint, fork, w * 0.78, 0);
    }
}

void splitBeds(Plate& plate, Mulberry32& rnd, size_t first, double x, double width, double lean,
               double through) {
    Point p{x, first == 0 ? 0 : plate.beds[first - 1]};
    for (size_t bed = first; bed < plate.beds.size(); ++bed) {
        const bool last = bed + 1 == plate.beds.size();
        const double v = plate.beds[bed] * (last ? 1.28 : 1);
        const Point joint{p.x + lean * (v - p.y), v};
        const double w = width * (0.38 + 0.50 * rnd());
        fracture(plate, rnd, p, joint, first > 0 && bed == first ? 0.42 * width : width, w);
        if (last || rnd() >= through) {
            if (!last && rnd() < 0.65) {
                const double slip = (lean < 0 ? -1 : 1) * (3 + 11 * rnd());
                fracture(plate, rnd, joint, {joint.x + slip, v}, 1.1 * w, 0);
            }
            return;
        }
        p = joint;
        lean = 0.66 * lean + 0.94 * (rnd() - 0.5);
        width = w;
    }
}

// Take the union before making a bevel. Otherwise a fork acquires several dark outlines.
struct Cut {
    double distance = crackReach, radius{}, du{}, dv{};
};
Cut nearestCut(const Plate& plate, double u, double v) {
    Cut cut;
    for (const Fracture& f : plate.strips[strip(plate, u)]) {
        const double px = u - f.x, py = v - f.v;
        const double along = std::clamp((px * f.dx + py * f.dv) * f.inverseLengthSquared, 0.0, 1.0);
        const double dx = px - along * f.dx, dy = py - along * f.dv;
        const double d2 = dx * dx + dy * dy;
        if (d2 > crackReach * crackReach) {
            continue;
        }
        const double w = lerp(f.startWidth, f.endWidth, along);
        const double dist = std::sqrt(d2);
        if (dist - w < cut.distance - cut.radius) {
            const double length = std::max(0.001, dist);
            cut = {dist, w, dx / length, dy / length};
        }
    }
    return cut;
}
} // namespace

Plate preparePlate(const scene::Prism& prism, const scene::Scene& scene, const PlateDetail& settings) {
    const Ring& ring = prism.front.front();
    const auto box = core::ringBBox(ring);
    const double width = box[2] - box[0];
    Plate plate;
    plate.left = box[0];
    plate.strength = settings.strength;
    plate.lower = prism.kind == scene::KIND.CAP_LOW;
    // Key by the lip's position in the level, independent of tile, draw order and piece origin.
    const auto& origin = scene.visual.originM;
    plate.seed = core::ihash(std::round(origin[0] * visual::unitsPerMetre + ring[0]),
                             std::round(origin[1] * visual::unitsPerMetre + ring[1]),
                             scene.noiseSeed ^ visual::mix32(settings.seed));
    plate.strips.resize(1 + static_cast<size_t>(width / stripWidth));
    const double height = traceLip(plate, ring, width);
    const int layers =
        std::clamp(static_cast<int>(height / 3.2), 1, std::max(1, settings.layers - plate.lower));
    Mulberry32 rnd(plate.seed);
    double total = 0;
    for (int layer = 0; layer < layers; ++layer) {
        total += (layer == 0 ? 1.65 : 0.54) + rnd();
        plate.beds.push_back(total);
    }
    for (double& v : plate.beds) {
        v *= height / total;
    }

    // Each bed also has its own joints, out of register with those above it.
    for (int layer = 0; layer < layers; ++layer) {
        const double spacing = settings.spacing * (layer == 0 ? 1 : 1.48);
        const auto seed = visual::mix32(plate.seed + static_cast<std::uint32_t>(layer));
        Mulberry32 positions(seed);
        double x = spacing * (0.24 + 0.55 * positions());
        for (unsigned i = 1; x < width - 4; ++i) {
            Mulberry32 joint(visual::mix32(seed ^ i));
            const double direction = joint() < 0.67 ? -1 : 1;
            const double lean = direction * (0.09 + joint());
            const double w = (0.29 + 0.72 * joint()) * (layer == 0 ? 1 : 0.59);
            if (layer == 0) {
                splitTop(plate, joint, prism.depth, x, w, -0.86 * lean);
            }
            splitBeds(plate, joint, layer, x, w, lean, settings.breakthrough);
            x += spacing * (0.36 + 1.28 * positions());
        }
    }
    return plate;
}

Sample sample(const Plate& plate, double x, double y, double depth, bool top, double scale,
              const Projection& projection) {
    const double strength = plate.strength * smoothstep(0.10, 0.60, scale);
    if (strength == 0) {
        return {};
    }
    const auto seed = plate.seed;
    const double pixel = 1 / scale;
    const double u = x - plate.left;
    const double a = std::clamp(u, 0.0, static_cast<double>(plate.lip.size() - 1));
    const auto i = std::min(static_cast<size_t>(a), plate.lip.size() - 2);
    const double lipSlope = plate.lip[i + 1] - plate.lip[i];
    const double t = top ? -depth : std::max(0.0, y - (plate.lip[i] + lipSlope * (a - i)));
    // Warp the bedding and the cracks in the same coordinates. Keep the lip fixed.
    double v = t;
    if (!top) {
        const double warp =
            4.3 * (N(seed, u / 31, t / 12, 1) - 0.5) + 1.35 * (N(seed, u / 10, t / 8, 2) - 0.5);
        const double offset = lerp(plate.offset[i], plate.offset[i + 1], a - i);
        v += smoothstep(0, 9, t) * std::clamp(warp - offset, -3.2, 3.2);
    }
    const double fine = smoothstep(0.65, 2.8, scale);
    const double grain = N(seed, u / (top ? 4.2 : 6.4), v / (top ? 4.3 : 0.75), 3);
    const double wash = N(seed, u / 23, v / (top ? 13 : 3.7), 4);
    const double speck = fine > 0 ? N(seed, u / 0.62, v / (top ? 0.93 : 0.42), 5) - 0.5 : 0;
    Sample s;
    const double flake = N(seed, (u + 0.3 * v) / 8, (v + 0.11 * u) / (top ? 5 : 1.25), 7);
    const double worn =
        smoothstep(0.58, 0.66, 0.60 * flake + 0.27 * wash + 0.13 * grain + 0.10 * fine * speck);
    s.value = 1 + 0.20 * (wash - 0.5) + 0.125 * (grain - 0.5) + 0.10 * fine * speck;
    s.mineral = (plate.lower ? 0.32 : 0.02) + 0.14 * smoothstep(0.5, 0.85, wash) + 0.26 * worn;
    s.du = 0.055 * (flake - 0.5);
    s.dv = 0.09 * (wash - 0.5) - 0.085 * worn;
    // A few grains break out of the worn patches. The smoother crown keeps its broad light.
    const double pits = fine * smoothstep(0.71, 0.81, 0.65 * grain + 0.22 * flake + 0.34 * speck);
    s.value -= 0.21 * pits;
    s.mineral += 0.26 * pits;
    if (!top) {
        // The soft bed under a hard one wears back. Leave a dark undercut and a lit shelf below it.
        size_t layer = 0;
        for (size_t k = 0; k + 1 < plate.beds.size(); ++k) {
            const double d = v - plate.beds[k];
            layer += d > 0;
            if (std::abs(d) > 3.5) {
                continue;
            }
            const double open = 0.22 + 0.78 * smoothstep(0.15, 0.75, N(seed, u / 21, k, 6));
            const double split = smoothstep(0.45, 0.78, flake) * open;
            const double width = 0.12 + 0.40 * open + 0.2 * (grain - 0.5) + 0.55 * split;
            const double groove = 1 - smoothstep(0, width + 0.35 * pixel, std::abs(d));
            const double shelf = 1 - smoothstep(0, 0.8 + open + 0.63 * split, std::abs(d - 0.25));
            const double lip = smoothstep(0, width, d) * (1 - smoothstep(width, width + 0.64, d));
            s.value *= 1 - open * (0.65 * groove + 0.21 * shelf) * std::min(1.0, 1.2 * scale);
            s.value += 0.27 * open * lip;
            s.dv += (d < 0 ? -0.92 : 1.08) * shelf * open;
            s.mineral += 0.18 * shelf;
        }
        const double streak = fine > 0 ? N(seed, u / 15, (v + 0.36 * (grain - 0.5)) / 0.68, 8) : 0.5;
        const double lines = smoothstep(0.60, 0.78, streak) - smoothstep(0.60, 0.78, 1 - streak);
        s.mineral += (layer % 2 ? 0.25 : 0.04) + 0.055 * layer + 0.12 * lines * fine;
        s.value += (layer % 2 ? -0.05 : 0.03) - 0.13 * lines * fine;
        s.dv += 0.16 * (grain - 0.5);
    }

    const auto [dist, radius, du, dv] = nearestCut(plate, u, v);
    double chipped = 0;
    if (radius > 0) {
        const double w = radius * (0.42 + 0.62 * grain + 0.24 * fine * speck);
        // A pixel covers more stone across a receding surface. Project the distance gradient
        // onto the screen so an oblique hairline fades smoothly even at a shallow viewing angle.
        const double gy =
            top ? (dv + du * projection.px) / std::max(0.12, projection.py + projection.px * lipSlope) : dv;
        const double gx = du - lipSlope * gy;
        const double footprint = std::clamp(pixel * std::sqrt(gx * gx + gy * gy), 0.12, 3.2);
        const double feather = 0.76 * footprint;
        const double core = std::min(std::clamp((w + feather - dist) / (2 * feather), 0.0, 1.0), w / feather);
        const double breadth = w + (0.30 + 1.65 * radius) * (0.44 + flake + 0.2 * du);
        const double rim =
            (1 - smoothstep(w * 0.5, std::min(4.6, breadth), dist)) * std::min(1.0, 4 * w / footprint);
        const double bevel = 1.9 * rim * (1 - core);
        chipped = rim * std::min(1.0, 2.6 * radius);
        s.du += bevel * du;
        s.dv += bevel * dv;
        const double plane = (1 - smoothstep(0, 4.9, dist)) * std::min(1.0, 2.8 * radius);
        s.value += 0.16 * du * plane;
        s.value *= (1 - 0.86 * core) * (1 - 0.14 * rim);
        s.value += 0.095 * bevel;
        s.mineral += 0.50 * core + 0.20 * rim;
    }

    // Chips bite into both sides of the rim, locally exposing a flat, light-catching facet.
    const double edge = (top ? -0.55 : 1) * t;
    if (edge < 5) {
        const double wear = N(seed, u / 6, 0, 9);
        const double bite = 0.28 + 1.5 * wear * wear + 0.53 * (grain - 0.5) + 2.2 * chipped;
        const double facet = 1 - smoothstep(bite - 0.22 * pixel, bite + 0.22 * pixel, edge);
        s.dv += (top ? -0.55 : 0.37) * facet;
        s.value *= 1 + 0.18 * facet;
        s.mineral -= 0.13 * facet;
    }
    if (!top) {
        s.du -= s.dv * lipSlope;
    }
    s.du *= strength;
    s.dv *= strength;
    s.mineral = strength * std::clamp(s.mineral, 0.0, 1.0);
    s.value = lerp(1, s.value, strength);
    return s;
}
} // namespace prkos::terrain::paint::sediment
