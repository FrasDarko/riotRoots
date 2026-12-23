// Walk plates. Trace each crack once across the unfolded lip. A bedding plane can arrest it, turn
// it along the grain, or pass a narrower, deflected crack on to the next bed.
#include "plateDetail.hpp"

#include "prkos/procgen/terrain/core.hpp"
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
Border borderAt(std::uint32_t seed, double u, double v) {
    constexpr double pitch = 5.2;
    const double height = v < 0 ? 5.8 : frontCellHeight;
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

// A cut through a piecewise planar field gives the missing skin a faceted outline.
// Accumulate the slope as well as the height so light can catch either edge.
struct Wear {
    double height{}, du{}, dv{};
};
void addFacets(Wear& wear, std::uint32_t seed, std::uint32_t channel, double u, double v, double weight,
               Point along, Point across) {
    const double x = along.x * u + along.y * v, y = across.x * u + across.y * v;
    const int i = visual::latticeIndex(x), j = visual::latticeIndex(y);
    const double a = x - i, b = y - j;
    const double low = visual::U(seed, i, j, channel), high = visual::U(seed, i + 1, j + 1, channel);
    const double corner = a > b ? visual::U(seed, i + 1, j, channel) : visual::U(seed, i, j + 1, channel);
    const double dx = a > b ? corner - low : high - corner;
    const double dy = a > b ? high - corner : corner - low;
    wear.height += weight * (low + a * dx + b * dy);
    wear.du += weight * (dx * along.x + dy * across.x);
    wear.dv += weight * (dx * along.y + dy * across.y);
}

// A shallow step down to the next sheet of stone. The three lattices give the long
// breaks, shorter corners and little chips along them, all in the plate's own frame.
double flakeTop(Sample& s, std::uint32_t seed, double u, double v, const Footprint& view, double amount,
                double stress, const Border& border, double crack, double speck) {
    Wear wear;
    addFacets(wear, seed, 26, u, v, 0.55, {0.074, 0.018}, {-0.013, 0.15});
    addFacets(wear, seed, 27, u, v, 0.32, {0.173, -0.097}, {0.09, 0.298});
    addFacets(wear, seed, 28, u, v, 0.13, {0.46, 0.12}, {-0.18, 0.70});
    const double threshold = 0.638 + 0.08 * (visual::U(seed, 0, 0, 29) - 0.5);
    const double height = wear.height + 0.095 * stress - threshold;
    // Keep the contour continuous where the triangles change slope. The normal can
    // turn abruptly there, but the cut through the stone stays at the same height.
    constexpr double rise = 0.085;
    double d = height / rise + 0.15 * speck;
    const double slope = std::max(0.065, std::sqrt(wear.du * wear.du + wear.dv * wear.dv));
    double du = wear.du / slope, dv = wear.dv / slope;
    // Let an active hairline take over a nearby, similarly directed stretch of rim.
    // Its normal reverses at the crack, so orient it towards the missing stone.
    if (crack > 0 && border.distance < 0.58) {
        const double dot = du * border.du + dv * border.dv;
        const double side = dot < 0 ? -1 : 1;
        const double follow = crack * smoothstep(0.4, 0.82, std::abs(dot)) *
                              (1 - smoothstep(0.22, 0.58, border.distance)) *
                              (1 - smoothstep(0.16, 0.72, std::abs(d - side * border.distance)));
        d = lerp(d, side * border.distance, follow);
        du = lerp(du, side * border.du, follow);
        dv = lerp(dv, side * border.dv, follow);
    }
    const double feather = 0.56 * std::clamp(view.across(du, dv) * slope / rise, 0.05, 2.4);
    if (d < -0.44 - feather) {
        return 0;
    }
    const double bare = amount * smoothstep(-feather, feather, d);
    const double grain = N(seed, (u + 0.32 * v) / 4.5, (v - 0.08 * u) / 1.45, 30);
    const double ledge = smoothstep(0.34, 0.71, grain + 0.4 * speck);
    const double step = 0.095 + 0.17 * ledge;
    const double bevel = amount * (0.48 + 0.52 * ledge) * coverage(std::abs(d), step, feather);
    const double recess = amount * coverage(std::abs(d - step), 0.08 + 0.085 * ledge, feather);
    const double lip = amount * coverage(std::abs(d + step), 0.06 + 0.10 * ledge, feather);
    // The broken edge leaves a sliver of fresh, paler stone above the exposed bed.
    const double deep = smoothstep(0.036, 0.047 + 0.04 * feather, height + 0.095 * (grain - 0.5));
    s.du -= du * bevel;
    s.dv -= dv * bevel;
    s.value *=
        1 - bare * (0.026 + 0.090 * deep + 0.055 * (grain - 0.5) - 0.13 * speck) - 0.31 * recess + 0.18 * lip;
    s.mineral += bare * (0.068 + 0.10 * deep + 0.05 * grain) + 0.15 * recess - 0.08 * lip;
    return bare;
}

void surfaceWear(Sample& s, const Plate& plate, double u, double v, bool top, size_t layer, double seamGap,
                 const Cut& joint, double cutGap, const Footprint& view, double speck) {
    const double flaking = top ? plate.flaking * smoothstep(0.5, 2.8, -v) *
                                     (1 - smoothstep(0.9, 2.4, view.pixel)) * smoothstep(0, 0.24, cutGap)
                               : 0;
    double strength = plate.microcracks * (plate.lower ? 0.64 : 1) * (1 - smoothstep(0.45, 1.2, view.pixel));
    if ((strength == 0 && flaking == 0) || seamGap <= 0 || cutGap <= 0) {
        return;
    }
    // Clusters grow from existing breaks. A new bed gets its own network and the
    // material on a shelf can cover the ends of the fine grooves.
    const auto seed = plate.seed ^ visual::mix32(907u + static_cast<std::uint32_t>(layer));
    const double stress = joint.bed == layer ? 1 - smoothstep(0.4, crackReach, joint.distance) : 0;
    double patch = 0;
    if (strength > 0) {
        const double zone = 0.67 * N(seed, u / 13, v / 10, 21) + 0.33 * N(seed, u / 4, v / 3.6, 22) +
                            0.33 * stress + 0.09 * (1 - smoothstep(0, 3, seamGap));
        patch = smoothstep(0.55, 0.82, zone);
    }
    const Border border = patch > 0 ? borderAt(seed, u, v) : Border{};
    if (flaking > 0) {
        const double bare =
            flakeTop(s, plate.seed, u, v, view, flaking, stress, border, patch * strength, speck);
        strength *= 1 - 0.54 * bare;
    }
    if (patch == 0) {
        return;
    }
    const auto [distance, du, dv] = border;
    // Keep even the filtered rim inside the search radius on the narrower front cells.
    constexpr double reach = borderReach * frontCellHeight;
    if (distance >= reach) {
        return;
    }
    const double over = std::max(0.035, view.across(du, dv));
    const double amount = strength * patch * smoothstep(0, 0.19, std::min(seamGap, cutGap)) *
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

// Pigment travels along a bedding plane or a fracture. The distance into the stone limits
// the spread. A broken contour and a few darker grains keep the patches distinct in close-up.
double stain(double distance, double spread, double grain, double speck, double pixel) {
    const double limit = 0.08 + 0.30 * std::min(1.0, pixel);
    const double field = spread - distance + 0.94 * (grain - 0.5) + 0.95 * speck;
    const double patch = smoothstep(-limit, limit, field);
    const double flecks = smoothstep(0.42, 0.42 + limit, 0.36 * field + 0.53 * grain + 0.70 * speck);
    return 0.42 * patch + 0.58 * flecks;
}

struct Shelf {
    size_t bed{};
    double height{}; // Up from the outside edge of the ledge, in the coordinates of the seam.
    double depth{};  // Space back to the middle of the groove.
    double open{};
};

// Loose material rests on the lower lip. Dust travels farther along it than soil, which
// collects in wide, level pockets fed by a crack. Leave the dark throat of the crack open.
void settle(Sample& s, const Plate& plate, const Shelf& shelf, double u, double slope, const Cut& cut,
            double cutGap, double pixel, double speck, double strength) {
    const double level = 1 - smoothstep(0.18, 0.69, std::abs(slope));
    const double clear = smoothstep(0.02, 0.46, cutGap);
    if (level * clear == 0) {
        return;
    }
    const double k = static_cast<double>(shelf.bed);
    const auto seed = plate.seed;
    const double feed = (1 - smoothstep(0, crackReach, cut.distance)) * smoothstep(0.03, 0.30, cut.radius);
    const double drift = N(seed, u / 12, k, 15);
    const double clump = N(seed, u / 2.3, k, 16);
    const double load =
        (0.54 * drift + 0.24 * clump + 0.22 * shelf.open + 0.26 * feed + (plate.lower ? 0.08 : 0)) * level;
    const double dust = smoothstep(0.40, 0.58, load);
    if (dust == 0) {
        return;
    }
    const double soil = smoothstep(0.56, 0.76, load);
    const double damp =
        smoothstep(0.34, 1, 0.42 * drift + 0.31 * feed + 0.23 * shelf.open + (plate.lower ? 0.18 : 0));
    const double h = shelf.height;
    const double feather = 0.56 * pixel;
    const double grit = N(seed, u / 0.82, k, 17) - 0.5;
    // Break the silhouette with smaller grains only when a pixel can resolve them.
    const double sand =
        pixel < 0.5 ? (N(seed, u / 0.28, h / 0.24 + 11 * k, 18) - 0.5) * (1 - smoothstep(0.16, 0.5, pixel))
                    : 0;
    const double base = -0.06 - 0.44 * soil - 0.18 * clump + 0.30 * grit + 0.16 * sand;
    const double crest =
        std::min(shelf.depth - 0.04, 0.20 + 0.16 * dust + 0.68 * soil + 0.36 * grit + 0.16 * sand);
    const double fill = dust * coverage(std::abs(h - 0.5 * (base + crest)), 0.5 * (crest - base), feather);
    const double shadow = soil * coverage(std::abs(h - base + 0.12), 0.14, feather);
    const double face = smoothstep(-feather, feather, h - 0.5 * (base + crest) + 0.25 * speck);
    const double fleck = smoothstep(0.16, 0.32, sand + 0.10 * speck);
    double value = 0.70 + 0.41 * face + 0.62 * speck + 0.23 * grit + 0.68 * sand + 0.29 * fleck;
    double tilt = 1.55 * face - 0.63 + 0.52 * speck + 0.74 * sand;
    double side = 0.71 * grit - 0.82 * sand;

    // One possible angular chip per short stretch of ledge. Its cell belongs to the plate
    // so the silhouette survives a change of zoom or a tile boundary through the chip.
    constexpr double pitch = 2.6;
    const double cell = std::floor(u / pitch);
    const auto bits = core::ihash(cell, k, seed ^ 0x7d1eb5u);
    const auto component = [bits](int shift) { return ((bits >> shift) & 255u) / 255.0; };
    double stone = 0;
    if (component(0) < 0.49) {
        const double size = component(8);
        const double dx = (u - (cell + 0.36 + 0.28 * component(16)) * pitch) / (0.33 + 0.56 * size);
        const double dy = (h - 0.08 - 0.07 * soil) / (0.19 + 0.32 * size) + dx * (component(24) - 0.5);
        const double r = std::max(std::abs(dx) + 0.34 * std::abs(dy), std::abs(dy) + 0.16 * std::abs(dx));
        stone = soil * coverage(r, 1, feather / (0.19 + 0.32 * size));
        value = lerp(value, dy > 0.08 ? 1.06 : 0.59, stone);
        tilt = lerp(tilt, dy > 0.08 ? 1.16 : -0.72, stone);
        side = lerp(side, dx < -0.15 ? 0.78 : -0.34, stone);
    }
    const double opacity = plate.deposits * clear;
    const double loose = fill * (1 - stone);
    const double cover = opacity * (loose + stone);
    const double visible = opacity * strength;
    const double earth = visible * loose * soil;
    s.deposit = {visible * loose - earth, earth, earth * damp, visible * stone};
    s.value = lerp(s.value * (1 - 0.52 * shadow * opacity), value, cover);
    s.du = lerp(s.du, side, cover);
    s.dv = lerp(s.dv, tilt, cover);
}
} // namespace

Plate preparePlate(const scene::Prism& prism, const scene::Scene& scene, const PlateDetail& settings) {
    const Ring& ring = prism.front.front();
    const auto box = core::ringBBox(ring);
    const double width = box[2] - box[0];
    Plate plate;
    plate.left = box[0];
    plate.strength = settings.strength;
    plate.deposits = settings.deposits;
    plate.microcracks = settings.microcracks;
    plate.flaking = settings.flaking;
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
    const int layers =
        std::clamp(static_cast<int>(height / bedHeight), 1, std::max(1, settings.layers - plate.lower));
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
    const double wash = N(seed, u / 23, v / (top ? 13 : 3.7), 4);
    const double speck = fine > 0 ? N(seed, u / 0.62, v / (top ? 0.93 : 0.42), 5) - 0.5 : 0;
    Sample s;
    const double flake = N(seed, (u + 0.3 * v) / 8, (v + 0.11 * u) / (top ? 5 : 1.25), 7);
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
    Shelf seat;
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
            const double ledge = width + 1.4 * bevel;
            if (plate.deposits > 0 && d > -0.2 && d < ledge + 1 && edge.distance > 0.8) {
                seat = {k, ledge - d, ledge, open};
            }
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

    const Cut jointHit = nearestCut(plate, u, v);
    const auto& [dist, radius, du, dv, jointBed] = jointHit;
    const double w = radius * (0.42 + 0.62 * grain + 0.24 * fine * speck);
    const double cutGap = dist - w;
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
    const Footprint view{pixel, lipSlope, top ? projection.px : 0,
                         top ? std::max(0.12, projection.py + projection.px * lipSlope) : 1};
    // The depth planes of adjoining sheared quads differ slightly. Measure fine detail
    // from the continuous lip so that a hairline does not jump at a quad boundary.
    const double shift = top ? belowLip / view.py : 0;
    surfaceWear(s, plate, u + view.px * shift, v + shift, top, layer, seamGap, jointHit, cutGap, view,
                speck * fine);
    double chipped = 0;
    if (radius > 0) {
        const double footprint = std::clamp(view.across(du, dv), 0.12, 3.2);
        const double feather = 0.76 * footprint;
        const double core = coverage(dist, w, feather);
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
        // The visible seam between courses can be well below the hidden top of the lower plate.
        if (plate.deposits > 0 && edge.belowCap >= 0 && seat.depth == 0) {
            seat = {plate.beds.size(), 1.18 - edge.belowCap, 1.18, 0.84};
        }
        if (seat.depth > 0) {
            settle(s, plate, seat, u, lipSlope, jointHit, cutGap, pixel, speck * fine, strength);
        }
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
