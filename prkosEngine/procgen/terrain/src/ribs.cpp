// Port of the packing of src/ribs.js (Rock.ribs): the stepped funnels (plan, throughPlan, funnel,
// rimSteps) and the general packing of windows, tafoni and grooves (build, forBody, forRecess). The
// rib gap frames are in ribsFrames.cpp. Keep the order of floating-point operations and of the draws
// from the random streams: see DETERMINISM.md.
//
// In the reference the mass between the cap and the ground is not a flat wall: it is a lattice of
// rounded ribs running along the "flow" (diagonal streaks), separated by holes and by narrow slits.
// Here the slits are GROOVES: long, narrow, shallow blind cuts oriented along the flow, packed around
// the tafoni with a minimum rib width between all of them. The renderer rounds every front face
// towards its own edges (relief), so the material left between holes and grooves reads as ribs.
//
// Placement: dart throwing over the part (cells of a coarse grid where the part has rock), modulated
// by low-frequency noise (eroded swarms vs. smoother areas). Every candidate is an ellipse (tafone)
// or a bent lens (groove) along the local flow; it is rejected if it leaves the part or comes closer
// than the rib width to another cut. A groove that does not fit is retried shorter (thin hanging
// masses get short grooves). Deterministic: own RNG stream per part from the layout seed.
#include "prkos/procgen/terrain/ribs.hpp"
#include "ribsInternal.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace prkos::terrain::ribs {
namespace {
using namespace detail;
using core::clamp;
using core::r2;
using core::smoothstep;

constexpr double CELL = 16; // coarse grid for finding the part

// groove outline: a lens (pointed ends) of half length rx and half width ry along the direction rot,
// bent sideways by `bend` (fraction of rx at the ends); returned reversed (the solid lies outside)
Ring grooveRing(double cx, double cy, double rx, double ry, double rot, double bend, int n) {
    const double ca = jsm::cos(rot), sa = jsm::sin(rot);
    Ring out;
    for (int k = 0; k < n; k++) {
        const double t = static_cast<double>(k) / n * jsm::PI * 2, c = jsm::cos(t), s = jsm::sin(t);
        const double u = rx * c, v = ry * s * std::sqrt(std::abs(s)) + bend * rx * (c * c - 0.5);
        out.push_back(cx + u * ca - v * sa);
        out.push_back(cy + u * sa + v * ca);
    }
    return core::reverseRing(out);
}

// an ellipse swept by (sx, sy) (the outline of a cut, see funnel)
SweptEllipse ell(double cx, double cy, double rx, double ry, double rot, double sx = 0, double sy = 0) {
    return {cx, cy, rx, ry, jsm::cos(rot), jsm::sin(rot), rot, orElse(sx, 0), orElse(sy, 0)};
}
// is (x, y) inside the swept ellipse grown by `grow`? (the nearest point of the sweep in the ellipse frame)
bool inside(const SweptEllipse& e, double x, double y, double grow) {
    const double a = e.rx + grow, b = e.ry + grow, dx = x - e.cx, dy = y - e.cy;
    const double u = (dx * e.ca + dy * e.sa) / a, v = (-dx * e.sa + dy * e.ca) / b;
    const double su = (e.sx * e.ca + e.sy * e.sa) / a, sv = (-e.sx * e.sa + e.sy * e.ca) / b;
    const double ss = su * su + sv * sv;
    const double s = ss > 1e-12 ? clamp((u * su + v * sv) / ss, 0, 1) : 0;
    return (u - s * su) * (u - s * su) + (v - s * sv) * (v - s * sv) < 1;
}
// a point of the ellipse grown by `grow`, moved by the fraction s of the sweep
std::array<double, 2> point(const SweptEllipse& e, double t, double grow, double s) {
    const double x = jsm::cos(t) * (e.rx + grow), y = jsm::sin(t) * (e.ry + grow);
    return {e.cx + x * e.ca - y * e.sa + s * e.sx, e.cy + x * e.sa + y * e.ca + s * e.sy};
}
constexpr std::array<double, 3> SWEEP_S{0, 0.5, 1};
// true when the two swept ellipses are closer than `gap` (sampled on both outlines grown by the gap)
bool tooClose(const SweptEllipse& a, const SweptEllipse& b, double gap) {
    const double ra = std::max(a.rx, a.ry) + jsm::hypot(a.sx, a.sy) / 2;
    const double rb = std::max(b.rx, b.ry) + jsm::hypot(b.sx, b.sy) / 2;
    const double reach = ra + rb + gap;
    if (std::abs(a.cx + a.sx / 2 - b.cx - b.sx / 2) > reach ||
        std::abs(a.cy + a.sy / 2 - b.cy - b.sy / 2) > reach) {
        return false;
    }
    for (const double s : SWEEP_S) {
        for (int k = 0; k < 20; k++) {
            const double t = k / 20.0 * jsm::PI * 2;
            const std::array<double, 2> p = point(a, t, gap, s), q = point(b, t, gap, s);
            if (inside(b, p[0], p[1], 0) || inside(a, q[0], q[1], 0)) {
                return true;
            }
        }
    }
    return inside(b, a.cx, a.cy, gap) || inside(a, b.cx, b.cy, gap);
}
double between(const std::array<double, 2>& a, double t) {
    return a[0] + (a[1] - a[0]) * t;
}

/// funnel of the reference. With `rings` false only `outer` is computed: the packing sizes a window by
/// bisection on its outline and throws most candidates away, and the rings do not affect the outline.
Funnel funnelParts(double cx, double cy, double rx, double ry, double rot, const Plan& P,
                   const std::array<double, 2>& sweep, bool rings) {
    const std::size_t n = P.widths.size();
    const double vx = sweep[0], vy = sweep[1];
    std::vector<double> grow(n + 1), ox(n + 1), oy(n + 1); // growth and centre offset of every step
    grow[n] = 0;
    ox[n] = 0;
    oy[n] = 0;
    for (std::size_t k = n; k-- > 0;) {
        const std::array<double, 2> sh = P.shifts.empty() ? std::array<double, 2>{0, 0} : P.shifts[k];
        grow[k] = grow[k + 1] + P.widths[k];
        ox[k] = ox[k + 1] + sh[0];
        oy[k] = oy[k + 1] + sh[1];
    }
    const auto top = [&P](std::size_t k) { return k ? P.depths[k - 1] : 0.0; };
    const auto ringOf = [&](std::size_t k) {
        const double g = grow[k], s0 = top(k), s1 = P.depths[k];
        const int segs =
            2 * static_cast<int>(std::max(12.0, std::min(48.0, jsm::round((rx + ry + 2 * g) * 0.6))));
        Ring ring = core::reverseRing(core::sweptEllipseRing(cx + ox[k] + vx * s0, cy + oy[k] + vy * s0,
                                                             rx + g, ry + g, rot, vx * (s1 - s0),
                                                             vy * (s1 - s0), segs, P.wob));
        for (double& v : ring) {
            v = r2(v);
        }
        return ring;
    };
    Funnel f;
    if (rings) {
        for (std::size_t k = 0; k < n; k++) {
            f.rim.push_back({ringOf(k), r2(P.depths[k])});
        }
        f.ring = ringOf(n);
    }
    const double g0 = grow[0] + orElse(P.wobMax, 0);
    f.outer = ell(cx + ox[0], cy + oy[0], rx + g0, ry + g0, rot, vx * P.depths[0], vy * P.depths[0]);
    return f;
}
} // namespace

// ---------------------------------------------------------------- tafoni: stepped funnels
// A tafone is a funnel: the window W = ellipse (rx, ry, rot) at (cx, cy) on screen, framed by `steps`
// terraces that step down towards it, and a short throat (the core) from the last terrace to the bottom of
// the cavity
// (`depth`; through: the part's depth). sweep = [vx, vy] = how far the projection moves a point per unit
// depth (reversed: (-px, py)). Seen in the oblique projection, every surface of a funnel faces the viewer
// only if it is steeper than the view: a terrace must be wider than the projection of the depth of the next
// step (width >= |sweep| * depth of the step inside it). A plain cylinder would show only a lens (its far
// exit is shifted by the projection); so every step's outline is its ellipse moved along the sweep to the
// depth where the step starts and swept over the depths it spans: on screen it then contains the window at
// every depth, the window is exactly W, the terraces show all around it (thinner at the top), and the inside
// of the throat shows as a crescent below the window - round windows in thick layered rims, as in the
// references. plan(r, depth, steps, rnd, wide) -> { widths: [outer .. inner], depths: [bottom depth of every
// step; the last =
//                                       depth], shifts: [[dx, dy] of every terrace], wob }
//   wide: terrace width multiplier (blind cavities: wide terraces down to a small floor - a dish, not a
//   plate) Organic, not machined: every terrace is shifted off-centre (mostly to the same side: a thick and a
//   thin side; widened by half the shift, and so far that the thin side stays visible) and all outlines share
//   a low-frequency wobble (rings with the same wobble stay their widths apart, so they still nest; wobMax =
//   its largest offset).
//   deep: 0..1, the terraces lie in the deepest part of the cavity: the first one at `deep` of the depth
//   above the throat (narrow terraces: a compact rim around a large window, see the windows of build)
Plan plan(double r, double depth, int steps, core::Mulberry32& rnd, double wide, double deep) {
    const int n = steps;
    const double throat = n ? clamp(0.25 * depth, 6, 16) : depth, wm = orElse(wide, 1), d0 = orElse(deep, 0);
    Plan P;
    std::vector<double>&depths = P.depths, &widths = P.widths;
    for (int k = 0; k < n; k++) {
        depths.push_back((depth - throat) * (d0 + (1 - d0) * (k + 1) / n));
    }
    depths.push_back(depth);
    for (int k = 0; k < n; k++) {
        const double next = depths[k + 1] - depths[k]; // depth span of the step inside this terrace
        widths.push_back(std::max((0.12 * r + 1.2) * wm * (0.8 + 0.4 * rnd()), 1.15 * 0.4 * next + 0.6));
    }
    const double side = rnd() * jsm::PI * 2;
    for (int k = 0; k < n; k++) {
        const double m = widths[k] * 0.45 * rnd();
        const double a = side + (rnd() - 0.5) * 1.2;
        P.shifts.push_back({jsm::cos(a) * m, jsm::sin(a) * m});
        widths[k] = std::max(widths[k] + 0.5 * m, 0.4 * (depths[k + 1] - depths[k]) + 0.6 + m);
    }
    const double a2 = 0.07 * rnd();
    const double p2 = rnd() * 6.283;
    const double a3 = 0.05 * rnd();
    const double p3 = rnd() * 6.283;
    const double amp = std::max(2.0, r);
    P.wobMax = amp * (a2 + a3);
    P.wob = [=](double t) { return amp * (a2 * jsm::sin(2 * t + p2) + a3 * jsm::sin(3 * t + p3)); };
    return P;
}
// the rings of a funnel (see plan). Returns { ring (core, reversed), rim: [{ ring (reversed), depth }] outer
// first, outer: the outline of the outermost step as a swept ellipse (for the packing) }
Funnel funnel(double cx, double cy, double rx, double ry, double rot, const Plan& P,
              const std::array<double, 2>& sweep) {
    return funnelParts(cx, cy, rx, ry, rot, P, sweep, true);
}
// number of terraces of a tafone with the window radius r (minor axis)
int rimSteps(double r, core::Mulberry32& rnd) {
    return r < 4 ? 0 : r < 10 ? 1 : 2 + (r > 18 && rnd() < 0.35 ? 1 : 0);
}
// the plan of a THROUGH window (a compact rim): one terrace, two for windows from the radius 20 (35 %), lying
// deep in the cavity (COMPACT.deep). Seen in the projection the rim around a through window is at least as
// wide as the tunnel is long (0.4 x the part's depth); terraces close to the throat keep it narrow at the top
// and the sides, and the inside of the tunnel shows below the window as a lit crescent (the thick lower rim
// of the references), so the window is large for its footprint.
Plan throughPlan(double r, double depth, core::Mulberry32& rnd) {
    const int steps = r < 4 ? 0 : r >= COMPACT.r2 && rnd() < COMPACT.p2 ? 2 : 1;
    return plan(r, depth, steps, rnd, 1, COMPACT.deep);
}

// General packing. opts:
//   solid(x, y)  -> the part has rock at (x, y) with enough margin for an outline point
//   core(x, y)   -> a grid cell centre counts as part of the part (candidate centres)
//   holes        existing cuts to keep away from: [{ cx, cy, rx, ry, rot }]
//   salt         RNG stream of this part
//   tafoni       null or { density, rMax, through, depth: [min, max], levels, elong: [min, max],
//                orient: 'flow' | 'rib', jitter, margin, gateBase, segments, tries }   (density ~ cut area
//                share)
//   rib          minimum material width between cuts (default RIB)
//   grooves      { density, depth: [min, max] }
//   windows      null or { density, rMin, rMax, cap: [min, max], gap: [min, max], margin, elong: [min, max],
//   jitter,
//                gateBase }: large through windows placed first (see below)
//   mask(x, y)   -> fast approximate test of the part (e.g. its traced node mask) for sizing the windows;
//                default solid
std::vector<Hole> build(const layout::Layout& L, const BuildOptions& opts) {
    const layout::Params& P = L.P;
    core::Mulberry32 rnd(jsm::toUint32(L.seed * 2246822519.0) ^ jsm::toUint32(opts.salt));
    const auto flowAt = [&L](double x) {
        const std::size_t i = static_cast<std::size_t>(clamp(jsm::round(x), 0, L.NX - 1));
        return jsm::atan2(L.flowSin[i], L.flowCos[i]);
    };
    const auto ribAngle = [&](double x) {
        return clamp(flowAt(x) + (STEEPEN - 1) * P.flowAngle * jsm::PI / 180, -1.3, 1.3);
    };
    const double hd = clamp(P.holeDensity / 0.45, 0, 3), rib = opts.rib.value_or(RIB);
    const std::optional<WindowOptions>& Wn = opts.windows;
    const double reach = std::max(rib, Wn ? Wn->gap[1] / 2 : 0.0);

    std::vector<double> cells;
    for (double x = std::floor(L.x0 / CELL) * CELL + CELL / 2; x < L.x1; x += CELL) {
        const double top = L.topC[static_cast<std::size_t>(clamp(jsm::round(x), 0, L.NX - 1))];
        for (double y = top + CELL / 2; y < L.G; y += CELL) {
            if (opts.core(x, y)) {
                cells.push_back(x);
                cells.push_back(y);
            }
        }
    }
    if (cells.empty()) {
        return {};
    }
    const double area = static_cast<double>(cells.size()) / 2 * CELL * CELL;

    // spatial hash of all cuts (existing holes + new ones): per cell the indices into `cuts`, in insertion
    // order
    const double GRID = 64; // G of the reference
    std::vector<SweptEllipse> cuts;
    std::unordered_map<double, std::vector<std::size_t>> grid;
    const auto span = [&](const SweptEllipse& e, const auto& f) {
        const double r = std::max(e.rx, e.ry) + reach;
        const double i1 = std::floor((e.cx + r + std::max(0.0, e.sx)) / GRID);
        const double j1 = std::floor((e.cy + r + std::max(0.0, e.sy)) / GRID);
        for (double i = std::floor((e.cx - r + std::min(0.0, e.sx)) / GRID); i <= i1; i++) {
            for (double j = std::floor((e.cy - r + std::min(0.0, e.sy)) / GRID); j <= j1; j++) {
                f(i * 100003 + j);
            }
        }
    };
    const auto insert = [&](const SweptEllipse& e) {
        const std::size_t id = cuts.size();
        cuts.push_back(e);
        span(e, [&](double k) { grid[k].push_back(id); });
    };
    // free of the reference: no other cut is closer than the gap (default: the rib width)
    const auto isFree = [&](const SweptEllipse& e, std::optional<double> gap = std::nullopt) {
        bool ok = true;
        span(e, [&](double k) {
            const auto l = grid.find(k);
            if (ok && l != grid.end()) {
                for (const std::size_t o : l->second) {
                    if (tooClose(e, cuts[o], gap.value_or(rib))) {
                        ok = false;
                        break;
                    }
                }
            }
        });
        return ok;
    };
    const auto fits = [&](const SweptEllipse& e, double margin) {
        if (!opts.solid(e.cx, e.cy)) {
            return false;
        }
        for (const double s : SWEEP_S) {
            if (s != 0 && !truthy(e.sx) && !truthy(e.sy)) {
                break;
            }
            for (int k = 0; k < 16; k++) {
                const std::array<double, 2> p = point(e, k / 16.0 * jsm::PI * 2, margin, s);
                if (!opts.solid(p[0], p[1])) {
                    return false;
                }
            }
        }
        return true;
    };
    for (const SweptEllipse& h : opts.holes) {
        insert(ell(h.cx, h.cy, h.rx, h.ry, h.rot, h.sx, h.sy));
    }
    const std::array<double, 2> sweep = opts.sweep ? *opts.sweep : std::array<double, 2>{0, 0.4};
    const double partDepth = orElse(opts.partDepth, 60);
    const auto pick = [&]() -> std::array<double, 2> {
        const std::size_t c =
            2 * static_cast<std::size_t>(std::floor(rnd() * static_cast<double>(cells.size()) / 2));
        const double x = cells[c] + (rnd() - 0.5) * CELL;
        const double y = cells[c + 1] + (rnd() - 0.5) * CELL;
        return {x, y};
    };
    const auto swarm = [&L](double x, double y, double s) {
        return core::perlin(x / 170, y / 170, L.seed + s) +
               0.35 * core::perlin(x / 60, y / 60, L.seed + s + 1);
    };
    std::vector<Hole> out;

    // WINDOWS: large through windows first, every one as large as the local space allows (the STRUT LATTICE).
    // A candidate gets its shape (elongation along the ribs, a size cap, its strut width `gap` and the random
    // numbers of its funnel) and is then sized by bisection: the largest window whose footprint (the outline
    // of its outermost step, centred on the candidate) keeps `margin` from the part's outline and `gap` from
    // every other cut (compact rims, see throughPlan). The rock left between the windows reads as struts
    // along the rib direction; the tafoni and grooves below fill the rest.
    if (Wn) {
        const PointTest& test = opts.mask ? opts.mask : opts.solid;
        const double G = L.G;
        // dense samples (about 4 units apart) of the swept outline grown by margin
        const auto fitsFast = [&](const SweptEllipse& e, double margin) {
            const double a = e.rx + margin, b = e.ry + margin,
                         n = std::max(16.0, std::ceil(jsm::PI * (a + b) / 4));
            for (const double s : {0.0, 1 / 3.0, 2 / 3.0, 1.0}) {
                for (double k = 0; k < n; k++) {
                    const std::array<double, 2> p = point(e, k / n * jsm::PI * 2, margin, s);
                    if (p[1] > G - margin || !test(p[0], p[1])) {
                        return false;
                    }
                }
            }
            return true;
        };
        const double tries = jsm::round(Wn->density * hd * area / (jsm::PI * Wn->rMin * Wn->rMin));
        for (double t = 0; t < tries; t++) {
            const std::array<double, 2> xy = pick();
            const double x = xy[0], y = xy[1];
            const double gate = rnd();
            if (gate > Wn->gateBase + (1 - Wn->gateBase) * smoothstep(-0.2, 0.35, swarm(x, y, 53))) {
                continue;
            }
            const double el = between(Wn->elong, rnd());
            const double rot = ribAngle(x) + (rnd() - 0.5) * Wn->jitter;
            const double cap = Wn->rMax * between(Wn->cap, rnd());
            const double gap = between(Wn->gap, rnd());
            const std::uint32_t seed = jsm::toUint32(rnd() * 4294967296.0);
            if (cap < Wn->rMin) {
                continue;
            }
            // the funnel of the window with the equivalent radius r (same random numbers for every r)
            const auto make = [&](double r, bool rings) {
                core::Mulberry32 sub(seed);
                const double rx = r * std::sqrt(el), ry = r / std::sqrt(el);
                const Plan Pl = throughPlan(ry, partDepth, sub);
                const double lift = Pl.depths[0] / 2;
                return funnelParts(x - sweep[0] * lift, y - sweep[1] * lift, rx, ry, rot, Pl, sweep, rings);
            };
            const auto ok = [&](double r) {
                const Funnel f = make(r, false);
                return fitsFast(f.outer, Wn->margin) && isFree(f.outer, gap);
            };
            if (!ok(Wn->rMin)) {
                continue;
            }
            double lo = Wn->rMin, hi = cap;
            if (ok(hi)) {
                lo = hi;
            } else {
                for (int k = 0; k < 6; k++) {
                    const double m = (lo + hi) / 2;
                    if (ok(m)) {
                        lo = m;
                    } else {
                        hi = m;
                    }
                }
            }
            Funnel f = make(lo, true);
            if (!fits(f.outer, Wn->margin)) {
                continue; // exact check against the layout
            }
            insert(f.outer);
            out.push_back(
                Hole{HoleKind::Hole, true, std::nullopt, std::move(f.ring), std::move(f.rim), std::nullopt});
        }
    }

    // tafoni (packed from larger to smaller)
    if (opts.tafoni) {
        const TafoniOptions& T = *opts.tafoni;
        const std::vector<double> levels = T.levels ? *T.levels : std::vector<double>{1, 0.7, 0.5};
        for (const double lv : levels) {
            const double r = T.rMax * lv;
            const double tries = jsm::round(T.density * hd * area / (jsm::PI * r * r) * orElse(T.tries, 2));
            const std::array<double, 2> elong = T.elong ? *T.elong : std::array<double, 2>{1.3, 2.2};
            const double jit = T.jitter.value_or(0.6), base = orElse(T.gateBase, 0);
            for (double t = 0; t < tries; t++) {
                const std::array<double, 2> xy = pick();
                const double x = xy[0], y = xy[1];
                const double gate = rnd();
                if (gate > base + (1 - base) * smoothstep(-0.2, 0.35, swarm(x, y, 91))) {
                    continue;
                }
                const double el = between(elong, rnd()), rx = r * std::sqrt(el), ry = r / std::sqrt(el);
                const double rot = (T.orient == Orient::Rib ? ribAngle(x) : flowAt(x)) + (rnd() - 0.5) * jit;
                // larger windows are more often through (a small through window would show mostly its tunnel
                // floor)
                const bool through =
                    rnd() < T.through * (truthy(T.throughSize) ? std::min(1.0, ry / T.throughSize) : 1);
                const double depth = through ? partDepth : between(T.depth, rnd());
                Plan Pl;
                if (through) {
                    Pl = throughPlan(ry, depth, rnd);
                } else {
                    const int steps = rimSteps(ry, rnd);
                    Pl = plan(ry, depth, steps, rnd, 1.6);
                }
                const SweptEllipse outer = funnelParts(x, y, rx, ry, rot, Pl, sweep, false).outer;
                if (!isFree(outer) || !fits(outer, T.margin.value_or(3))) {
                    continue;
                }
                Funnel f = funnelParts(x, y, rx, ry, rot, Pl, sweep, true);
                insert(f.outer);
                out.push_back(Hole{HoleKind::Hole, through,
                                   through ? std::nullopt : std::optional<double>(r2(depth)),
                                   std::move(f.ring), std::move(f.rim), std::nullopt});
            }
        }
    }

    // grooves (a groove that does not fit is retried shorter)
    const GrooveOptions& Gv = opts.grooves;
    const double tries = jsm::round(Gv.density * hd * area / 500);
    for (double t = 0; t < tries; t++) {
        const std::array<double, 2> xy = pick();
        const double x = xy[0], y = xy[1];
        const double gate = rnd();
        if (gate > smoothstep(-0.25, 0.3, swarm(x, y, 77))) {
            continue;
        }
        const double len1 = rnd();
        const double len2 = rnd();
        double len = 40 + 70 * len1 * len2;
        double wid = 5 + 5 * rnd();
        const double bend = (rnd() - 0.5) * 0.24;
        const double rot = ribAngle(x) + (rnd() - 0.5) * 0.3;
        const double depth = r2(between(Gv.depth, rnd()));
        std::optional<SweptEllipse> e;
        for (; len >= 22; len *= 0.6) {
            wid = std::max(wid, len * 0.3); // short grooves are wider: pits, not scratches
            const SweptEllipse c = ell(x, y, len / 2, wid / 2 + std::abs(bend) * len / 4,
                                       rot); // bounding ellipse of the bent lens
            if (fits(c, 2)) {
                e = c;
                break;
            }
        }
        if (!e || !isFree(*e)) {
            continue;
        }
        insert(*e);
        Hole groove;
        groove.kind = HoleKind::Groove;
        groove.through = false;
        groove.depth = depth;
        groove.ring = grooveRing(x, y, len / 2, wid / 2, rot, bend, 48);
        for (double& v : groove.ring) {
            v = r2(v);
        }
        out.push_back(std::move(groove));
    }
    return out;
}

// the body: the lattice (dense voids along the ribs) + a few grooves between the layout's tafoni
// (tafoni sizes are window radii: a funnel's rim steps and its tunnel floor come on top)
std::vector<Hole> forBody(const layout::Layout& L, const BodyOptions& opts) {
    const double band = opts.band.value_or(22);
    const auto depthAt = [&L](double x, double y) { return layout::depthAt(L, x, y); };
    BuildOptions b;
    b.salt = 0x7a3c5;
    b.holes = opts.holes;
    b.rib = LATTICE.rib;
    b.sweep = opts.sweep;
    b.partDepth = opts.partDepth;
    b.core = [&opts, depthAt, band](double x, double y) {
        return depthAt(x, y) >= band + LATTICE.rim + 2 && !(opts.avoid && opts.avoid(x, y));
    };
    b.solid = [&opts, depthAt, band](double x, double y) {
        return depthAt(x, y) >= band + 2 && !(opts.avoid && opts.avoid(x, y));
    };
    const LatticeTable::Tafoni& lt = LATTICE.tafoni;
    TafoniOptions tafoni; // Object.assign({ margin: LATTICE.rim }, LATTICE.tafoni)
    tafoni.margin = LATTICE.rim;
    tafoni.density = lt.density;
    tafoni.rMax = lt.rMax;
    tafoni.levels = std::vector<double>(lt.levels.begin(), lt.levels.end());
    tafoni.elong = lt.elong;
    tafoni.orient = lt.orient;
    tafoni.jitter = lt.jitter;
    tafoni.gateBase = lt.gateBase;
    tafoni.through = lt.through;
    tafoni.throughSize = lt.throughSize;
    tafoni.depth = lt.depth;
    tafoni.tries = lt.tries;
    b.tafoni = std::move(tafoni);
    b.grooves = LATTICE.grooves;
    if (opts.windows) {
        b.windows = LATTICE.windows;
    }
    if (opts.mask && opts.avoid) {
        b.mask = [&opts](double x, double y) { return opts.mask(x, y) && !opts.avoid(x, y); };
    } else {
        b.mask = opts.mask;
    }
    return build(L, b);
}

// the recess (gallery back walls): its own tafoni and grooves; its openings are air in the layout
std::vector<Hole> forRecess(const layout::Layout& L, const RecessOptions& opts) {
    const auto back = [&L](double x, double y) { return layout::regionAt(L, x, y) == layout::Region::Back; };
    BuildOptions b;
    b.salt = 0x3e91d;
    b.sweep = opts.sweep;
    b.partDepth = opts.partDepth;
    b.core = back;
    b.solid = back;
    TafoniOptions tafoni;
    tafoni.density = 0.35;
    tafoni.rMax = 15;
    tafoni.elong = std::array<double, 2>{1.05, 1.6};
    tafoni.through = 0.55;
    tafoni.depth = {8, 20};
    b.tafoni = std::move(tafoni);
    b.grooves = {0.8, {4, 9}};
    return build(L, b);
}
} // namespace prkos::terrain::ribs
