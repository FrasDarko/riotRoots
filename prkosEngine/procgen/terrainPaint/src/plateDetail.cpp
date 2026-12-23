// Walk plates. Trace each crack once across the unfolded lip. A bedding plane can arrest it, turn
// it along the grain, or pass a narrower, deflected crack on to the next bed.
#include "plateDetail.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <array>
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
void fracture(Plate& plate, Mulberry32& rnd, Point a, Point b, double wa, double wb, size_t bed = 0) {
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
                plate.strips[k].push_back({p.x, p.y, du, dv, 1 / d2, w, r, bed});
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
    if (!plate.lower && rnd() < 0.48) {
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
        fracture(plate, rnd, p, joint, first > 0 && bed == first ? 0.42 * width : width, w, bed);
        if (last || rnd() >= through) {
            if (!last && rnd() < 0.65) {
                const double slip = (lean < 0 ? -1 : 1) * (3 + 11 * rnd());
                fracture(plate, rnd, joint, {joint.x + slip, v}, 1.1 * w, 0, bed);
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
    size_t bed{};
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
            cut = {dist, w, dx / length, dy / length, f.bed};
        }
    }
    return cut;
}

// Coverage of a groove across a pixel. A narrow joint retains its dark centre at close range
// and fades in proportion to its width once it is smaller than a pixel.
double coverage(double distance, double radius, double feather) {
    return std::min(std::clamp((radius + feather - distance) / (2 * feather), 0.0, 1.0), radius / feather);
}

// Project a groove's distance gradient onto the screen. A pixel covers more stone across
// a receding surface, especially for a crack running parallel to the lip.
struct Footprint {
    double pixel, slope;
    double px, py; // Depth projected relative to the sloping lip. On the front use (0, 1).

    double across(double du, double dv) const {
        const double gy = (dv + du * px) / py;
        const double gx = du - slope * gy;
        return pixel * std::sqrt(gx * gx + gy * gy);
    }
};

struct Border {
    double distance, du, dv;
};
constexpr double borderReach = 0.21; // In cells.
constexpr double frontCellHeight = 2.85;

// The building material's warped Voronoi crackle on a 2D sheet. Turn the lattice off
// axis and stretch it in the grain direction on the face. Both sides meet at v = 0.
Border borderAt(std::uint32_t seed, double u, double v, double height) {
    constexpr double pitch = 5.2;
    const double x = u / pitch, y = v / height;
    const double qx = 0.96 * x + 0.28 * y + 0.33 * (N(seed, x, y, 19) - 0.5) +
                      0.061 * (N(seed, x * 4.3, y * 4.1, 23) - 0.5);
    const double qy = 0.96 * y - 0.28 * x + 0.33 * (N(seed, x, y, 20) - 0.5) +
                      0.072 * (N(seed, x * 4.3, y * 4.1, 24) - 0.5);
    const int left = visual::latticeIndex(qx - 0.5) - 1, above = visual::latticeIndex(qy - 0.5) - 1;
    std::array<Point, 16> points;
    Point nearest;
    double least = 4;
    for (int n = 0; n < 16; ++n) {
        const int i = left + n % 4, j = above + n / 4;
        const auto h = core::ihash(i, j, seed);
        const double a = i + 0.15 + 0.70 * (h & 1023u) / 1023 - qx;
        const double b = j + 0.15 + 0.70 * ((h >> 10) & 1023u) / 1023 - qy;
        points[n] = {a, b};
        if (a * a + b * b < least) {
            least = a * a + b * b;
            nearest = points[n];
        }
    }
    // The bisector is halfway between sites. The nearest site is at most 0.85 sqrt(2)
    // away and omitted sites are at least 1.65 away, enough for a reach of 0.21 cells.
    double best = borderReach;
    Point away;
    for (const Point p : points) {
        const double a = nearest.x - p.x, b = nearest.y - p.y;
        const double d2 = a * a + b * b;
        const double gap = 0.5 * (p.x * p.x + p.y * p.y - least);
        if (gap * gap < best * best * d2) {
            const double length = std::sqrt(d2);
            best = gap / length;
            away = {(0.96 * a - 0.28 * b) / (length * pitch), (0.28 * a + 0.96 * b) / (length * height)};
        }
    }
    const double g = std::sqrt(away.x * away.x + away.y * away.y);
    return g > 0 ? Border{best / g, away.x / g, away.y / g} : Border{pitch, 0, 0};
}

// The plate and wall use the same chipped, bevelled hairline. Each surface supplies its
// own density and directions, leaving the nearby open joint in control of its own rim.
void hairlines(Sample& s, std::uint32_t seed, double u, double v, double cellHeight,
               const Footprint& view, double strength, double patch, double clearance, double speck) {
    if (patch == 0) {
        return;
    }
    const auto [distance, du, dv] = borderAt(seed, u, v, cellHeight);
    // Keep even the filtered rim inside the search radius on the narrower front cells.
    constexpr double reach = borderReach * frontCellHeight;
    if (distance >= reach) {
        return;
    }
    const double over = std::max(0.035, view.across(du, dv));
    const double amount = strength * patch * smoothstep(0, 0.19, clearance) *
                          (1 - smoothstep(0.65, 1.4, over)) * (1 - smoothstep(0.47, reach, distance));
    // Let occasional flecks of the darker stone break the edge of a hairline.
    const double chip = smoothstep(0.48, 0.81, N(seed, u / 1.45, v / 1.2, 25) + 0.32 * speck);
    const double width = 0.035 + 0.05 * patch + 0.053 * chip + 0.06 * speck;
    const double core = coverage(distance, width, 0.62 * over);
    const double tint = chip * coverage(distance, width + 0.30 * chip, 0.62 * over);
    // Average the slope of a shallow groove across the pixel, as on the building skin.
    const auto groove = [width](double d) { return 1 - smoothstep(0, 2.6 * width, std::abs(d)); };
    const double bevel =
        amount * width * (groove(distance - 0.5 * over) - groove(distance + 0.5 * over)) / over;
    s.du += bevel * du;
    s.dv += bevel * dv;
    s.value *= 1 - amount * (0.57 * core + 0.14 * tint);
    s.value += 0.10 * bevel;
    s.mineral += amount * (0.27 * core + 0.23 * tint);
}

void microcracks(Sample& s, const Plate& plate, double u, double v, size_t layer, double seamGap,
                 const Cut& joint, double cutGap, const Footprint& view, double speck) {
    const double strength = plate.microcracks * (plate.lower ? 0.64 : 1) *
                            (1 - smoothstep(0.45, 1.2, view.pixel));
    if (strength == 0 || seamGap <= 0 || cutGap <= 0) {
        return;
    }
    // Clusters grow from existing breaks. A new bed gets its own network.
    const auto seed = plate.seed ^ visual::mix32(907u + static_cast<std::uint32_t>(layer));
    const double stress = joint.bed == layer ? 1 - smoothstep(0.4, crackReach, joint.distance) : 0;
    const double zone = 0.67 * N(seed, u / 13, v / 10, 21) + 0.33 * N(seed, u / 4, v / 3.6, 22) +
                        0.33 * stress + 0.09 * (1 - smoothstep(0, 3, seamGap));
    const double patch = smoothstep(0.55, 0.82, zone);
    hairlines(s, seed, u, v, v < 0 ? 5.8 : frontCellHeight, view, strength, patch,
              std::min(seamGap, cutGap), speck);
}

// Keep the same fracture profile on the caps and on the original rock at ground level.
double shadeCut(Sample& s, const Cut& cut, double w, double flake, const Footprint& view) {
    const auto& [dist, radius, du, dv, bed] = cut;
    if (radius == 0) {
        return 0;
    }
    const double footprint = std::clamp(view.across(du, dv), 0.12, 3.2);
    const double feather = 0.76 * footprint;
    const double core = coverage(dist, w, feather);
    const double breadth = w + (0.30 + 1.65 * radius) * (0.44 + flake + 0.2 * du);
    const double rim =
        (1 - smoothstep(w * 0.5, std::min(4.6, breadth), dist)) * std::min(1.0, 4 * w / footprint);
    const double bevel = 1.9 * rim * (1 - core);
    s.du += bevel * du;
    s.dv += bevel * dv;
    const double plane = (1 - smoothstep(0, 4.9, dist)) * std::min(1.0, 2.8 * radius);
    s.value += 0.16 * du * plane;
    s.value *= (1 - 0.86 * core) * (1 - 0.14 * rim);
    s.value += 0.095 * bevel;
    s.mineral += 0.50 * core + 0.20 * rim;
    return rim * std::min(1.0, 2.6 * radius);
}

// Pigment travels along a bedding plane or a fracture. The distance into the stone limits
// the spread. A broken contour and a few darker grains keep the patches distinct in close-up.
double stain(double distance, double spread, double grain, double speck, double pixel) {
    const double limit = 0.08 + 0.30 * std::min(1.0, pixel);
    const double field = spread - distance + 0.94 * (grain - 0.5) + 0.95 * speck;
    const double patch = smoothstep(-limit, limit, field);
    const double flecks = smoothstep(0.42, 0.42 + limit, 0.36 * field + 0.53 * grain + 0.70 * speck);
    return 0.42 * patch + 0.58 * flecks;
}

} // namespace

Sample wallCracks(const visual::BedSample& bed, double pixelM, double strength, double jointM,
                  double hardness) {
    const double pixel = pixelM * visual::unitsPerMetre;
    const double gap = std::abs(jointM) * visual::unitsPerMetre;
    strength *= (1 - smoothstep(0.55, 1.45, pixel)) * smoothstep(0.48, 1.6, gap);
    if (strength <= 0) {
        return {};
    }
    // A network stays within its own bed. Short, stretched cells turn with the grain.
    const auto seed = bed.seed ^ visual::mix32(1103u + static_cast<std::uint32_t>(bed.layer));
    const double u = bed.s * visual::unitsPerMetre, v = bed.t * visual::unitsPerMetre;
    const double stress = 1 - smoothstep(1.0, 10.0, gap);
    const double zone = 0.66 * N(seed, u / 24, v / 15, 21) + 0.34 * N(seed, u / 7, v / 5.4, 22) +
                        0.16 * stress + 0.17 * (0.50 - hardness);
    const double patch = smoothstep(0.56, 0.80, zone);
    if (patch == 0) {
        return {};
    }
    const double speck = (N(seed, u / 0.66, v / 0.53, 5) - 0.5) * (1 - smoothstep(0.35, 0.95, pixel));
    const double slope = bed.slopeDeg * (jsm::PI / 180);
    Sample s;
    hairlines(s, seed, u, v, 3.65, {pixel, slope, 0, 1}, strength, patch, gap, speck);
    s.du -= slope * s.dv;
    return s;
}

Plate preparePlate(const scene::Prism& prism, const scene::Scene& scene, const PlateDetail& settings) {
    const Ring& ring = prism.front.front();
    const auto box = core::ringBBox(ring);
    const double width = box[2] - box[0];
    Plate plate;
    plate.left = box[0];
    plate.strength = settings.strength;
    plate.cracksOnly = prism.kind == scene::KIND.TALUS;
    plate.microcracks = plate.cracksOnly ? settings.groundMicrocracks : settings.microcracks;
    plate.lower = prism.kind == scene::KIND.CAP_LOW;
    // Key by the lip's position in the level, independent of tile, draw order and piece origin.
    const auto& origin = scene.visual.originM;
    plate.seed = core::ihash(std::round(origin[0] * visual::unitsPerMetre + ring[0]),
                             std::round(origin[1] * visual::unitsPerMetre + ring[1]),
                             scene.noiseSeed ^ visual::mix32(settings.seed));
    plate.strips.resize(1 + static_cast<size_t>(width / stripWidth));
    const double height = traceLip(plate, ring, width);
    // The recessed course shows much less of its face. Give it broader beds and leave a
    // clear shoulder beside each real joint so small fractures don't split off slivers.
    const double bedHeight = plate.lower ? 7.5 : 3.2;
    const int maxLayers = plate.cracksOnly ? 1 : std::max(1, settings.layers - plate.lower);
    const int layers = std::clamp(static_cast<int>(height / bedHeight), 1, maxLayers);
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
        const double spacing = settings.spacing * (layer == 0 ? 1 : 1.48) * (plate.lower ? 1.8 : 1);
        const double margin = plate.lower ? 12 : 4;
        const auto seed = visual::mix32(plate.seed + static_cast<std::uint32_t>(layer));
        Mulberry32 positions(seed);
        const double first = spacing * (0.24 + 0.55 * positions());
        double x = plate.lower ? std::max(margin, first) : first;
        for (unsigned i = 1; x < width - margin; ++i) {
            Mulberry32 joint(visual::mix32(seed ^ i));
            const double direction = joint() < 0.67 ? -1 : 1;
            const double lean = direction * (0.09 + joint()) * (plate.lower ? 0.48 : 1);
            const double w = (0.29 + 0.72 * joint()) * (layer == 0 ? 1 : 0.59) * (plate.lower ? 0.66 : 1);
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
              const Projection& projection, Edge edge) {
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
    const double belowLip = y - (plate.lip[i] + lipSlope * (a - i));
    const double t = top ? -depth : std::max(0.0, belowLip);
    // Warp the bedding and the cracks in the same coordinates. Keep the lip fixed.
    double v = t;
    if (!top) {
        const double warp =
            4.3 * (N(seed, u / 31, t / 12, 1) - 0.5) + 1.35 * (N(seed, u / 10, t / 8, 2) - 0.5);
        const double offset = lerp(plate.offset[i], plate.offset[i + 1], a - i);
        const double ripple = plate.lower ? 0.42 * warp : warp;
        v += smoothstep(0, 9, t) * std::clamp(ripple - offset, -3.2, 3.2);
    }
    const double fine = smoothstep(0.65, 2.8, scale);
    const double grain = N(seed, u / (top ? 4.2 : 6.4), v / (top ? 4.3 : 0.75), 3);
    const double speck = fine > 0 ? N(seed, u / 0.62, v / (top ? 0.93 : 0.42), 5) - 0.5 : 0;
    Sample s;
    const double flake = N(seed, (u + 0.3 * v) / 8, (v + 0.11 * u) / (top ? 5 : 1.25), 7);
    const Cut jointHit = nearestCut(plate, u, v);
    const auto& [dist, radius, du, dv, jointBed] = jointHit;
    const double w = radius * (0.42 + 0.62 * grain + 0.24 * fine * speck);
    const double cutGap = dist - w;
    const Footprint view{pixel, lipSlope, top ? projection.px : 0,
                         top ? std::max(0.12, projection.py + projection.px * lipSlope) : 1};
    // The depth planes of adjoining sheared quads differ slightly. Measure fine detail
    // from the continuous lip so that a hairline does not jump at a quad boundary.
    const double shift = top ? belowLip / view.py : 0;
    if (plate.cracksOnly) {
        // Leave the original surface untouched outside the joint and its bevel.
        if (plate.microcracks > 0) {
            microcracks(s, plate, u + view.px * shift, v + shift, 0, crackReach, jointHit, cutGap, view,
                        speck * fine);
        }
        shadeCut(s, jointHit, w, flake, view);
        s.du = (s.du - (top ? 0 : s.dv * lipSlope)) * strength;
        s.dv *= strength;
        s.value = lerp(1, s.value, strength);
        s.mineral *= strength;
        return s;
    }
    const double wash = N(seed, u / 23, v / (top ? 13 : 3.7), 4);
    const double wearAtEdge =
        smoothstep(0.58, 0.66, 0.60 * flake + 0.27 * wash + 0.13 * grain + 0.10 * fine * speck);
    s.value = 1 + 0.11 * (wash - 0.5) + 0.10 * (grain - 0.5) + 0.12 * fine * speck;
    s.mineral = plate.lower ? 0.41 : 0.04;
    s.du = 0.055 * (flake - 0.5);
    s.dv = 0.05 * (wash - 0.5);
    double occlusion = 0;
    double bedGap = std::min(std::abs(t), edge.distance) - 0.8;
    double seamGap = 5;
    double bank = edge.distance < std::abs(t) ? -1 : 0;
    size_t layer = 0;
    if (!top) {
        // A seam has three planes: the underside of the overhang, a recessed joint, and the
        // narrow shelf catching light below it. Only the pixel footprint softens their edges.
        const double feather = 0.55 * pixel * std::sqrt(1 + lipSlope * lipSlope);
        for (size_t k = 0; k + 1 < plate.beds.size(); ++k) {
            const double depthInBed = v - plate.beds[k];
            if (std::abs(depthInBed) > 5) {
                layer += depthInBed > 0;
                continue;
            }
            const double open = smoothstep(0.15, 0.75, N(seed, u / 21, k, 6));
            const double split = smoothstep(0.45, 0.78, flake) * open;
            const double wear = N(seed, u / 3.5, k, 10);
            const double d = depthInBed + 0.31 * (wear - 0.5) + 0.16 * split;
            layer += d > 0;
            const double width = 0.10 + 0.18 * open + 0.10 * (grain - 0.5) + 0.28 * split;
            const double groove = coverage(std::abs(d), width, feather);
            const double bevel = 0.12 + 0.21 * open + 0.32 * split;
            const double gap = std::abs(d) - width - (d < 0 ? 2 : 1.4) * bevel;
            seamGap = std::min(seamGap, gap);
            if (gap < bedGap) {
                bedGap = gap;
                bank = 2 * k + (d < 0 ? 1 : 2);
            }
            const double overhang = coverage(std::abs(d + width + bevel), bevel, feather);
            const double exposed = 0.25 + 0.75 * smoothstep(0.24, 0.68, 0.65 * wear + 0.35 * grain);
            const double shelf = exposed * coverage(std::abs(d - width - 0.7 * bevel), 0.7 * bevel, feather);
            occlusion = std::max(occlusion, (0.66 + 0.17 * open) * groove + 0.25 * overhang);
            s.value += 0.22 * shelf;
            s.dv += 1.08 * shelf - 0.83 * overhang;
            s.mineral += 0.28 * groove + 0.12 * overhang - 0.15 * shelf;
        }
        s.mineral += (layer % 2 ? 0.25 : 0.04) + 0.055 * layer;
        s.value += layer % 2 ? -0.05 : 0.03;
        s.dv += 0.10 * (grain - 0.5);
    }

    if (!top && fine > 0) {
        // Fine laminae start afresh in each bed and break at a fracture.
        const double start = layer == 0 ? 0 : plate.beds[layer - 1];
        const double band = (v - start + 0.16 * (grain - 0.5)) / 0.53;
        const double streak = N(seed, u / 10, band + 37 * layer, 13);
        const double ink = smoothstep(0.63, 0.78, streak) - smoothstep(0.63, 0.78, 1 - streak);
        const double line = ink * fine * smoothstep(0, 0.85, cutGap);
        s.mineral += 0.081 * line;
        s.value -= 0.075 * line;
    }
    // Sample each bed independently. Keep the light-catching shelf and the crack core clear.
    double pigment = 0;
    if (bedGap > 0 && bedGap < 3 && cutGap > 0) {
        const double spread = 2.4 * N(seed, u / 7, bank, 8) - 0.98;
        const double lamina = N(seed, u / 3.6, bedGap / 0.49 + 7 * bank, 11);
        pigment = stain(bedGap, spread, lamina, speck * fine, pixel) * smoothstep(0, 0.4, cutGap);
    }
    // Sample along the actual path across the lip. Even at a kink on the seam, only a
    // continuation of the fracture into the next bed can carry its pigment there.
    if (jointBed == layer && radius > 0 && cutGap > 0 && cutGap < 4) {
        const double along = N(seed, (u - du * dist) / 4.5, (v - dv * dist) / 4.5, 12);
        const double reach = (top ? 1.5 : 1.0) + 1.7 * radius;
        const double spread = std::min(2.6, reach * (1.4 * along - 0.4) + 0.38 * du);
        const double chips = N(seed, u / 1.4, v / 1.6, 14);
        const double joint = stain(cutGap, spread, chips, speck * fine, pixel);
        pigment = std::max(pigment, joint * smoothstep(0.02, 0.20, radius));
    }
    s.mineral += 0.38 * pigment;
    s.value *= 1 - 0.21 * pigment;
    microcracks(s, plate, u + view.px * shift, v + shift, layer, seamGap, jointHit, cutGap, view,
                speck * fine);
    const double chipped = shadeCut(s, jointHit, w, flake, view);

    // Chips bite into both sides of the rim, locally exposing a flat, light-catching facet.
    const double rimDistance = (top ? -0.55 : 1) * t;
    if (rimDistance < 5) {
        const double wear = N(seed, u / 6, 0, 9);
        const double bite = 0.28 + 1.5 * wear * wear + 0.53 * (grain - 0.5) + 2.2 * chipped;
        const double facet = 1 - smoothstep(bite - 0.22 * pixel, bite + 0.22 * pixel, rimDistance);
        s.dv += (top ? -0.55 : 0.62) * facet;
        s.value *= 1 + 0.23 * facet;
        s.mineral -= 0.13 * facet;
    }
    if (!top) {
        s.du -= s.dv * lipSlope;
    }
    // The true underside can cut across several painted beds. Follow the front polygon here,
    // including the slanted ends, so the edge survives even where two plates are nearly flush.
    if (edge.distance < 2.5) {
        const double underside = smoothstep(-0.15, 0.75, -edge.y);
        const double side = 1 - smoothstep(0.20, 0.75, edge.y);
        const double width = (0.24 + 0.35 * underside) * (0.52 + 0.76 * grain + 0.42 * wearAtEdge);
        const double cut = side * coverage(edge.distance, width, 0.52 * pixel);
        const double facet = side * coverage(std::abs(edge.distance - width - 0.32), 0.32, 0.52 * pixel);
        s.du += edge.x * facet;
        s.dv += edge.y * facet;
        s.mineral += 0.38 * cut;
        occlusion = std::max(occlusion, (0.68 + 0.17 * underside) * cut + 0.18 * facet);
    }
    const double contrast = plate.lower ? 0.72 * strength : strength;
    s.du *= contrast;
    s.dv *= contrast;
    s.mineral = strength * std::clamp(s.mineral, 0.0, 1.0);
    s.value = lerp(1, s.value, contrast) * (1 - strength * occlusion);
    if (plate.lower) {
        s.value *= 1 - 0.13 * strength;
    }
    return s;
}
} // namespace prkos::terrain::paint::sediment
