// The front is a 2.5 D depth field. Retreat is positive into the screen, y increases downwards.
#include "surfaceFinish.hpp"
#include "surfaceGeometry.hpp"

#include "prkos/procgen/terrain/finishControls.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>

namespace prkos::terrain::paint {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using visual::N;
using visual::U;
constexpr double units = visual::unitsPerMetre;

// B5. Compress along the bed and keep isolated cells. The nearest and second nearest
// distances control the inset without drawing any of the unselected cell boundaries.
double inclusion(const Finish& f, double dip, double x, double y) {
    const auto& a = f.inclusions;
    const double scale = 1 / (a.sizeM * std::sqrt(1 + dip * dip));
    const double u = (x - y * dip) * scale / a.aspect, v = (y + x * dip) * scale;
    const int i = visual::latticeIndex(u), j = visual::latticeIndex(v);
    double first = 10, second = 10;
    int a0 = 0, b0 = 0;
    for (int row = j - 1; row <= j + 1; row++) {
        for (int col = i - 1; col <= i + 1; col++) {
            const double dx = col + .21 + .58 * U(f.seed, col, row, 510) - u;
            const double dy = row + .21 + .58 * U(f.seed, col, row, 511) - v;
            const double dist = dx * dx + dy * dy;
            if (dist < first) {
                second = first;
                first = dist;
                a0 = col;
                b0 = row;
            } else if (dist < second) {
                second = dist;
            }
        }
    }
    const double chance = U(f.seed, a0, b0, 512);
    if (chance >= a.coverage * 2 ||
        chance >= a.coverage * 2 * smoothstep(.22, .62, N(f.seed, a0 * .45, b0 * .32, 513))) {
        return 0;
    }
    return smoothstep(.08, .27, std::sqrt(second) - std::sqrt(first));
}

// B6. Estimate physical distance to an isoline with the metric gradient. Low-gradient
// extrema and lines smaller than a texel lose contrast in the filtered tile.
void veins(FinishSample& out, const Finish& f, double x, double y, double pixel) {
    const auto& a = f.veins;
    const double area = smoothstep(.66, .83, N(f.seed, x / 2.5, y / 2.5, 610) + a.coverage * 1.9);
    if (area <= 0 || a.coverage == 0) {
        return;
    }
    const double visible =
        area * smoothstep(a.breaks * .8, a.breaks * .8 + .22, N(f.seed, x / .39, y / .39, 611));
    if (visible == 0) {
        return;
    }
    const auto field = [&](double u, double v) {
        const double warp = .6 * N(f.seed, u, v, 612);
        return N(f.seed, u * a.frequency + warp, v * a.frequency - warp, 613) +
               .16 * N(f.seed, u * 6, v * 6, 614);
    };
    constexpr double ds = .003;
    const double value = field(x, y);
    double delta = 2;
    for (int k = 0; k < a.isoCount; k++) {
        delta = std::min(delta, std::abs(value - .58 - .17 * (k - .5 * (a.isoCount - 1))));
    }
    if (delta > 4 * (pixel + a.widthM)) {
        return;
    }
    const double dx = (field(x + ds, y) - value) / ds, dy = (field(x, y + ds) - value) / ds;
    const double grad = std::sqrt(dx * dx + dy * dy);
    const double band =
        1 - smoothstep(.5 * a.widthM - .6 * pixel, .5 * a.widthM + .6 * pixel, delta / std::max(.001, grad));
    constexpr Colour palette[] = {
        {.96, .79, .51}, {.8, .4, .09}, {.64, .18, .08}, {.13, .052, .025}, {.36, .41, .25}};
    out.tint = palette[a.palette];
    out.mix = .8 * visible * band * std::min(1., a.widthM / pixel) * smoothstep(.05, .4, grad);
}

// Hash only inputs of the prepared geometry. Colour, footprint, light, and camera are tile concerns.
std::uint64_t planKey(const scene::Scene& scene, const Finish& settings) {
    std::uint64_t key = 0x46534e01;
    const auto mix = [&](std::uint64_t word) { key = (key ^ word) * 0x100000001b3ull; };
    const auto number = [&](double value) { mix(std::bit_cast<std::uint64_t>(value)); };
    mix(settings.seed);
    mix(settings.rockStrength.value_or(1) > 0);
    mix(settings.paintsPlate());
    number(scene.world.width);
    number(scene.world.height);
    number(scene.finishFrame.originXM);
    number(scene.finishFrame.originYM);
    visitFinish(settings, [&](Process id, const char*, const char*, bool enabled, auto fields) {
        if (!enabled || id == Process::Veins || id == Process::Sediment) {
            return;
        }
        mix(100 + static_cast<unsigned>(id));
        fields([&](std::string_view name, const char*, const auto& value, double, double, bool) {
            if (name == "tone" || name == "contrast") {
                return;
            }
            if constexpr (std::is_arithmetic_v<std::decay_t<decltype(value)>>) {
                number(value);
            } else {
                for (auto item : value) {
                    number(item);
                }
            }
        });
    });
    for (const auto& p : scene.prisms) {
        mix(p.kind);
        mix(p.surfaceId);
        number(p.depth);
        number(p.z);
        if (p.shear) {
            for (double v : *p.shear) {
                number(v);
            }
        }
        mix(p.front.size());
        for (const auto& ring : p.front) {
            mix(ring.size());
            for (double v : ring) {
                number(v);
            }
        }
    }
    return key;
}

double rimLoss(const Finish::Edge& e, std::uint32_t seed, double s, double hard) {
    const double worn = smoothstep(e.intact, e.intact + .26, N(seed, s / 1.26, 0, 13));
    const double wave = e.amplitudesM[0] * N(seed, s / e.lengthsM[0], 0, 10) +
                        e.amplitudesM[1] * N(seed, s / e.lengthsM[1], 0, 11);
    double chip = 0;
    const int cell = visual::latticeIndex(s * 6);
    for (int i = cell - 2; i <= cell + 2; i++) {
        if (U(seed, i, 0, 15) >= e.density / 6 * (1 - e.intact)) {
            continue;
        }
        const double x = (i + U(seed, i, 0, 16)) / 6;
        const double w = lerp(e.widthM[0], e.widthM[1], U(seed, i, 0, 17));
        const double t = (s - x) / w + .5;
        const double bottom = .24 + .48 * U(seed, i, 0, 18);
        const double shape = std::min({t / bottom, (1 - t) / (1 - bottom), .83 + .24 * t});
        chip = std::max(chip, shape * e.maxInsetM * (.5 + .55 * U(seed, i, 0, 19)));
    }
    return std::min(e.maxInsetM, worn * wave * (1 - .65 * hard) + chip);
}

// Intersect the actual outline instead of assuming constant plate thickness. An ambiguous vertical
// section or a very thin neck is locked. The arc table has the same knots at every tile scale.
void chart(PlateChart& c, const scene::Prism& prism, const FinishPlan& plan, const Finish& f) {
    if (prism.front.size() != 1 || prism.front.front().size() < 6 || prism.depth <= 0) {
        return;
    }
    const auto& ring = prism.front.front();
    const auto box = core::ringBBox(ring);
    const double length = (box[2] - box[0]) / units;
    if (!(length > .025 && length <= 600)) {
        return;
    }
    c.left = box[0] / units;
    c.shear = prism.shear;
    c.depth = prism.depth / units;
    const int count = static_cast<int>(std::ceil(length / .01));
    c.step = length / count;
    const auto x0 = visual::latticeIndex((c.left + plan.frame.originXM) * 1000);
    const auto y0 = visual::latticeIndex(plan.frame.yM(box[1]) * 1000);
    c.seed =
        visual::detailSeed(f.seed, prism.surfaceId, static_cast<unsigned>(x0), static_cast<unsigned>(y0));
    c.rim.resize(size_t(count) + 1);
    for (int i = 0; i <= count; i++) {
        const double x = clamp((c.left + i * c.step) * units, box[0] + 1e-6, box[2] - 1e-6);
        double top = 1e9, bottom = -1e9;
        int hits = 0;
        for (size_t a = 0, b = ring.size() - 2; a < ring.size(); b = a, a += 2) {
            if ((ring[a] > x) == (ring[b] > x)) {
                continue;
            }
            const double y = lerp(ring[a + 1], ring[b + 1], (x - ring[a]) / (ring[b] - ring[a])) / units;
            top = std::min(y, top);
            bottom = std::max(y, bottom);
            hits++;
        }
        auto& r = c.rim[size_t(i)];
        if (hits == 2) {
            r.top = top;
            r.bottom = bottom;
        }
        if (i > 0) {
            const auto& before = c.rim[size_t(i - 1)];
            const double dy = std::min(.06, std::abs(top - before.top));
            r.s = before.s + std::sqrt(dy * dy + c.step * c.step);
        }
        if (f.edge.enabled && r.bottom > r.top) {
            const auto rock = geologyAt(f, plan.dip, plan.frame.xM(x), plan.frame.originYM + top);
            r.inset = rimLoss(f.edge, c.seed, r.s, rock.hard);
        }
    }
}

// Pigment follows the very same discontinuities as depth. The material of an
// exposed bed is broken at the lip and streaked along gravity below it.
void bedMaterial(const Finish& f, const Geology& g, double x, double y, double dip, double pixel,
                 FinishSample& out) {
    const auto noise = [&](double u, double v, unsigned id) { return N(f.seed, u, v, id); };
    const double t = g.boundary;
    const double q = y + dip * x;
    const double fine = smoothstep(.011, .06, .073 - pixel);
    const double grain = noise(x * 1.7, q * 7, 725) * .56 + noise(x * 5.1, q * 26, 726) * .44;
    const double hair = q + .113 * (noise(x * 1.6, y * .43, 731) - .5) + .03 * (noise(x * 10, y, 732) - .5);
    const double band = noise(x * 2, hair * 52, 733) - .5;
    const auto ridge = [&](double v, double w) { return 1 - smoothstep(0, std::max(pixel, w), std::abs(v)); };
    const double activity = .095 + .905 * smoothstep(.265, .727, noise(x / 1.21, g.bed * 2.7, 788));
    const double width = .012 + .027 * activity + .013 * (noise(x * 4, g.bed, 768) - .5);
    const double lit = ridge(t - width * .52, width) * activity;
    const double crown = ridge(t - .078, .26) * activity;
    const double nick = ridge(t + .016, .041);
    const double below = smoothstep(-.02, .054, -t) * (1 - smoothstep(.04, .19 + .13 * activity, -t));
    const double trail = (1 - smoothstep(.09, .6, -t)) * smoothstep(-.01, .04, -t);
    const double stain = f.runoff.enabled ? trail * smoothstep(.52, .81, noise(x * .83, g.bed * 3, 788)) *
                                                smoothstep(.46, .79, noise(x * 16 + y * .38, g.bed, 735))
                                          : 0.;
    const auto cut = cutInBed(f, g.bed, x, t);
    const double sheen = smoothstep(.03, .24, f.strata.continuity);
    const double base = .08 + .49 * g.tone + .233 * (grain - .5) + .17 * (noise(x * .51, g.bed, 775) - .5);
    const auto joint = bedJoint(f, x, y, dip, pixel);
    const double details = joint.value + .067 * band + .053 * (noise(x * 34, y * 34, 739) - .5);
    out.tone = lerp(g.tone,
                    base + fine * details + 1.7 * lit + .45 * crown - .32 * nick - .51 * below * activity +
                        1.12 * f.runoff.tone * stain + .94 * cut.rim,
                    sheen);
    out.tone = lerp(out.tone, 1.7 * f.inclusions.tone + .12 * grain, cut.lens);
    out.tone = core::clamp(out.tone, -.77, 2.48);
    out.occlusion = core::clamp(.21 * nick + .21 * below * activity + .1 * stain + .21 * cut.lens, 0, .8);
    out.mix *= .23;
    if (cut.fresh > 0) {
        out.mix = core::clamp(.94 * f.spalling.tone * cut.fresh, 0, 1);
        out.tint = {.95, .208, .073};
    }
}

FinishSample plateAt(const Finish& f, const PlateChart& c, double x, double y, double z, double pixel,
                     double rise, double shearX) {
    FinishSample out;
    if (c.rim.empty()) {
        return out;
    }
    if (c.shear && z > 0) {
        // Undo the top projection at the original wall depth. Using the
        // sculpted depth here would move the pigment away from its cut.
        const double projected = x + shearX * z;
        const double screenY = y - rise * z;
        for (int i = 0; i < 3; i++) {
            const double wallZ = clamp((c.at(x).top - screenY) / rise, 0., c.depth);
            x = projected - (shearX + scene::shearAt(*c.shear, x * units) / (units * c.depth)) * wallZ;
        }
    }
    const auto r = c.at(x);
    const double height = r.bottom - r.top;
    if (height < .02) {
        return out;
    }
    const double margin = std::min(x - c.left, c.left + c.step * (c.rim.size() - 1) - x);
    const double safe = smoothstep(0, .09, margin) * smoothstep(.02, .14, height);
    out.guard = 1 - safe;
    const auto uv = unfold(r, c.depth, y - r.top - rise * z, rise);
    const double v = uv.v;
    out.hardness = c.hardness;
    if (f.edge.enabled && r.inset > 0) {
        const double fine = (N(c.seed, r.s / f.edge.lengthsM[2], 0, 12) - .5) * f.edge.amplitudesM[2];
        out.tone = 2 * fine * safe * (1 - smoothstep(0, .15, std::abs(v)));
    }
    plateMaterial(c, f, r.s, v, height, safe, pixel, uv.rise, out);
    if (f.layers.enabled) {
        const double edge = y - r.top - rise * z - r.fold;
        const double strength = f.strength * f.plateStrength.value_or(1);
        const double bottom = height + strength * r.overlap - (y - r.top - rise * z);
        const double grain = N(c.seed, r.s * 3.1, 23 * (.14 * r.s + v), 853) - .5;
        const double block = N(c.seed, r.s * 1.73, v * 2.3, 852) - .5;
        const double reveal = 1 - smoothstep(.004, .036, std::abs(edge + .014));
        const double base = 1 - smoothstep(0, .083, bottom);
        const double strong = safe * smoothstep(5, 20, 1 / pixel);
        // The exposed end of the upper leaf follows its fracture planes.
        // Leave the broad walking surface and the recessed lower course quieter.
        const double side = r.fold > 0 ? smoothstep(-.012, .023, edge) : 0.;
        const double facet = .56 * (r.facet - .5) + .36 * block;
        out.tone += strong * (.185 * block + .13 * grain - .38 * base + .62 * reveal +
                              side * (.14 + facet - .29 * base));
        out.occlusion += strong * .22 * base;
    }
    return out;
}
} // namespace

RimPoint PlateChart::at(double x) const {
    const double t = clamp((x - left) / step, 0, double(rim.size() - 1));
    const auto i = std::min(static_cast<size_t>(t), rim.size() - 2);
    const auto& a = rim[i];
    const auto& b = rim[i + 1];
    return {lerp(a.top, b.top, t - i),
            lerp(a.bottom, b.bottom, t - i),
            lerp(a.s, b.s, t - i),
            lerp(a.inset, b.inset, t - i),
            lerp(a.fracture, b.fracture, t - i),
            lerp(a.tilt, b.tilt, t - i),
            lerp(a.fold, b.fold, t - i),
            lerp(a.facet, b.facet, t - i),
            lerp(a.overlap, b.overlap, t - i)};
}

double bedWarp(const Finish& f, double x) {
    const auto& b = f.strata;
    return b.amplitudesM[0] * (2 * N(f.seed, x / b.lengthsM[0], 0, 220) - 1) +
           b.amplitudesM[1] * (2 * N(f.seed, x / b.lengthsM[1], 0, 221) - 1);
}

Geology geologyAt(const Finish& f, double dip, double x, double y) {
    Geology g;
    g.hard =
        .55 + .38 * (N(f.seed, x / 2.2, y / 2.2, 210) - .5) + .16 * (N(f.seed, x / .55, y / .55, 211) - .5);
    const auto& b = f.strata;
    if (b.enabled) {
        const double warp = bedWarp(f, x);
        const double q = -y - dip * x - warp;
        // A pair always spans min + max. Randomly split it, so any bed on either side of
        // the datum can be located in constant time without integrating from the origin.
        const double period = b.thicknessM[0] + b.thicknessM[1];
        const int pair = visual::latticeIndex(q / period);
        const double h = q - period * pair;
        const double mid = lerp(b.thicknessM[0], b.thicknessM[1], U(f.seed, pair, 0, 222));
        const int half = h >= mid;
        g.boundary = h < (half ? mid + period : mid) * .5 ? h - (half ? mid : 0) : h - (half ? period : mid);
        g.bed = 2 * pair + half + int(g.boundary < 0);
        g.boundary += bedBreak(f, x, g.bed);
        const double strength = smoothstep(0, .36, b.continuity + .18 - N(f.seed, x / 2.2, q / 1.9, 224));
        const double grain = 2 * U(f.seed, pair, half, 223) - 1;
        g.hard += grain * b.hardness * strength;
        g.seam = strength * (1 - smoothstep(0, .056, std::abs(g.boundary)));
        g.tone = b.tone * (grain * strength - 1.6 * g.seam);
    }
    if (f.inclusions.enabled && f.inclusions.coverage > 0) {
        g.inclusion = inclusion(f, dip, x, y);
        g.hard += g.inclusion * f.inclusions.hardnessDelta;
    }
    g.hard = clamp(g.hard, 0, 1);
    return g;
}

void prepareFinish(PreparedScene::Data& d, const scene::Scene& scene, const PreparedScene::Data* previous,
                   std::stop_token stop) {
    auto& stats = d.finishStats;
    const auto& f = d.finish;
    f.validate();
    stats.key = planKey(scene, f);
    if (previous && previous->plan && previous->finishStats.key == stats.key) {
        d.plan = previous->plan;
        stats = previous->finishStats;
        stats.reused = true;
        return;
    }
    auto plan = std::make_shared<FinishPlan>();
    plan->frame = scene.finishFrame;
    plan->dip = f.strata.enabled ? jsm::tan(f.strata.dipDeg * jsm::PI / 180) : 0;
    if (f.paintsPlate() || (f.runoff.enabled && f.edge.enabled) || (f.spalling.enabled && f.cracks.enabled)) {
        plan->plates.resize(scene.prisms.size());
    }
    stats.bytes = sizeof(FinishPlan) + sizeof(PlateChart) * plan->plates.capacity();
    for (size_t i = 0; i < plan->plates.size(); i++) {
        if (stop.stop_requested()) {
            return;
        }
        const auto& p = scene.prisms[i];
        if (p.kind == scene::KIND.CAP || p.kind == scene::KIND.CAP_LOW) {
            auto& c = plan->plates[i];
            chart(c, p, *plan, f);
            if (!c.rim.empty()) {
                const auto& mid = c.rim[c.rim.size() / 2];
                c.hardness =
                    geologyAt(f, plan->dip, plan->frame.originXM + c.left + c.step * c.rim.size() * .5,
                              plan->frame.originYM + mid.top)
                        .hard;
                planPlate(c, f, stats);
                if (p.kind == scene::KIND.CAP_LOW || !f.edge.enabled)
                    for (auto& r : c.rim)
                        r.fold = 0;
                stats.charts++;
            }
            stats.bytes += sizeof(RimPoint) * c.rim.capacity();
        }
    }
    // The thin sheet can hang over the underlying course only on the same
    // walk surface. Identify it in the source scene, before clipping the rim.
    if (f.layers.enabled && f.edge.enabled && f.edge.intact < 1 && f.edge.maxInsetM > 0) {
        std::multimap<std::uint64_t, const PlateChart*> supports;
        for (size_t i = 0; i < plan->plates.size(); i++) {
            const auto& p = scene.prisms[i];
            if (p.kind == scene::KIND.CAP_LOW && !plan->plates[i].rim.empty() && p.surfaceId)
                supports.emplace(p.surfaceId, &plan->plates[i]);
        }
        for (size_t i = 0; i < plan->plates.size(); i++) {
            const auto& p = scene.prisms[i];
            auto& c = plan->plates[i];
            if (p.kind != scene::KIND.CAP || c.rim.empty())
                continue;
            const auto range = supports.equal_range(p.surfaceId);
            for (auto it = range.first; it != range.second; ++it) {
                const auto& base = *it->second;
                const double right = base.left + base.step * (base.rim.size() - 1);
                const double lo = std::max(c.left, base.left);
                const double hi = std::min(c.left + c.step * (c.rim.size() - 1), right);
                if (hi <= lo)
                    continue;
                for (size_t j = size_t((lo - c.left) / c.step); j < c.rim.size(); j++) {
                    const double x = c.left + c.step * j;
                    if (x > hi)
                        break;
                    const auto b = base.at(x);
                    auto& r = c.rim[j];
                    const double reach = std::min(
                        {f.layers.thicknessM[1], .18 * c.depth, .31 * std::max(0., b.bottom - b.top)});
                    const double gate = smoothstep(.01, .17, std::min(x - lo, hi - x)) *
                                        (1 - smoothstep(.18, .34, std::abs(b.top - r.bottom)));
                    r.overlap = std::max(r.overlap, gate * reach * (.91 + .09 * r.tilt));
                }
            }
        }
    }
    d.plan = std::move(plan);
}
FinishStats finishStats(const PreparedScene& scene) {
    return scene.data() ? scene.data()->finishStats : FinishStats{};
}
FinishSample finishAt(const PreparedScene::Data& d, const FaceInfo& face, double x, double y, double z,
                      double edge, double up, double pixel, double exposure, double walkFade) {
    const Finish& f = d.finish;
    const FinishPlan& plan = *d.plan;
    pixel = std::max(pixel, 1. / (32u << static_cast<unsigned>(f.quality)));
    FinishSample out;
    const bool plate = face.kind == scene::KIND.CAP || face.kind == scene::KIND.CAP_LOW;
    if (plate && f.paintsPlate() && (face.slot == 0 || (face.wall && up > .35))) {
        out = plateAt(f, plan.plates[face.owner], x / units, y / units, z / units, pixel,
                      std::max(.08, std::abs(d.proj.py)), d.proj.px);
    } else if (face.slot == 0 && f.paintsRock() &&
               (face.kind == scene::KIND.BODY || exposedRib(d, face, x, y))) {
        const double xm = plan.frame.xM(x), ym = plan.frame.yM(y);
        const auto g = geologyAt(f, plan.dip, xm, ym);
        out.hardness = g.hard;
        out.guard = 1 - smoothstep(0, .12, edge);
        out.tone = g.tone;
        // The bed lip and its normal come from the projected triangles.
        const double inclusionSeen = std::min(1., f.inclusions.sizeM * .5 / pixel);
        out.tone += f.inclusions.tone * g.inclusion * inclusionSeen;
        if (f.erosion.enabled && !f.strata.enabled) {
            const auto& wear = f.erosion;
            const double exposed =
                lerp(.55, clamp(.24 + .58 * exposure + .18 * (1 - smoothstep(.08, .64, edge)), 0., 1.),
                     wear.exposure);
            const double retreat = wear.intensityM * jsm::pow(1 - g.hard, 1.4) * exposed;
            out.retreat = std::min({retreat, wear.limitM, .3 * edge}) * (1 - out.guard) * walkFade;
            out.tone -= out.retreat * 4;
            const double slope = .42 * wear.intensityM * exposed * (1 - out.guard) * walkFade;
            out.dx += slope *
                      (N(f.seed, (xm + .04) / .55, ym / .55, 211) - N(f.seed, xm / .55, ym / .55, 211)) /
                      -.04;
            out.dy += slope *
                      (N(f.seed, xm / .55, (ym + .04) / .55, 211) - N(f.seed, xm / .55, ym / .55, 211)) /
                      -.04;
        }
        if (f.veins.enabled && pixel < .1) {
            veins(out, f, xm, ym, pixel);
        }
        if (face.kind == scene::KIND.RECESS && f.strata.enabled)
            bedMaterial(f, g, xm, ym, plan.dip, pixel, out);
        if (face.kind == scene::KIND.BODY && d.drainage && pixel < .16) {
            runoffAt(out, *d.drainage, f, x / units, y / units, pixel);
        }
    } else {
        return out;
    }
    const double strength = f.strength * (plate ? f.plateStrength : f.rockStrength).value_or(1);
    out.tone *= strength;
    out.mix *= strength;
    out.dx *= strength;
    out.dy *= strength;
    out.retreat = std::min(out.retreat, std::max(0., face.thicknessM * .2)) * strength;
    out.occlusion *= strength;
    return out;
}
} // namespace prkos::terrain::paint
