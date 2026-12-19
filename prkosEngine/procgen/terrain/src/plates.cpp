// Port of src/plates.js (Rock.plates). Keep the order of floating-point operations and of the random
// draws: see DETERMINISM.md. The closures of the reference's `build` are the member functions of Builder.
// (`pieces` of the reference is not ported: nothing calls it.)
#include "prkos/procgen/terrain/plates.hpp"

#include "prkos/procgen/terrain/parallel.hpp"

#include "prkos/procgen/terrain/trace.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace prkos::terrain::plates {
namespace {
using core::clamp;
using core::lerp;
using core::Mulberry32;
using core::r2;
using core::smoothstep;

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

/// A function of x: an edge of a bed (`top(x)`, `bot(x)` in the reference).
using Fn = std::function<double(double)>;
using Pt = std::array<double, 2>;
using Shear = std::optional<std::array<double, 4>>;

// JavaScript truthiness of a number: `v || fallback` and `if (v)` take every number but 0 and NaN.
bool truthy(double v) {
    return v != 0 && !std::isnan(v);
}
// `v || fallback`
double orElse(double v, double fallback) {
    return truthy(v) ? v : fallback;
}
// `Math.min` / `Math.max` with three arguments
double min3(double a, double b, double c) {
    return std::min(std::min(a, b), c);
}
double max3(double a, double b, double c) {
    return std::max(std::max(a, b), c);
}
void push(Ring& p, double x, double y) {
    p.push_back(x);
    p.push_back(y);
}

// `Math.hypot` with three arguments. The reference engine (SpiderMonkey) sums the squares scaled by
// the largest magnitude seen so far; only the call with two arguments goes through the routine behind
// jsm::hypot. The result is not always the correctly rounded one, so the steps are kept as they are.
void hypotStep(double& scale, double& sumsq, double x) {
    const double xabs = std::abs(x);
    if (scale < xabs) {
        sumsq = 1 + sumsq * (scale / xabs) * (scale / xabs);
        scale = xabs;
    } else if (scale != 0) {
        sumsq += (xabs / scale) * (xabs / scale);
    }
}
double hypot3(double x, double y, double z) {
    if (std::isinf(x) || std::isinf(y) || std::isinf(z)) {
        return INF;
    }
    if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {
        return NaN;
    }
    double scale = 0, sumsq = 1;
    hypotStep(scale, sumsq, x);
    hypotStep(scale, sumsq, y);
    hypotStep(scale, sumsq, z);
    return scale * std::sqrt(sumsq);
}
// `normal.map(v => Math.round(v * 1000) / 1000)`
std::array<double, 3> roundNormal(const std::array<double, 3>& n) {
    return {jsm::round(n[0] * 1000) / 1000, jsm::round(n[1] * 1000) / 1000, jsm::round(n[2] * 1000) / 1000};
}
// `ring.map(r2)`
Ring roundRing(const Ring& ring) {
    Ring out(ring.size());
    for (std::size_t i = 0; i < ring.size(); i++) {
        out[i] = r2(ring[i]);
    }
    return out;
}

// bevel radius of the front edges per kind (`RELIEF`)
double reliefOf(PlateKind kind) {
    return kind == PlateKind::Talus ? 3.5 : 2.5;
}
constexpr double RAISED_P = 0.16; // chance of a raised plate on a slab

// Irregular plate polygon, clockwise on screen (top edge left -> right, solid below it).
//   [x0, x1]  ends of the top edge, top(x) = top edge, bot(x) = bottom edge (bot > top + 2)
//   o.skL/skR x offset of the bottom end points (slanted joints), o.ch = chamfers [tl, tr, br, bl]
//   o.roughTop / o.roughBot = jitter amplitude of the edges, o.chips = chance of a chipped spot
//   per top-edge vertex, o.seg = edge subdivision length
// (every member is read with `|| default` in the reference: 0 = the default)
struct PlateRingOptions {
    double seg = 0; // default 7
    double skL = 0, skR = 0;
    std::optional<std::array<double, 4>> ch; // default [1, 1, 1, 1]
    double roughTop = 0, roughBot = 0, chips = 0;
};
Ring plateRing(Mulberry32& rnd, double x0, double x1, const Fn& top, const Fn& bot,
               const PlateRingOptions& o) {
    const double seg = orElse(o.seg, 7), w = x1 - x0;
    const double skL = orElse(o.skL, 0), skR = orElse(o.skR, 0);
    const double tL = bot(x0 + skL) - top(x0), tR = bot(x1 + skR) - top(x1);
    std::array<double, 4> c = o.ch ? *o.ch : std::array<double, 4>{1, 1, 1, 1};
    for (int k = 0; k < 4; k++) {
        c[k] = std::max(0.0, min3(c[k], w * 0.3, (k == 0 || k == 3 ? tL : tR) * 0.45));
    }
    Ring p;
    // interior points of an edge, xa -> xb
    const auto edge = [&](double xa, double xb, const Fn& f, double rough, double chips, double dir) {
        const int n = static_cast<int>(std::max(1.0, std::ceil(std::abs(xb - xa) / seg)));
        for (int k = 1; k < n; k++) {
            const double x = lerp(xa, xb, static_cast<double>(k) / n);
            const double fx = f(x);
            double y = fx + (rnd() - 0.5) * rough;
            if (truthy(chips) && rnd() < chips) {
                y += dir * (0.8 + 1.7 * rnd());
            }
            push(p, x, y);
        }
    };
    // top edge
    push(p, x0 + c[0], top(x0 + c[0]));
    edge(x0 + c[0], x1 - c[1], top, orElse(o.roughTop, 0), orElse(o.chips, 0), 1);
    push(p, x1 - c[1], top(x1 - c[1]));
    // right end
    push(p, x1, top(x1) + c[1]);
    const double xr = x1 + skR;
    push(p, xr, bot(xr) - c[2]);
    push(p, xr - c[2], bot(xr - c[2]));
    // bottom edge (right -> left)
    const double xl = x0 + skL;
    edge(xr - c[2], xl + c[3], bot, orElse(o.roughBot, 0), 0, 0);
    push(p, xl + c[3], bot(xl + c[3]));
    push(p, xl, bot(xl) - c[3]);
    // left end
    push(p, x0, top(x0) + c[0]);
    return p;
}
// (`spread != null ? spread : 1` of the reference: the default argument)
std::array<double, 3> tiltedNormal(Mulberry32& rnd, double up, double spread = 1) {
    const double sp = spread;
    const double nx = (rnd() - 0.5) * 0.24 * sp;
    const double ny = -(up + 0.18 * sp * rnd());
    const double l = hypot3(nx, ny, 1);
    return {nx / l, ny / l, 1 / l};
}
// CRACKS of a bed over [x0, x1]: positions about lo..hi apart (plus forced ones), each a slanted line
// with a kink, as offsets per unit of bed height (applied by flakeRings). dir = SHINGLE direction: most
// cracks lean the same way (30..55 degrees from the vertical, like the flakes of the references; a few
// lean the other way); without dir (0) they lean either way.
struct Crack {
    double x{}, slant{}, kink{}, kt{}, ch{};
    double gap{}; // OchreV1: the crack opens to this width (each flake's end recedes by half); 0 = closed
};
std::vector<Crack> cracks(Mulberry32& rnd, double x0, double x1, double lo, double hi,
                          const std::vector<double>& forced, double dir) {
    std::vector<double> xs;
    for (double x = x0 + lo * (0.6 + 0.4 * rnd()); x < x1 - lo * 0.7; x += lo + (hi - lo) * rnd()) {
        xs.push_back(x);
    }
    for (const double f : forced) {
        for (int k = static_cast<int>(xs.size()) - 1; k >= 0; k--) {
            if (std::abs(xs[static_cast<std::size_t>(k)] - f) < lo * 0.7) {
                xs.erase(xs.begin() + k);
            }
        }
        if (f > x0 + 6 && f < x1 - 6) {
            xs.push_back(f);
        }
    }
    std::stable_sort(xs.begin(), xs.end());
    const auto slant = [&]() {
        if (truthy(dir)) {
            const bool with = rnd() < 0.85;
            return with ? dir * (0.6 + 0.8 * rnd()) : -dir * (0.25 + 0.4 * rnd());
        }
        return (rnd() - 0.5) * 1.6;
    };
    std::vector<Crack> out;
    out.reserve(xs.size());
    for (const double x : xs) {
        Crack c;
        c.x = x;
        c.slant = slant();
        c.kink = (rnd() - 0.5) * 5;
        c.kt = 0.3 + 0.4 * rnd();
        c.ch = 0.6 + 1.6 * rnd();
        out.push_back(c);
    }
    return out;
}
// shear of a crack across the top face (see SHEAR): against the lean on the front, |k| = 0.6 .. 1.1 * kC
// (kt in 0.3 .. 0.7, the crack's own random kink position: no extra random numbers)
double crackShear(double slant, double kt, double kC) {
    return truthy(kC) ? (slant >= 0 ? -1.0 : 1.0) * kC * (0.6 + 0.5 * clamp((kt - 0.3) / 0.4, 0, 1)) : 0.0;
}
// Chaikin corner cutting of an open polyline [[x, y], ...] (end points kept): `n` passes round its corners
std::vector<Pt> chaikin(std::vector<Pt> q, int n) {
    for (int it = 0; it < n; it++) {
        std::vector<Pt> r{q[0]};
        for (std::size_t i = 0; i + 1 < q.size(); i++) {
            const Pt a = q[i], b = q[i + 1];
            if (i > 0) {
                r.push_back({0.75 * a[0] + 0.25 * b[0], 0.75 * a[1] + 0.25 * b[1]});
            }
            if (i + 2 < q.size()) {
                r.push_back({0.25 * a[0] + 0.75 * b[0], 0.25 * a[1] + 0.75 * b[1]});
            }
        }
        r.push_back(q.back());
        q = std::move(r);
    }
    return q;
}
// FLAKES of a bed: polygons between consecutive cracks, top(x) / bot(x) = edges of the bed over [x0, x1].
// Bed ends get a broken end: endL / endR = slant of the end per unit of height (> 0 at the left end =
// the top overhangs). Shear of the back outline (see SHEAR): kL / kR at the ends (kL > 0, kR < 0 =
// receding inwards), about kCrack at the cracks, against the lean of the crack on the front.
// roundL / roundR (> 0): the bed end is a worn NOSE instead of a chamfered, straight cut: its top corner is
// rounded over about that length of the top edge, the end runs down in a curve and turns into the bottom
// edge (roundB x the radius along the bottom; roundB = 0 keeps the bottom corner, e.g. a bed on the ground).
// Returns [{ ring, x0, x1, shear }], clockwise (solid on the right).
// (the optional members are read with `!= null` in the reference, the others with `|| default`)
struct FlakeOptions {
    double seg = 0;                      // default 7
    double maxOff = 0;                   // default 18
    std::optional<double> endL, endR;    // default 0.35, -0.35
    std::optional<double> endCh, endChR; // default 1.5; endChR defaults to endCh
    double kL = 0, kR = 0, kCrack = 0;
    double roundL = 0, roundR = 0;
    std::optional<double> roundB;   // default 0.6
    std::optional<double> roughBot; // default 1.2
};
struct Flake {
    Ring ring;
    double x0{}, x1{};
    Shear shear;
    double b0{}, b1{}; // x of the bottom ends of its two lines (where the bed below meets them)
};
// a crack line from the top to the bottom: top point, kink, bottom point; chamfer, shear and gap (Crack::gap)
struct CrackLine {
    std::array<Pt, 3> p{};
    double ch{}, k{}, gap{};
};
std::vector<Flake> flakeRings(Mulberry32& rnd, double x0, double x1, const Fn& top, const Fn& bot,
                              const std::vector<Crack>& cr, const FlakeOptions& o) {
    const double seg = orElse(o.seg, 7), maxOff = orElse(o.maxOff, 18);
    std::vector<CrackLine> lines;
    const auto line = [&](double x, double slant, double kink, double kt, double ch, double k,
                          double gap) { // at x
        const double h = std::max(1.0, bot(x) - top(x)), off = clamp(slant * h, -maxOff, maxOff);
        const double xm = x + off * kt + kink, xb = x + off;
        CrackLine l;
        l.p = {{{x, top(x)}, {xm, lerp(top(xm), bot(xm), kt)}, {xb, bot(xb)}}};
        l.ch = ch;
        l.k = k;
        l.gap = gap;
        return l;
    };
    // bed ends: a large chamfer of the top corner (the top face recedes diagonally instead of ending in a
    // vertical edge - under the oblique projection the side of a top face is vertical)
    const double kC = orElse(o.kCrack, 0);
    lines.push_back(line(x0, o.endL ? *o.endL : 0.35, 0, 0.5, o.endCh ? *o.endCh : 1.5, orElse(o.kL, 0), 0));
    for (const Crack& c : cr) {
        if (c.x > x0 + 4 && c.x < x1 - 4) {
            lines.push_back(line(c.x, c.slant, c.kink, c.kt, c.ch, crackShear(c.slant, c.kt, kC), c.gap));
        }
    }
    const CrackLine end = line(x1, o.endR ? *o.endR : -0.35, 0, 0.5,
                               o.endChR  ? *o.endChR
                               : o.endCh ? *o.endCh
                                         : 1.5,
                               orElse(o.kR, 0), 0);
    // drop cracks that would cross their left neighbour (or the right end): every line stays right of the
    // previous one
    const auto ok = [](const CrackLine& A, const CrackLine& B) {
        return B.p[0][0] > A.p[0][0] + 4 && B.p[1][0] > A.p[1][0] + 2 && B.p[2][0] > A.p[2][0] + 2;
    };
    for (std::size_t k = 1; k < lines.size();) {
        if (!ok(lines[k - 1], lines[k])) {
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(k));
        } else {
            k++;
        }
    }
    while (lines.size() > 1 && !ok(lines.back(), end)) {
        lines.pop_back();
    }
    lines.push_back(end);
    std::vector<Flake> out;
    const double roundB = o.roundB ? *o.roundB : 0.6;
    for (std::size_t k = 0; k + 1 < lines.size(); k++) {
        const CrackLine& A = lines[k];
        const CrackLine& B = lines[k + 1];
        Ring p;
        const double ta = A.p[0][0], tb = B.p[0][0], ba = A.p[2][0], bb = B.p[2][0];
        if (tb - ta < 3 || bb - ba < 1) {
            continue;
        }
        const double hA = bot(ta) - top(ta), hB = bot(tb) - top(tb);
        // chipped top corners
        const double cA = min3(orElse(A.ch, 1.5), (tb - ta) * 0.3, hA * 0.6);
        const double cB = min3(orElse(B.ch, 1.5), (tb - ta) * 0.3, hB * 0.6);
        // worn noses at the bed ends (roundL / roundR): the end polyline (top corner, kink, bottom corner)
        // rounded
        const double RA = k == 0 && truthy(o.roundL) ? min3(o.roundL, (tb - ta) * 0.3, hA * 0.9) : 0;
        const double RB =
            k + 2 == lines.size() && truthy(o.roundR) ? min3(o.roundR, (tb - ta) * 0.3, hB * 0.9) : 0;
        const double bA = truthy(RA) ? std::min(RA * roundB, (bb - ba) * 0.25) : 0;
        const double bB = truthy(RB) ? std::min(RB * roundB, (bb - ba) * 0.25) : 0;
        const double sA = truthy(RA) ? RA : cA, sB = truthy(RB) ? RB : cB;
        // (an open crack: both flakes recede from its line by half its gap; the points of the bottom edge
        // stay, they lie more than seg / 2 from the line)
        const double gA = A.gap / 2, gB = B.gap / 2;
        push(p, ta + sA + gA, top(ta + sA));
        {
            const int n = static_cast<int>(std::ceil((tb - ta) / seg));
            for (int i = 1; i < n; i++) {
                const double x = lerp(ta, tb, static_cast<double>(i) / n);
                if (x > ta + sA + gA && x < tb - sB - gB) {
                    push(p, x, top(x));
                }
            }
        }
        if (truthy(RB)) {
            std::vector<Pt> e{{tb - RB, top(tb - RB)}, {tb, top(tb)}, B.p[1], B.p[2]};
            if (bB > 0.5) {
                e.push_back({bb - bB, bot(bb - bB)});
            }
            for (const Pt& q : chaikin(std::move(e), 3)) {
                push(p, q[0], q[1]);
            }
        } else {
            push(p, tb - cB - gB, top(tb - cB));
            push(p, tb - gB, top(tb) + cB);
            push(p, B.p[1][0] - gB, B.p[1][1]);
            push(p, B.p[2][0] - gB, B.p[2][1]);
        }
        const double rough = o.roughBot ? *o.roughBot : 1.2;
        // a piece broken off below: a shallow rounded bite over 3..5 vertices (a notch of a few vertices
        // read as a saw tooth)
        double chip = 0, chipN = 0, chipD = 0;
        {
            const int n = static_cast<int>(std::ceil((bb - ba) / seg));
            for (int i = n - 1; i > 0; i--) {
                const double x = lerp(ba, bb, static_cast<double>(i) / n);
                if (x >= bb - bB || x <= ba + bA) {
                    continue;
                }
                const double yBot = bot(x);
                double y = yBot + (rnd() - 0.5) * rough;
                if (truthy(rough) && !truthy(chip) && rnd() < 0.08) {
                    chipN = chip = 3 + std::floor(rnd() * 3);
                    chipD = 1.5 + 3 * rnd();
                }
                if (truthy(chip)) {
                    y -= std::min(0.35 * (bot(x) - top(x)), chipD * jsm::sin(jsm::PI * chip / (chipN + 1)));
                    chip--;
                }
                push(p, x, std::max(top(x) + 1.5, y));
            }
        }
        if (truthy(RA)) {
            std::vector<Pt> e;
            if (bA > 0.5) {
                e.push_back({ba + bA, bot(ba + bA)});
            }
            e.push_back(A.p[2]);
            e.push_back(A.p[1]);
            e.push_back({ta, top(ta)});
            e.push_back({ta + RA, top(ta + RA)});
            e = chaikin(std::move(e), 3);
            for (std::size_t i = 0; i + 1 < e.size(); i++) { // (the last point is the ring's first)
                push(p, e[i][0], e[i][1]);
            }
        } else {
            push(p, A.p[2][0] + gA, A.p[2][1]);
            push(p, A.p[1][0] + gA, A.p[1][1]);
            push(p, ta + gA, top(ta) + cA);
        }
        Flake f;
        f.ring = std::move(p);
        f.x0 = ta;
        f.x1 = tb;
        f.b0 = ba;
        f.b1 = bb;
        if (truthy(A.k) || truthy(B.k)) {
            f.shear = {{ta, A.k, tb, B.k}};
        }
        out.push_back(std::move(f));
    }
    return out;
}
// Sutherland-Hodgman: keep the part of ring r with a * x + b * y + c >= 0
Ring clipHalf(const Ring& r, double a, double b, double c) {
    Ring out;
    const std::size_t n = r.size();
    for (std::size_t i = 0; i < n; i += 2) {
        const std::size_t j = (i + 2) % n;
        const double x = r[i], y = r[i + 1], x1 = r[j], y1 = r[j + 1];
        const double d0 = a * x + b * y + c, d1 = a * x1 + b * y1 + c;
        if (d0 >= 0) {
            push(out, x, y);
        }
        if ((d0 >= 0) != (d1 >= 0)) {
            const double t = d0 / (d0 - d1);
            push(out, lerp(x, x1, t), lerp(y, y1, t));
        }
    }
    return out;
}
double polyArea(const Ring& r) {
    double a = 0;
    for (std::size_t i = 0, n = r.size(); i < n; i += 2) {
        const std::size_t j = (i + 2) % n;
        a += r[i] * r[j + 1] - r[j] * r[i + 1];
    }
    return a / 2;
}

// piecewise linear random profile over [a, b]: f(x) in [1 - amp, 1 + amp], control points every ~step
struct Profile {
    std::vector<double> xs, vs;
    double operator()(double x) const {
        if (x <= xs[0]) {
            return vs[0];
        }
        for (std::size_t k = 1; k < xs.size(); k++) {
            if (x <= xs[k]) {
                return lerp(vs[k - 1], vs[k], (x - xs[k - 1]) / std::max(1e-6, xs[k] - xs[k - 1]));
            }
        }
        return vs.back();
    }
};
Profile profile(Mulberry32& rnd, double a, double b, double step, double amp) {
    Profile f;
    for (double x = a;; x += step * (0.7 + 0.6 * rnd())) {
        f.xs.push_back(std::min(x, b));
        f.vs.push_back(1 + (rnd() * 2 - 1) * amp);
        if (x >= b) {
            break;
        }
    }
    if (f.xs.size() < 2) {
        f.xs.push_back(b);
        f.vs.push_back(1);
    }
    return f;
}

// ---------------------------------------------------------------- build
// end type of a run: 'free' (surface end / cliff), 'step' (neighbour lower), 'up' (neighbour higher),
// 'abut' (the same bed continues)
enum class End { Free, Step, Up, Abut };
// a run whose beds go down to the ground (buildBase)
struct BaseRun {
    double a{}, b{};
    Fn bot;
    double z{};
    End eL{}, eR{};
};
// a run with a second course under it (buildCourse); xa / xb = the ends of the slabs
struct CourseRun {
    double xL{}, xR{}, xa{}, xb{};
    Fn bot;
    double z{};
    End eL{}, eR{};
};
double onSlab(const layout::Plate& q, double x) {
    return q.ya + (q.yb - q.ya) * (x - q.xa) / std::max(1e-6, q.xb - q.xa);
}
// the cap style (see BEDS, PLATES): `Object.assign({}, BEDS, PLATES)` or BEDS
BedsTable capStyle(const layout::Layout& L, const BuildOptions& opts) {
    BedsTable B = opts.beds;
    if (L.P.capPlates >= 0.5) {
        B.cracks = opts.plates.cracks;
        B.joinStep = opts.plates.joinStep;
        B.lip = opts.plates.lip;
        B.under = opts.plates.under;
        B.course = opts.plates.course;
    }
    return B;
}

// ---------------------------------------------------------------- OchreV1 (OchreCapTable)
// a joint of the row above a lower bed: where two of its plates meet (x at its bottom), with the length of
// the shorter of them
struct Joint {
    double x{}, len{};
};
// the joints of a row of flakes: both ends of every flake, a shared crack once with the shorter length
void addJoints(std::vector<Joint>& joints, const Flake& f) {
    const double len = f.x1 - f.x0;
    for (const double x : {f.b0, f.b1}) {
        const auto same =
            std::find_if(joints.begin(), joints.end(), [x](const Joint& j) { return j.x == x; });
        if (same != joints.end()) {
            same->len = std::min(same->len, len);
        } else {
            joints.push_back({x, len});
        }
    }
}
// The point of [lo, hi] nearest to x (the left one of two as near) that keeps `share` x len from every joint
// above; NaN when there is none.
double staggered(double x, double lo, double hi, std::span<const Joint> above, double share) {
    const auto clear = [&](double p) {
        return std::none_of(above.begin(), above.end(),
                            [&](const Joint& j) { return std::abs(p - j.x) < share * j.len - 1e-9; });
    };
    if (!(lo <= hi)) {
        return NaN;
    }
    if (x >= lo && x <= hi && clear(x)) {
        return x;
    }
    double best = NaN;
    const auto consider = [&](double p) {
        if (p < lo || p > hi || !clear(p)) {
            return;
        }
        const double d = std::abs(p - x), e = std::abs(best - x);
        if (std::isnan(best) || d < e || (d == e && p < best)) {
            best = p;
        }
    };
    consider(lo);
    consider(hi);
    for (const Joint& j : above) {
        consider(j.x - share * j.len);
        consider(j.x + share * j.len);
    }
    return best;
}
// The cracks of a lower bed over [x0, x1] moved off the joints above. A crack with no room, or one that would
// leave a piece shorter than minPiece, is dropped: its piece joins the one before it.
std::vector<Crack> staggerCracks(const std::vector<Crack>& cr, double x0, double x1,
                                 std::span<const Joint> above, const OchreCapTable& T) {
    std::vector<Crack> out;
    double last = x0;
    for (Crack c : cr) {
        const double x = staggered(c.x, last + T.minPiece, x1 - T.minPiece, above, T.stagger);
        if (std::isnan(x)) {
            continue;
        }
        c.x = x;
        last = x;
        out.push_back(c);
    }
    return out;
}
// The end of a lower bed's segment that its length decided (not its support), moved off the joints above
// within [lo, b]; a remainder shorter than minPiece up to the bed's end b joins it.
double staggeredEnd(double x1, double lo, double b, std::span<const Joint> above, const OchreCapTable& T) {
    const double x = staggered(x1, lo, b, above, T.stagger);
    const double end = std::isnan(x) ? x1 : x;
    return b - end < T.minPiece ? b : end;
}
// a front ring over [xa, xb] from top(x) down to bot(x), sampled at most 3 apart, clockwise on screen
Ring spanRing(double xa, double xb, const Fn& top, const Fn& bot) {
    const int n = static_cast<int>(std::max(1.0, std::ceil((xb - xa) / 3)));
    Ring r;
    for (int i = 0; i <= n; i++) {
        const double x = lerp(xa, xb, static_cast<double>(i) / n);
        push(r, x, top(x));
    }
    for (int i = n; i >= 0; i--) {
        const double x = lerp(xa, xb, static_cast<double>(i) / n);
        push(r, x, std::max(top(x) + 1, bot(x)));
    }
    return r;
}
// the start or the end of a jump on a run of the cap: an end of a walkable line, with that line (none: a run
// end at a drop, standing in for the walkable lines in a build without them)
struct Jump {
    double x{};
    const Polyline* walk{};
};
// a plate of the cap as its joints, fills and jump edge need it
struct CapPiece {
    double x0{}, x1{}, b1{};     // the top x of its left and right line, the bottom x of the right one
    double z{}, k1{};            // its depth and the shear at its right end
    std::optional<double> clipY; // cut off above this y: its take-off plane
};
// a run of the cap, for the fill of its joint with the next run
struct CapRun {
    double xL{}, xR{}; // the ends of the bed
    Fn top, bot;
    double depth{};
    std::vector<CapPiece> pieces;
};
// a fill waiting for its draw order: it is added after the beds of its surface
struct Fill {
    Ring ring;
    double z{}, depth{};
    Shear shear;
};

// The state of one `build` call: the constants and closures at the top of the reference's function.
struct Builder {
    const layout::Layout& L;
    const BuildOptions& opts;
    const double py, dTop;
    const double capT, G;
    const BedsTable B;
    Mulberry32 rnd;
    Mulberry32 rndR; // raised plates (own stream)
    Mulberry32 rndC; // the second course (own stream: the other plates keep theirs)
    const double D0; // nominal depth of the walkable plate
    // a recessed lower bed stays in front of the body, also in the draw order (the scene groups depths in
    // steps of 3)
    const double zMaxBed;
    const double shingle; // crack lean: the top of a crack lies up-flow
    std::vector<Plate> plates;
    std::vector<std::array<double, 2>> fillSpans; // x ranges where the base is filled with bedding slabs
    const OchreCap* ochre;                        // the OchreV1 look of the cap; nullptr = Legacy
    std::vector<Joint> capJoints;                 // OchreV1: the joints of the cap of the surface being built

    Builder(const layout::Layout& layout, const BuildOptions& options)
        : L(layout), opts(options), py(orElse(options.py, 0.4)), dTop(options.dTop), capT(layout.P.capThick),
          G(layout.G), B(capStyle(layout, options)),
          rnd(jsm::toUint32(layout.seed * 2654435761.0) ^ 0x51a7eu),
          rndR(jsm::toUint32(layout.seed * 2654435761.0) ^ 0x2f9a1u),
          rndC(jsm::toUint32(layout.seed * 2654435761.0) ^ 0x3c0e5u), D0(dTop / py),
          zMaxBed(options.zBody ? *options.zBody - 2 : INF),
          shingle(orElse(layout.P.flowAngle, 0) <= 0 ? -1 : 1),
          ochre(options.ochre ? &*options.ochre : nullptr) {}

    // rock (or ground) in the layout at (x, y)
    bool solidAt(double x, double y) const {
        if (y >= G - 0.5) {
            return true;
        }
        const layout::Region c = layout::regionAt(L, x, y);
        return c == layout::Region::Front || c == layout::Region::Block;
    }
    // the lower beds: rock and not in a visual opening of the body (opts.open: the strut openings reach up
    // to the cap)
    bool solidLow(double x, double y) const {
        return opts.open ? solidAt(x, y) && !opts.open(x, y) : solidAt(x, y);
    }
    void add(PlateKind kind, double z, double depth, const Ring& ring, const std::array<double, 3>& normal,
             int surf, std::optional<double> sortZ, const Shear& shear) {
        double topY = INF;
        for (std::size_t i = 1; i < ring.size(); i += 2) {
            topY = std::min(topY, ring[i]);
        }
        Plate p;
        p.kind = kind;
        p.z = r2(z);
        p.depth = r2(depth);
        p.relief = reliefOf(kind);
        p.ring = roundRing(ring);
        p.normal = roundNormal(normal);
        p.topY = r2(topY);
        p.surf = surf;
        if (sortZ) {
            p.sortZ = r2(*sortZ);
        }
        if (shear && (truthy((*shear)[1]) || truthy((*shear)[3]))) {
            p.shear = {{r2((*shear)[0]), r2((*shear)[1]), r2((*shear)[2]), r2((*shear)[3])}};
        }
        plates.push_back(std::move(p));
    }

    // OchreV1: the cap rests on rock at x (`held` of buildCap for a bed between top and bot)
    bool heldBy(const Fn& top, const Fn& bot, double x) const {
        return solidAt(x, std::max(top(x) + 2, bot(x) - 2));
    }
    // OchreV1: a number in [0, 1) of channel k for x on surface S, from its identity, the index of the layout
    // slab under x and x measured from that slab's left end (the same in every piece of a level)
    double capNumber(const layout::Surface& S, double x, std::uint32_t k) const {
        std::size_t li = 0;
        while (li + 1 < S.plates.size() && x >= S.plates[li].xb) {
            li++;
        }
        const std::size_t si = static_cast<std::size_t>(S.si);
        const std::uint64_t id = si < ochre->surfaceIds.size() ? ochre->surfaceIds[si] : 0;
        const std::uint32_t seed = visual::detailSeed(ochre->seed, id, static_cast<std::uint32_t>(li), 0);
        return visual::U(seed, visual::latticeIndex(x - S.plates[li].xa), 0, k);
    }

    void buildBase(std::span<const BaseRun> runs, int si);
    void buildCourse(std::span<const CourseRun> runs, int si);
    void buildCap(const layout::Surface& S);
    void addFills(int si, std::span<const CapRun> runs, std::vector<Fill> fills, std::size_t firstPlate);
    void buildTalus();
};

// BASE beds of a group of neighbouring runs below the lowest level near the ground (see the call after the
// runs): runs = [{ a, b, bot, z, eL, eR }] left to right, touching. The beds are shared: each lies between
// two bedding lines (horizontal, waving by +-2.5) and runs on under the higher runs, cut only where a cap
// reaches down into it, so a terraced slope reads as one bedded rock and not as a separate column of beds
// under every terrace (a "spine"). The top bed under a cap starts at the cap's bottom; the last one reaches
// the ground. Each bed steps forwards from the one above it (80 % protrude).
void Builder::buildBase(std::span<const BaseRun> runs, int si) {
    const double X0 = runs.front().a, X1 = runs.back().b;
    const double gY = G;
    const auto runAt = [&](double x) -> const BaseRun& {
        for (const BaseRun& r : runs) {
            if (x <= r.b) {
                return r;
            }
        }
        return runs.back();
    };
    const auto cb = [&](double x) {
        x = clamp(x, X0, X1);
        return runAt(x).bot(x);
    };
    // near a step: the lower of the two caps
    const auto capBot = [&](double x) { return max3(cb(x - 6), cb(x), cb(x + 6)); };
    const auto zCap = [&](double x) { return runAt(clamp(x, X0, X1)).z; };
    // bedding lines = bed bottoms, from the highest cap bottom down: B.baseBeds = [thickness lo, hi, more per
    // bed downwards] (thin beds read as courses of masonry), waving by +-B.baseWave[0] over about
    // B.baseWave[1]; the last bed down to the ground
    double y = INF;
    for (double x = X0; x <= X1; x += 4) {
        y = std::min(y, capBot(x));
    }
    std::vector<Fn> bedBot;
    const std::array<double, 3>& BB = B.baseBeds;
    const std::array<double, 2>& BW = B.baseWave;
    for (int k = 0; k < 8; k++) {
        const double t = lerp(BB[0], BB[1], rnd()) + BB[2] * k;
        if (y + t >= G - 9 || k == 7) {
            bedBot.emplace_back([gY](double) { return gY + 2; });
            break;
        }
        y += t;
        const double yk = y, bw0 = BW[0];
        const Profile wave = profile(rnd, X0, X1, BW[1], 0.5);
        bedBot.emplace_back(
            [yk, wave, X0, X1, bw0](double x) { return yk + 2 * bw0 * (wave(clamp(x, X0, X1)) - 1); });
    }
    const int n = static_cast<int>(bedBot.size());
    // the bottom of the bed above where that bed is there, else the cap's bottom (a bed cut thinner than 5
    // by a cap is left out and the bed below reaches up to the cap: no gap)
    std::function<bool(int, double)> there;
    const std::function<double(int, double)> bedTop = [&](int j, double x) {
        return j && there(j - 1, x) ? bedBot[static_cast<std::size_t>(j - 1)](x) : capBot(x);
    };
    there = [&](int j, double x) { return bedBot[static_cast<std::size_t>(j)](x) - bedTop(j, x) >= 5; };
    // per bed: its segments [x0, x1, z] (the bed below steps forwards from them)
    std::vector<std::vector<std::array<double, 3>>> placed;
    // OchreV1: per bed the joints of its flakes; a bed staggers its own off those of the bed above it (the
    // top bed off the cap's)
    std::vector<std::vector<Joint>> bedJoints(static_cast<std::size_t>(n));
    for (int j = 0; j < n; j++) {
        const bool last = j == n - 1;
        const Fn& bedBotJ = bedBot[static_cast<std::size_t>(j)];
        const std::span<const Joint> above = j && !bedJoints[static_cast<std::size_t>(j - 1)].empty()
                                                 ? bedJoints[static_cast<std::size_t>(j - 1)]
                                                 : capJoints;
        placed.emplace_back();
        const auto zAbove = [&](double x) {
            if (j) {
                for (const std::array<double, 3>& q : placed[static_cast<std::size_t>(j - 1)]) {
                    if (x >= q[0] && x <= q[1]) {
                        return q[2];
                    }
                }
            }
            return zCap(x);
        };
        // ends of the group: a free end recedes more with every bed under the cap, a step end a little
        const auto layer = [&](double x) {
            double m = 1;
            for (int i = 0; i < j; i++) {
                if (there(i, x)) {
                    m++;
                }
            }
            return std::min(3.0, m);
        };
        const auto inset = [&](End e, double x) {
            return e == End::Free   ? layer(x) * (6 + 8 * rnd())
                   : e == End::Step ? layer(x) * (3 + 4 * rnd())
                                    : 0.0;
        };
        const double a = X0 + inset(runs.front().eL, X0);
        const double b = X1 - inset(runs.back().eR, X1);
        if (b - a < 16) {
            continue;
        }
        // smoothed: no small steps
        const Fn top = [&](double x) { return (bedTop(j, x - 8) + 2 * bedTop(j, x) + bedTop(j, x + 8)) / 4; };
        const auto ok = [&](double x) {
            return there(j, x) && solidLow(x, top(x) + std::min(6.0, 0.5 * (bedBotJ(x) - top(x))));
        };
        // two segments of a bed that follow each other meet in one slanted crack (both ends on the same
        // line, not receding): two broken ends would open a notch to the background between them
        std::optional<double> joint;
        double jointX = -INF;
        for (double x = a; x < b - 12;) {
            if (!ok(x + 2)) {
                x += 6;
                continue;
            }
            const bool protrude = rnd() < B.baseProtrude;
            const double lift = protrude ? B.lift[0] + (B.lift[1] - B.lift[0]) * rnd() : -1;
            const Fn btop = [&top, lift](double xx) { return top(xx) + lift; };
            const Fn bbot =
                last ? Fn([gY](double) { return gY + 2; })
                     : Fn([&btop, &bedBotJ](double xx) { return std::max(btop(xx) + 3, bedBotJ(xx)); });
            const double x0 = x;
            double x1 = std::min(b, x + 120 + 260 * rnd());
            bool cut = x1 < b;
            if (ochre && cut) {
                x1 = staggeredEnd(x1, x0 + ochre->table.minPiece, b, above, ochre->table);
                cut = x1 < b;
            }
            for (double xx = x0 + 6; xx <= x1; xx += 6) {
                if (!ok(xx)) {
                    x1 = xx - 4;
                    cut = false;
                    break;
                }
            }
            x = x1 + 0.5;
            if (x1 - x0 < 24 || G + 2 - std::max(btop(x0), btop(x1)) < 4) {
                joint.reset();
                continue;
            }
            const std::optional<double> jL = joint && x0 - jointX < 1 ? joint : std::nullopt;
            std::optional<double> jR;
            if (cut) {
                jR = shingle * (0.3 + 0.2 * rnd());
            }
            joint = jR;
            jointX = x1;
            const double zA = zAbove(x0);
            double z = 0;
            if (protrude) {
                z = zA - lift / py;
            } else {
                z = std::min(zMaxBed, zA + B.recess[0] + (B.recess[1] - B.recess[0]) * rnd());
            }
            const double depth = protrude ? lift / py : 4;
            std::vector<Crack> cr = cracks(rnd, x0, x1, B.baseCracks[0], B.baseCracks[1], {}, shingle);
            if (ochre) {
                cr = staggerCracks(cr, x0, x1, above, ochre->table);
            }
            const double kt = py * depth; // top face height
            // rounded front edges, wider on thick beds (B.baseRelief = [share of the bed's thickness, min,
            // max])
            const double xm = (x0 + x1) / 2;
            const double relief =
                clamp(B.baseRelief[0] * (bbot(xm) - btop(xm)), B.baseRelief[1], B.baseRelief[2]);
            if (last) { // the base is covered here (only where a bed really reaches the ground; a broken end
                        // leans in)
                const double mo = std::min(18.0, LOWER.endLean * (x1 - x0));
                fillSpans.push_back({x0 + (jL ? 0 : mo), x1 - (jR ? 0 : mo)});
            }
            // worn broken ends (not at a joint)
            const auto lr = [&]() { return lerp(ENDS.lowRound[0], ENDS.lowRound[1], rnd()); };
            FlakeOptions fo;
            fo.endL = jL ? *jL : 0.45;
            fo.endR = jR ? *jR : -0.45;
            fo.seg = 8;
            fo.roughBot = last ? 0 : 1.2;
            fo.kL = jL ? 0 : kt;
            fo.kR = jR ? 0 : -kt;
            fo.kCrack = kt;
            fo.maxOff = std::min(18.0, LOWER.endLean * (x1 - x0));
            fo.roundL = jL ? 0 : lr();
            fo.roundR = jR ? 0 : lr();
            fo.roundB = last ? 0 : 0.6;
            for (const Flake& f : flakeRings(rnd, x0, x1, btop, bbot, cr, fo)) {
                const double zf = z + (rnd() - 0.5) * 0.6;
                const std::array<double, 3> normal = tiltedNormal(rnd, protrude ? 0.02 : -0.04, 0.5);
                add(PlateKind::CapLow, zf, depth, f.ring, normal, si, std::nullopt, f.shear);
                plates.back().relief = r2(relief);
                if (ochre) {
                    addJoints(bedJoints[static_cast<std::size_t>(j)], f);
                }
            }
            placed[static_cast<std::size_t>(j)].push_back({x0, x1, z});
        }
    }
}

// the SECOND COURSE under the walkable beds (B.course; the separate cap plates, PLATES): ONE bed under a
// group of touching runs of a surface (the caps of a ramp step like roof tiles, the course under them runs on
// smoothly; a short bed under every cap read as a column of bricks): its top on the bottoms of the caps
// smoothed over +-smooth (at most `seam` below a cap: a dark seam, not a slot), recessed `recess` behind the
// caps (their shadow), thick x capT thick, cracked B.lowCracks apart, a gap between two segments with the
// chance `gap`, receding at the group's free / step ends. Over an opening of the body it thins out: its
// bottom keeps `margin` above the opening (smoothed), and where less than minT is left it is cut (an opening
// reaching up to the cap). A group shorter than minLen gets none. Own random stream (rndC).
//   runs = [{ xL, xR, xa, xb, bot, z, eL, eR }] left to right, touching (xa / xb = the ends of the slabs)
void Builder::buildCourse(std::span<const CourseRun> runs, int si) {
    const CourseTable& C = *B.course;
    const CourseRun& r0 = runs.front();
    const CourseRun& r1 = runs.back();
    const double X0 = r0.xL, X1 = r1.xR;
    const auto capBot = [&](double x) { // the bottom of the caps at x (where two overlap: the lower one)
        x = clamp(x, X0, X1);
        double y = -INF;
        for (const CourseRun& r : runs) {
            if (x >= r.xL - 0.5 && x <= r.xR + 0.5) {
                y = std::max(y, r.bot(x));
            }
        }
        if (y > -INF) {
            return y;
        }
        const CourseRun* best = &r0;
        double d = INF;
        for (const CourseRun& r : runs) {
            const double e = std::max(r.xL - x, x - r.xR);
            if (e < d) {
                d = e;
                best = &r;
            }
        }
        return best->bot(clamp(x, best->xL, best->xR));
    };
    const Fn top = [&](double x) {
        double m = 0;
        for (int k = -4; k <= 4; k++) {
            m += capBot(x + k * C.smooth / 4);
        }
        return std::min(m / 9, capBot(x) + C.seam);
    };
    const auto inset = [&](End e) {
        return e == End::Free ? 6 + 8 * rndC() : e == End::Step ? 3 + 4 * rndC() : 0.0;
    };
    const double a = r0.eL == End::Abut || r0.eL == End::Up ? X0 : r0.xa + inset(r0.eL);
    const double b = r1.eR == End::Abut || r1.eR == End::Up ? X1 : r1.xb - inset(r1.eR);
    if (b - a < C.minLen) {
        return;
    }
    const auto zAt = [&](double x) {
        for (const CourseRun& r : runs) {
            if (x <= r.xR) {
                return r.z;
            }
        }
        return r1.z;
    };
    // the room under the top every 2 units: down to the first open rock (rock = solidLow; the ground counts
    // as rock), then a running minimum over +-6 and a mean over +-6 (a smooth bottom over an opening, never
    // lower than the room)
    const int n = static_cast<int>(std::max(2.0, std::ceil((b - a) / 2) + 1));
    const double tMax = capT * C.thick[1] * 1.25 + C.margin + 4;
    std::vector<float> raw(static_cast<std::size_t>(n)), mn(raw.size()), room(raw.size());
    for (int i = 0; i < n; i++) {
        const double x = a + 2 * i, y = top(x);
        double r = tMax;
        for (double d = 2; d <= tMax; d += 2) {
            if (!solidLow(x, y + d)) {
                r = d;
                break;
            }
        }
        raw[static_cast<std::size_t>(i)] = static_cast<float>(r);
    }
    for (int i = 0; i < n; i++) {
        double m = INF;
        for (int k = std::max(0, i - 3); k <= std::min(n - 1, i + 3); k++) {
            m = std::min(m, static_cast<double>(raw[static_cast<std::size_t>(k)]));
        }
        mn[static_cast<std::size_t>(i)] = static_cast<float>(m);
    }
    for (int i = 0; i < n; i++) {
        double m = 0, c = 0;
        for (int k = std::max(0, i - 3); k <= std::min(n - 1, i + 3); k++) {
            m += static_cast<double>(mn[static_cast<std::size_t>(k)]);
            c++;
        }
        room[static_cast<std::size_t>(i)] = static_cast<float>(m / c - C.margin);
    }
    const auto roomAt = [&](double x) {
        const double f = clamp((x - a) / 2, 0, n - 1.001);
        const std::size_t i = static_cast<std::size_t>(std::floor(f));
        return lerp(static_cast<double>(room[i]), static_cast<double>(room[i + 1]),
                    f - static_cast<double>(i));
    };
    const Profile thick = profile(rndC, a, b, 22, 0.25);
    bool placed = false;
    for (double x = a; x < b - 12;) {
        if (placed && rndC() < C.gap) {
            x += 10 + 40 * rndC();
            placed = false;
            continue;
        }
        if (roomAt(x + 2) < C.minT) {
            x += 4;
            continue;
        }
        const double t = capT * lerp(C.thick[0], C.thick[1], rndC());
        const Fn bot = [&](double xx) {
            return std::min(G + 2, top(xx) + std::max(3.0, std::min(t * thick(xx), roomAt(xx))));
        };
        const double x0 = x;
        double x1 = std::min(b, x + 120 + 260 * rndC());
        if (ochre && x1 < b) {
            x1 = staggeredEnd(x1, x0 + ochre->table.minPiece, b, capJoints, ochre->table);
        }
        for (double xx = x0 + 4; xx <= x1; xx += 4) {
            if (roomAt(xx) < C.minT) {
                x1 = xx - 4;
                break;
            }
        }
        x = x1 + 0.5;
        if (x1 - x0 < 24) {
            continue;
        }
        placed = true;
        const double z = std::min(zMaxBed, zAt((x0 + x1) / 2) + lerp(C.recess[0], C.recess[1], rndC()));
        const double depth = 4, kt = py * depth;
        std::vector<Crack> cr = cracks(rndC, x0, x1, B.lowCracks[0], B.lowCracks[1], {}, shingle);
        if (ochre) {
            cr = staggerCracks(cr, x0, x1, capJoints, ochre->table);
        }
        // worn broken ends
        const auto lr = [&]() { return lerp(ENDS.lowRound[0], ENDS.lowRound[1], rndC()); };
        FlakeOptions fo;
        fo.endL = 0.45;
        fo.endR = -0.45;
        fo.seg = 8;
        fo.roughBot = 1.2;
        fo.kL = kt;
        fo.kR = -kt;
        fo.kCrack = kt;
        fo.maxOff = std::min(18.0, LOWER.endLean * (x1 - x0));
        fo.roundL = lr();
        fo.roundR = lr();
        for (const Flake& f : flakeRings(rndC, x0, x1, top, bot, cr, fo)) {
            const double zf = z + (rndC() - 0.5) * 0.6;
            const std::array<double, 3> normal = tiltedNormal(rndC, -0.04, 0.5);
            add(PlateKind::CapLow, zf, depth, f.ring, normal, si, std::nullopt, f.shear);
        }
    }
}

// ---------------------------------------------------------------- cap (the body of the loop over L.surfs)
void Builder::buildCap(const layout::Surface& S) {
    const std::vector<layout::Plate>& slabs = S.plates;
    const int nSlabs = static_cast<int>(slabs.size());
    const double gY = G;
    const auto freeEnd = [&](double x) {
        return std::any_of(S.cliffs.begin(), S.cliffs.end(),
                           [&](const layout::Cliff& c) { return c.end && std::abs(c.xm - x) < 1; });
    };
    // end type of slab i towards side: 'free' (surface end / cliff), 'step' (neighbour lower), 'up'
    // (neighbour higher), 'abut' (same bed continues: also across a step of at most B.joinStep, see line
    // below)
    const double J = std::max(2.0, B.joinStep);
    const auto endType = [&](int i, int side) {
        const layout::Plate& p = slabs[static_cast<std::size_t>(i)];
        if (i + side < 0 || i + side >= nSlabs) {
            return freeEnd(side < 0 ? S.x0 : S.x1) ? End::Free : End::Abut;
        }
        const layout::Plate& nb = slabs[static_cast<std::size_t>(i + side)];
        const double dy = side < 0 ? p.ya - nb.yb : p.yb - nb.ya; // < 0: we are higher than the neighbour
        return dy < -J ? (dy < -capT * 0.8 ? End::Free : End::Step) : dy > J ? End::Up : End::Abut;
    };
    // runs: consecutive slabs joined by 'abut'
    struct Run {
        int first{}, last{};
    };
    std::vector<Run> runs;
    for (int i = 0; i < nSlabs; i++) {
        if (!runs.empty() && endType(i, -1) == End::Abut && endType(i - 1, 1) == End::Abut) {
            runs.back().last = i;
        } else {
            runs.push_back({i, i});
        }
    }
    std::vector<BaseRun> base;     // runs whose beds go down to the ground: built together after the runs
    std::vector<CourseRun> course; // runs with a second course under them (B.course): built after the runs
    // OchreV1: the cap's joints (staggered against by the beds below), its runs (for the fills of the joints
    // between them) and the fills, added once the beds below are there
    capJoints.clear();
    std::vector<CapRun> capRuns;
    std::vector<Fill> fills;
    const std::size_t firstPlate = plates.size();
    for (const Run& run : runs) {
        const std::vector<layout::Plate> sl(slabs.begin() + run.first, slabs.begin() + run.last + 1);
        const End eL = endType(run.first, -1), eR = endType(run.last, 1);
        // free ends overhang; at a step the higher bed reaches over the lower one like a shingle
        const auto over = [&](End t) {
            return t == End::Free ? 7 + 6 * rnd() : t == End::Step ? 6 + 7 * rnd() : 0.0;
        };
        const double oL = over(eL);
        const double oR = over(eR);
        const double xL = sl.front().xa - oL, xR = sl.back().xb + oR;
        // the top line of the bed: the slab tops, a step between two slabs of the run (at most B.joinStep) as
        // a slanted riser about 0.7 x its height wide (the bed steps down, it does not break into two slabs)
        std::vector<double> lx{sl[0].xa}, ly{sl[0].ya};
        for (std::size_t k = 0; k < sl.size(); k++) {
            const layout::Plate& q = sl[k];
            if (k + 1 >= sl.size()) {
                lx.push_back(q.xb);
                ly.push_back(q.yb);
                break;
            }
            const layout::Plate& nb = sl[k + 1];
            const double dy = nb.ya - q.yb;
            if (std::abs(dy) <= 0.8) {
                lx.push_back(q.xb);
                ly.push_back((q.yb + nb.ya) / 2);
                continue;
            }
            const double w = min3(0.35 * std::abs(dy) + 1, 0.3 * (q.xb - q.xa), 0.3 * (nb.xb - nb.xa));
            lx.push_back(q.xb - w);
            lx.push_back(nb.xa + w);
            ly.push_back(onSlab(q, q.xb - w));
            ly.push_back(onSlab(nb, nb.xa + w));
        }
        const auto line = [sl, lx, ly](double x) {
            if (x <= lx[0]) {
                return onSlab(sl.front(), x);
            }
            for (std::size_t k = 1; k < lx.size(); k++) {
                if (x <= lx[k]) {
                    return ly[k - 1] +
                           (ly[k] - ly[k - 1]) * (x - lx[k - 1]) / std::max(1e-6, lx[k] - lx[k - 1]);
                }
            }
            return onSlab(sl.back(), x);
        };
        // (flakes, B.cracks set) joints between slabs with a kink in the top must be cracks
        std::vector<double> forced;
        for (std::size_t k = 1; k < sl.size(); k++) {
            if (std::abs(sl[k].ya - sl[k - 1].yb) > 0.8) {
                forced.push_back(sl[k].xa);
            }
        }
        // thickness taper towards the ends (ENDS.taper): a blade at free ends, thinner at steps, a little at
        // 'up' ends (a short bed thins out less and over at most 0.3 x its length: tapered from both ends it
        // became a wedge, a tooth)
        const double runLen = xR - xL, shortK = clamp((runLen - 30) / 60, 0, 1);
        using Taper = std::optional<std::array<double, 2>>;
        const auto tp = [&](End t) -> Taper {
            const std::array<double, 4>* a = t == End::Free   ? &ENDS.taper.free
                                             : t == End::Step ? &ENDS.taper.step
                                             : t == End::Up   ? &ENDS.taper.up
                                                              : nullptr;
            if (!a) {
                return std::nullopt;
            }
            const double len = std::min(lerp((*a)[0], (*a)[1], rnd()), 0.3 * runLen);
            const double share = lerp(0.85, lerp((*a)[2], (*a)[3], rnd()), shortK);
            return Taper{{len, share}};
        };
        const auto rd = [&](End t) {
            const std::array<double, 2>* a = t == End::Free   ? &ENDS.round.free
                                             : t == End::Step ? &ENDS.round.step
                                             : t == End::Up   ? &ENDS.round.up
                                                              : nullptr;
            return a ? lerp((*a)[0], (*a)[1], rnd()) : 0.0;
        };
        const Taper taperL = tp(eL);
        const Taper taperR = tp(eR);
        const double roundL = rd(eL);
        const double roundR = rd(eR);
        const auto taper = [taperL, taperR, xL, xR](double x) {
            double f = 1;
            if (taperL) {
                f = std::min(f, lerp((*taperL)[1], 1, smoothstep(0, (*taperL)[0], x - xL)));
            }
            if (taperR) {
                f = std::min(f, lerp((*taperR)[1], 1, smoothstep(0, (*taperR)[0], xR - x)));
            }
            return f;
        };
        // broken bed ends lean: the top overhangs, the end runs down and back like a shingle (no vertical
        // faces) (an end against a higher neighbour or a cliff leans back a little too: a vertical cut reads
        // as a box)
        const auto endSlant = [&](End t, double side) {
            return side * (t == End::Free   ? 0.7 + 0.5 * rnd()
                           : t == End::Step ? 0.9 + 0.6 * rnd()
                           : t == End::Up   ? 0.35 + 0.3 * rnd()
                                            : 0.15);
        };

        // the walkable bed: one row in depth, one slab (B.cracks = null) or cracked into flakes that differ a
        // little in height and depth, so the cracks also show across the top face
        const double t0 = capT * (0.5 + 0.18 * rnd());
        const Profile thL = profile(rnd, xL, xR, ENDS.thick[0], ENDS.thick[1]);
        const Profile thS = profile(rnd, xL, xR, ENDS.thick[2], ENDS.thick[3]);
        const auto thick0 = [thL, thS](double x) { return thL(x) * thS(x); };
        const double dT = dTop * (0.92 + 0.16 * rnd()), depth0 = dT / py;
        const Fn top = [line, dT](double x) { return line(x) + dT / 2; };
        // never below the ground
        const Fn bot = [gY, top, t0, thick0, taper](double x) {
            return std::min(gY + 2, top(x) + std::max(3.0, t0 * thick0(x) * taper(x)));
        };
        const bool lipped = opts.zBody.has_value() && B.lip.has_value();
        const double zFront = lipped ? *opts.zBody - *B.lip : -depth0 + (rnd() - 0.5) * 2;
        {
            // one slab, cracked only where it loses its support (the support changes along the run)
            const auto held = [&](double x) { return solidAt(x, std::max(top(x) + 2, bot(x) - 2)); };
            std::vector<double> gaps;
            if (!B.cracks) {
                bool h0 = held(xL + 3);
                for (double x = xL + 9; x < xR - 3; x += 6) {
                    const bool h = held(x);
                    if (h != h0) {
                        gaps.push_back(x - 3);
                    }
                    h0 = h;
                }
            }
            std::vector<Crack> cr = B.cracks
                                        ? cracks(rnd, xL, xR, (*B.cracks)[0], (*B.cracks)[1], forced, shingle)
                                        : cracks(rnd, xL, xR, INF, INF, gaps, shingle);
            // OchreV1: every crack opens to a width of its own, a number of its place (channel 70)
            if (ochre) {
                const std::array<double, 2>& gm = ochre->table.gapM;
                for (Crack& c : cr) {
                    c.gap = lerp(gm[0], gm[1], capNumber(S, c.x, visual::visualChannels.capGap)) *
                            visual::unitsPerMetre;
                }
            }
            const auto endCh = [&](End t) { return t == End::Free || t == End::Step ? 5 + 6 * rnd() : 1.5; };
            const double sL = endSlant(eL, 1);
            const double sR = endSlant(eR, -1);
            const double chL = endCh(eL);
            const double chR = endCh(eR);
            // broken ends recede by 0.7 .. 0.94 of the top face height (the walk line, in the middle of the
            // top face, still reaches the end of the collision), abutting ends do not
            const auto kEnd = [&](End t, double ch) {
                return t == End::Free || t == End::Step ? dT * (0.5 + 0.04 * ch) : 0.0;
            };
            FlakeOptions fo;
            fo.endL = sL;
            fo.endR = sR;
            fo.endCh = chL;
            fo.endChR = chR;
            fo.kL = kEnd(eL, chL);
            fo.kR = -kEnd(eR, chR);
            fo.kCrack = dT;
            fo.roundL = roundL;
            fo.roundR = roundR;
            // OchreV1: where jumps start and end on this run: the ends of the walkable lines on its slabs (in
            // a build without walkable lines, a preview, its ends at a drop)
            std::vector<Jump> jumps;
            if (ochre) {
                for (const Polyline& w : ochre->walk) {
                    for (const std::size_t e : {std::size_t{0}, w.size() - 2}) {
                        if (w[e] >= xL - 2 && w[e] <= xR + 2 &&
                            std::abs(w[e + 1] - line(w[e])) <= capT * 0.8) {
                            jumps.push_back({w[e], &w});
                        }
                    }
                }
                if (ochre->walk.empty()) {
                    for (const auto& [end, x] : {std::pair{eL, sl.front().xa}, std::pair{eR, sl.back().xb}}) {
                        if (end == End::Free || end == End::Step) {
                            jumps.push_back({x, nullptr});
                        }
                    }
                }
            }
            CapRun capRun; // (OchreV1)
            for (Flake& f : flakeRings(rnd, xL, xR, top, bot, cr, fo)) {
                // only on rock: a flake over open space (an undercut, a cliff face) would float
                int on = 0;
                for (int k = 1; k <= 5; k++) {
                    if (held(lerp(f.x0, f.x1, k / 6.0))) {
                        on++;
                    }
                }
                if (on < 2) {
                    continue;
                }
                const double jt = (rnd() - 0.5) * 2 * B.jitterY;
                for (std::size_t i = 1; i < f.ring.size(); i += 2) {
                    f.ring[i] += jt;
                }
                const double z = zFront + (rnd() - 0.5) * 2 * B.jitterZ;
                // (one draw-order key for all walkable beds: with their small depth jitter two neighbouring
                // runs fell into different depth groups of the painter's order, and a lower bed drawn over
                // the higher one poked its top face out over it - on shingled slopes a spike above the walk
                // line)
                const std::array<double, 3> normal = tiltedNormal(rnd, 0.06, B.spread);
                // OchreV1: the plate under the start or the end of a jump is cut off above its take-off
                // plane, the highest point of that walkable line where it runs over the plate's top face (not
                // through a notch of the collision beside it): its front stays dT / 2 below it, as everywhere
                std::optional<double> clipY;
                bool cut = false;
                if (ochre) {
                    for (const Jump& j : jumps) {
                        if (!j.walk || j.x < f.x0 - 2 || j.x > f.x1 + 2) {
                            continue;
                        }
                        double y = INF;
                        const Polyline& w = *j.walk;
                        for (std::size_t i = 0; i + 1 < w.size(); i += 2) {
                            if (w[i] >= f.x0 && w[i] <= f.x1 && std::abs(w[i + 1] - line(w[i])) <= dT / 4) {
                                y = std::min(y, w[i + 1]);
                            }
                        }
                        if (y < INF) {
                            clipY = std::min(clipY.value_or(INF), y + dT / 2 - B.jitterY);
                        }
                    }
                    if (clipY) {
                        const double before = std::abs(polyArea(f.ring));
                        f.ring = clipHalf(f.ring, 0, 1, -*clipY);
                        cut = std::abs(polyArea(f.ring)) < before - 0.5;
                    }
                }
                const bool gone = ochre && f.ring.size() < 6;
                if (!gone) {
                    add(PlateKind::Cap, z, depth0, f.ring, normal, S.si,
                        lipped ? std::nullopt : std::optional<double>(-D0), f.shear);
                    if (ochre) {
                        capRun.pieces.push_back({f.x0, f.x1, f.b1, z, f.shear ? (*f.shear)[3] : 0, clipY});
                        addJoints(capJoints, f);
                    }
                }
                // raised plate on the back half of the top face (its bottom edge sits on the walk line)
                if (f.x1 - f.x0 > 55 && rndR() < RAISED_P) {
                    const double w = std::min(f.x1 - f.x0 - 16, 30 + 60 * rndR());
                    const double xa = lerp(f.x0 + 8, f.x1 - 8 - w, rndR()), xb = xa + w;
                    const double zr = zFront + depth0 * (0.5 + 0.1 * rndR());
                    const double pyC = py;
                    const Fn raisedBot = [&top, pyC, zr, zFront](double xx) {
                        return top(xx) - pyC * (zr - zFront);
                    };
                    const double t = 6 + 6 * rndR();
                    const double lean = (rndR() - 0.5) * 4;
                    const Fn raisedTop = [&raisedBot, t, lean, xa, w](double xx) {
                        return raisedBot(xx) - t + lean * (xx - xa) / w;
                    };
                    const double ch0 = 2 + 3 * rndR();
                    const double ch1 = 2 + 3 * rndR();
                    PlateRingOptions po;
                    po.ch = {{ch0, ch1, 1, 1}};
                    po.roughTop = 0;
                    po.roughBot = 0;
                    po.seg = 8;
                    Ring ring2 = plateRing(rndR, xa, xb, raisedTop, raisedBot, po);
                    const double dr = std::max(4.0, zFront + depth0 - zr), kr = 0.9 * py * dr;
                    const std::array<double, 3> normal2 = tiltedNormal(rndR, 0.06);
                    // OchreV1: no raised plate within jumpClearM of the start or the end of a jump (what is
                    // left of it beside one, or nothing) nor on a plate cut off at its take-off plane
                    double ra = xa, rb = xb;
                    if (ochre) {
                        const double clear = ochre->table.jumpClearM * visual::unitsPerMetre;
                        for (const Jump& j : jumps) {
                            if (j.x + clear > ra && j.x - clear < rb) {
                                if (j.x - clear - ra >= rb - j.x - clear) {
                                    rb = j.x - clear;
                                } else {
                                    ra = j.x + clear;
                                }
                            }
                        }
                        if (ra != xa) {
                            ring2 = clipHalf(ring2, 1, 0, -ra);
                        }
                        if (rb != xb) {
                            ring2 = clipHalf(ring2, -1, 0, rb);
                        }
                    }
                    if (!ochre || (rb - ra >= ochre->table.minPiece && !gone && !cut)) {
                        add(PlateKind::CapRaised, zr, dr, ring2, normal2, S.si, zFront - 3,
                            Shear{{ra, kr, rb, -kr}});
                    }
                }
            }
            // OchreV1: a fill behind every crack between two plates of the run that rests on rock (an open
            // crack over open space shows the air)
            if (ochre) {
                const OchreCapTable& T = ochre->table;
                const double jY = B.jitterY;
                const Fn fillTop = [&top, jY](double x) { return top(x) + jY + 0.1; };
                const Fn fillBot = [&bot, jY](double x) { return bot(x) - jY - 1; };
                for (std::size_t i = 0; i + 1 < capRun.pieces.size(); i++) {
                    const CapPiece& a = capRun.pieces[i];
                    const CapPiece& b = capRun.pieces[i + 1];
                    if (a.x1 != b.x0 || !held(a.x1) || !held(a.b1)) {
                        continue;
                    }
                    const double xa = std::min(a.x1, a.b1) - T.margin, xb = std::max(a.x1, a.b1) + T.margin;
                    Fill fill{spanRing(xa, xb, fillTop, fillBot), std::max(a.z, b.z) + T.recess, depth0, {}};
                    if (truthy(a.k1)) {
                        fill.shear = {{xa, a.k1, xb, a.k1}};
                    }
                    const std::optional<double> clip = std::max(a.clipY, b.clipY);
                    if (clip) {
                        fill.ring = clipHalf(fill.ring, 0, 1, -*clip);
                    }
                    fills.push_back(std::move(fill));
                }
                capRun.xL = xL;
                capRun.xR = xR;
                capRun.top = top;
                capRun.bot = bot;
                capRun.depth = depth0;
                capRuns.push_back(std::move(capRun));
            }
        }

        // lower beds. Below the lowest level near the ground: down to the ground, shared with the
        // neighbouring runs (buildBase). Elsewhere: one partial bed (two for a thick cap).
        bool lowest = true;
        double room = 0;
        for (const layout::Plate& q : sl) {
            const std::size_t c = static_cast<std::size_t>(clamp(jsm::round((q.xa + q.xb) / 2), 0, L.NX - 1));
            if (std::abs(static_cast<double>(L.lowTop[c]) - line((q.xa + q.xb) / 2)) >= 3) {
                lowest = false;
            }
            room = std::max(room, G - std::max(q.ya, q.yb) - dT / 2 - t0);
        }
        struct Spec {
            double t{}, gap{}, protrudeP{};
            std::array<double, 2> lift{};
        };
        std::vector<Spec> specs;
        if (lowest && room < 100) {
            base.push_back({sl.front().xa, sl.back().xb, bot, zFront, eL, eR});
        } else if (B.course) {
            course.push_back({xL, xR, sl.front().xa, sl.back().xb, bot, zFront, eL, eR});
        } else if (B.under && xR - xL >= B.lowMinRun) {
            // (a short terrace on a slope gets none: a second short bed under it read as a stack of bricks)
            const double rem = std::max(8.0, capT * 1.05 - t0);
            specs.push_back({rem * (capT >= 34 ? 0.55 : 1), 0.25, B.protrude, B.lift});
            if (capT >= 34) {
                specs.push_back({rem * 0.45, 0.45, B.protrude, B.lift});
            }
        }
        // the bed above: bottom edge and front depth
        struct Above {
            Fn bot;
            double z{};
        };
        Above above{bot, zFront};
        std::vector<Joint> aboveJoints; // (OchreV1: the joints of the bed above; the cap's for the first one)
        for (std::size_t li = 0; li < specs.size(); li++) {
            const Spec& sp = specs[li];
            const std::span<const Joint> upper = li == 0 ? std::span<const Joint>(capJoints) : aboveJoints;
            std::vector<Joint> bedJoints;
            const double layer = static_cast<double>(li + 1);
            const auto inset = [&](End e) {
                return e == End::Free   ? std::min(3.0, layer) * (6 + 8 * rnd())
                       : e == End::Step ? std::min(3.0, layer) * (3 + 4 * rnd())
                                        : 0.0;
            };
            const double a = xL + (eL == End::Abut || eL == End::Up ? 0 : oL + inset(eL));
            const double b = xR - (eR == End::Abut || eR == End::Up ? 0 : oR + inset(eR));
            if (b - a < 16) {
                continue;
            }
            const Above prev = above;
            // the bed follows the bottom of the bed above, smoothed (no small steps)
            const Fn under = [prev, xL, xR](double x) {
                return (prev.bot(clamp(x - 8, xL, xR)) + 2 * prev.bot(clamp(x, xL, xR)) +
                        prev.bot(clamp(x + 8, xL, xR))) /
                       4;
            };
            const Profile thick = profile(rnd, a, b, 22, 0.25);
            bool hasNext = false; // (`nextBot` of the reference is only tested)
            double nextZ = prev.z;
            // [x0, x1, bottom(x)] of the placed segments: the next bed lies on their real bottom
            struct Seg {
                double x0{}, x1{};
                Fn bot;
            };
            std::vector<Seg> segs;
            // segments of the bed: protruding or recessed stretches, gaps where the body shows or there is no
            // rock
            for (double x = a; x < b - 12;) {
                if (x > a && rnd() < sp.gap) {
                    x += 10 + 40 * rnd();
                    continue;
                }
                const bool protrude = rnd() < sp.protrudeP;
                const double lift = protrude ? sp.lift[0] + (sp.lift[1] - sp.lift[0]) * rnd() : -1;
                const double t = std::max(5.0, sp.t * (0.8 + 0.4 * rnd()));
                const Fn btop = [under, lift](double xx) { return under(xx) + lift; };
                const Fn bbot = [gY, btop, t, thick](double xx) {
                    return std::min(gY + 2, btop(xx) + std::max(3.0, t * thick(xx)));
                };
                const auto yAt = [&](double xx) { return btop(xx) + t * 0.8; };
                if (!solidLow(x + 2, yAt(x + 2))) {
                    x += 6;
                    continue;
                }
                const double x0 = x;
                double x1 = std::min(b, x + 120 + 260 * rnd());
                if (ochre && x1 < b) {
                    x1 = staggeredEnd(x1, x0 + ochre->table.minPiece, b, upper, ochre->table);
                }
                for (double xx = x0 + 6; xx <= x1; xx += 6) {
                    if (!solidLow(xx, yAt(xx))) {
                        x1 = xx - 4;
                        break;
                    }
                }
                x = x1 + 0.5;
                if (x1 - x0 < 24 || G + 2 - std::max(btop(x0), btop(x1)) < 4) {
                    continue;
                }
                double z = 0;
                if (protrude) {
                    z = prev.z - lift / py;
                } else {
                    z = std::min(zMaxBed, prev.z + B.recess[0] + (B.recess[1] - B.recess[0]) * rnd());
                }
                const double depth = protrude ? lift / py : 4;
                std::vector<Crack> cr = cracks(rnd, x0, x1, B.lowCracks[0], B.lowCracks[1], {}, shingle);
                if (ochre) {
                    cr = staggerCracks(cr, x0, x1, upper, ochre->table);
                }
                const double kt = py * depth; // top face height
                // (the slanted ends lean at most LOWER.endLean x the segment length each: a short segment
                // stays a slab and does not become a downward wedge) worn broken ends
                const auto lr = [&]() { return lerp(ENDS.lowRound[0], ENDS.lowRound[1], rnd()); };
                FlakeOptions fo;
                fo.endL = 0.45;
                fo.endR = -0.45;
                fo.seg = 8;
                fo.roughBot = 1.2;
                fo.kL = kt;
                fo.kR = -kt;
                fo.kCrack = kt;
                fo.maxOff = std::min(18.0, LOWER.endLean * (x1 - x0));
                fo.roundL = lr();
                fo.roundR = lr();
                for (const Flake& f : flakeRings(rnd, x0, x1, btop, bbot, cr, fo)) {
                    const double zf = z + (rnd() - 0.5) * 0.6;
                    const std::array<double, 3> normal = tiltedNormal(rnd, protrude ? 0.02 : -0.04, 0.5);
                    add(PlateKind::CapLow, zf, depth, f.ring, normal, S.si, std::nullopt, f.shear);
                    if (ochre) {
                        addJoints(bedJoints, f);
                    }
                }
                segs.push_back({x0, x1, bbot});
                if (!hasNext || protrude) {
                    hasNext = true;
                    nextZ = z;
                }
            }
            // the next bed starts at the real bottom of this one where a segment lies above it (its thickness
            // varies: a nominal bottom left an air gap between the beds, open to the background where no
            // talus is behind them) and at the nominal bottom across the gaps between the segments
            const double spT = sp.t;
            const Fn nominal = [under, spT](double x) { return under(x) + 3 + std::max(3.0, spT); };
            const Fn real = [segs, nominal](double x) {
                for (const Seg& s : segs) {
                    if (x >= s.x0 && x <= s.x1) {
                        return s.bot(x);
                    }
                }
                return nominal(x);
            };
            if (hasNext) {
                above = Above{real, nextZ};
            }
            aboveJoints = std::move(bedJoints);
        }
    }
    // the base: groups of touching runs share their beds
    const std::span<const BaseRun> baseRuns(base);
    for (std::size_t i = 0; i < base.size();) {
        std::size_t k = i + 1;
        while (k < base.size() && base[k].a - base[k - 1].b <= 8) {
            k++;
        }
        buildBase(baseRuns.subspan(i, k - i), S.si);
        i = k;
    }
    // the second course: groups of touching runs (not across a free end: a cliff between them)
    const std::span<const CourseRun> courseRuns(course);
    for (std::size_t i = 0; i < course.size();) {
        std::size_t k = i + 1;
        while (k < course.size() && course[k].xL - course[k - 1].xR <= 8 && course[k - 1].eR != End::Free &&
               course[k].eL != End::Free) {
            k++;
        }
        buildCourse(courseRuns.subspan(i, k - i), S.si);
        i = k;
    }
    if (ochre) {
        addFills(S.si, capRuns, std::move(fills), firstPlate);
    }
}

// OchreV1: the fills of a surface's cap: those behind its cracks, then one behind every joint of two runs
// whose plates touch there and rest on rock (a step of the walkable bed). Each is drawn one depth group
// before every plate of the surface's cap and beds that it lies behind, so it never covers them and their
// order stays.
void Builder::addFills(int si, std::span<const CapRun> runs, std::vector<Fill> fills,
                       std::size_t firstPlate) {
    const OchreCapTable& T = ochre->table;
    const double jY = B.jitterY;
    for (std::size_t r = 0; r + 1 < runs.size(); r++) {
        const CapRun& p = runs[r];
        const CapRun& q = runs[r + 1];
        if (p.pieces.empty() || q.pieces.empty()) {
            continue;
        }
        const CapPiece& a = p.pieces.back();
        const CapPiece& b = q.pieces.front();
        // (a plate dropped at the joint leaves open space there)
        if (a.x1 < p.xR - 1 || b.x0 > q.xL + 1 || q.xL - p.xR > 2) {
            continue;
        }
        // across the zone where the two beds' ends overlap (at a step the higher end reaches over the lower
        // one, and their leaning ends leave a slit between them), from the lower of their two tops (its top
        // face stays behind theirs) down to the lower of their two bottoms
        const double xa = std::min(q.xL, p.xR) - T.margin, xb = std::max(q.xL, p.xR) + T.margin;
        const Fn top = [&p, &q, jY](double x) { return std::max(p.top(x), q.top(x)) + jY + 0.1; };
        const Fn bot = [&p, &q, jY](double x) { return std::max(p.bot(x), q.bot(x)) - jY - 1; };
        if (!heldBy(top, bot, xa) || !heldBy(top, bot, (xa + xb) / 2) || !heldBy(top, bot, xb)) {
            continue;
        }
        Fill fill{spanRing(xa, xb, top, bot), std::max(a.z, b.z) + T.recess, std::min(p.depth, q.depth), {}};
        const std::optional<double> clip = std::max(a.clipY, b.clipY);
        if (clip) {
            fill.ring = clipHalf(fill.ring, 0, 1, -*clip);
        }
        fills.push_back(std::move(fill));
    }
    for (const Fill& fill : fills) {
        if (fill.ring.size() < 6) {
            continue;
        }
        const std::array<double, 4> box = core::ringBBox(fill.ring);
        double behind = -INF;
        for (std::size_t i = firstPlate; i < plates.size(); i++) {
            const Plate& q = plates[i];
            if (q.kind != PlateKind::Cap && q.kind != PlateKind::CapLow) {
                continue;
            }
            const std::array<double, 4> qb = core::ringBBox(q.ring);
            if (qb[0] <= box[2] && qb[2] >= box[0] && qb[1] <= box[3] && qb[3] >= box[1]) {
                behind = std::max(behind, q.sortZ.value_or(q.z));
            }
        }
        add(PlateKind::BodyPlate, fill.z, fill.depth, fill.ring, {0, 0, 1}, si,
            (behind > -INF ? behind : fill.z) + 3, fill.shear);
    }
}

// ---------------------------------------------------------------- talus: layout blocks as boulders
// Blocks embedded in a wall that is already covered by bedding slabs are skipped (they would only
// clutter it); blocks in the open (arches, galleries, in front of the body) stay. Skipped only if the beds
// reaching the ground cover the whole block: the body leaves the blocks out, so an uncovered part was a hole.
void Builder::buildTalus() {
    const auto covered = [&](double x) {
        return std::any_of(fillSpans.begin(), fillSpans.end(),
                           [&](const std::array<double, 2>& f) { return x >= f[0] && x <= f[1]; });
    };
    std::vector<const layout::Block*> drawn;
    for (const layout::Block& b : L.blocks) {
        const double xm = (b.xl + b.xr) / 2;
        bool all = true;
        for (double x = b.xl + 2; x <= b.xr - 2 && all; x += 4) {
            all = covered(x);
        }
        if (!(all && covered(b.xr - 2) && solidAt(xm, std::min(b.yTL, b.yTR) - 4))) {
            drawn.push_back(&b);
        }
    }
    // the top face at an end of a block (see SHEAR): a free end recedes (k = 0.8 x the top face); where
    // another drawn block touches it or continues past it (beside it, not on top) it recedes only if that
    // block is taller there (the notch between the two top faces shows its front face), else it leans out
    // over it (k = -0.4: receding into a lower neighbour left a notch to the background, a vertical end read
    // as a row of cut bricks)
    const auto endK = [&](const layout::Block& b, int side) {
        const double x = side < 0 ? b.xl : b.xr, yb = side < 0 ? b.yTL : b.yTR;
        double k = 0.8;
        for (const layout::Block* cp : drawn) {
            const layout::Block& c = *cp;
            if (cp == &b ||
                !(side < 0 ? c.xr >= b.xl - 3 && c.xl <= b.xl - 3 : c.xl <= b.xr + 3 && c.xr >= b.xr + 3)) {
                continue;
            }
            if (std::min(c.yb, b.yb) - std::max(std::min(c.yTL, c.yTR), std::min(b.yTL, b.yTR)) <= 4) {
                continue;
            }
            const double yc = c.yTL + (c.yTR - c.yTL) * clamp((x - c.xl) / std::max(1.0, c.xr - c.xl), 0, 1);
            if (yc > yb - 2) {
                k = -0.4;
            }
        }
        return k;
    };
    for (const layout::Block* bp : drawn) {
        const layout::Block& b = *bp;
        const double w = b.xr - b.xl, dT = clamp(6 + 0.12 * w, 8, 24);
        const std::array<double, 24>& E = b.edges;
        const std::size_t n = E.size() / 4;
        // the outline: the block's bottom (from its outline) and its top lowered by dT / 2 (the walk line
        // through the middle of the top face); the top corners ROUNDED (a quadratic curve with the block
        // corner as control point, radius TALUS.round x the height at that end, at most TALUS.roundW x the
        // width, random per corner), the ends straight down to the bottom: a boulder sitting in the ground,
        // not a brick
        const double yL = std::min(b.yTL + dT / 2, b.yb - 2), yR = std::min(b.yTR + dT / 2, b.yb - 2);
        const double slope = (yR - yL) / std::max(1.0, w);
        const auto yTop = [&](double x) { return yL + slope * (x - b.xl); };
        double bl = INF, br = -INF; // the bottom corners of the block outline
        for (std::size_t e = 0; e < n; e++) {
            if (E[4 * e + 3] >= b.yb - 0.5) {
                bl = std::min(bl, E[4 * e + 2]);
                br = std::max(br, E[4 * e + 2]);
            }
        }
        if (!(br > bl)) {
            bl = b.xl;
            br = b.xr;
        }
        const auto rad = [&](double hgt) {
            return clamp(TALUS.round[0] + (TALUS.round[1] - TALUS.round[0]) * rnd(), 0, 1) *
                   std::min(hgt * 0.9, w * TALUS.roundW);
        };
        const double rL = rad(b.yb - yL);
        const double rR = rad(b.yb - yR);
        // the ends lean outwards to the foot (a boulder sits wider on the ground than its top; vertical ends
        // read as cut blocks): the foot TALUS.foot = [lo, hi] x the height of the straight part beyond the
        // block's bottom corner, hi growing with the block's width / height up to TALUS.footFlat (a flat slab
        // thins out towards its ends)
        const double footHi = clamp(TALUS.foot[1] * w / std::max(4.0, b.yb - std::min(yL, yR)) / 4,
                                    TALUS.foot[1], TALUS.footFlat);
        const double fL = lerp(TALUS.foot[0], footHi, rnd()) * std::max(0.0, b.yb - yL - rL);
        const double fR = lerp(TALUS.foot[0], footHi, rnd()) * std::max(0.0, b.yb - yR - rR);
        Ring pts{bl - fL, b.yb};
        // (each corner between a chamfer (q = 0: broken off) and the curve (q = 1: worn round), q random in
        // TALUS.worn)
        const auto corner = [&](double ax, double ay, double cx, double cy, double bx, double by) {
            const double q = TALUS.worn[0] + (TALUS.worn[1] - TALUS.worn[0]) * rnd();
            for (int k = 0; k <= TALUS.seg; k++) {
                const double t = static_cast<double>(k) / TALUS.seg, u = 1 - t, c = q * 2 * t * u;
                push(pts, u * ax + t * bx + c * (cx - (ax + bx) / 2),
                     u * ay + t * by + c * (cy - (ay + by) / 2));
            }
        };
        corner(b.xl, yL + rL, b.xl, yL, b.xl + rL, yTop(b.xl + rL));
        corner(b.xr - rR, yTop(b.xr - rR), b.xr, yR, b.xr, yR + rR);
        push(pts, br + fR, b.yb);
        // depth: blocks lying in front (on the ground in front of the base) nearest; a block of the base by
        // its layer (smaller blocks in front of larger ones: the heaps read layered, not as one row); a
        // second layer behind its block
        const bool front = b.yb > G + 2, second = b.yb < G - 0.5;
        const double lay = b.layer; // (always set by the layout)
        const double z = front    ? -D0 - 38 - 6 * rnd()
                         : second ? -D0 - 6 - 12 * lay - 4 * rnd()
                                  : -D0 - 12 - 18 * lay - 4 * rnd();
        const auto nrm = [&]() -> std::array<double, 3> {
            const double nx = b.nx * 0.6 + (rnd() - 0.5) * 0.2;
            const double ny = b.ny * 0.6 - 0.08 - 0.1 * rnd();
            const double l = hypot3(nx, ny, 1);
            return {nx / l, ny / l, 1 / l};
        };
        // a few wide cracks (TALUS.cracks apart): the block breaks into a few large pieces, each with its own
        // depth and tilt
        const std::vector<Crack> crackAt =
            cracks(rnd, b.xl, b.xr, TALUS.cracks[0], TALUS.cracks[1], {}, shingle);
        // pieces between the cracks, each with its shear (see SHEAR): free block ends recede by 0.8 of the
        // top face
        struct Strip {
            Ring r;
            std::array<double, 4> shear{};
        };
        std::vector<Strip> strips;
        const double freeL = endK(b, -1), freeR = endK(b, 1);
        Ring rest = pts;
        double xa = b.xl, ka = freeL * dT;
        for (const Crack& c : crackAt) {
            const double s0 = clamp(c.slant, -1.2, 1.2); // crack: x = c.x + s0 * (y - yTop(c.x))
            const double y0 = yTop(c.x);
            Ring left = clipHalf(rest, -1, s0, c.x - s0 * y0);
            const double kc = crackShear(s0, c.kt, dT);
            if (left.size() >= 6 && std::abs(polyArea(left)) > 8) {
                strips.push_back({std::move(left), {xa, ka, c.x, kc}});
            }
            rest = clipHalf(rest, 1, -s0, -c.x + s0 * y0);
            xa = c.x;
            ka = kc;
        }
        if (rest.size() >= 6) {
            strips.push_back({rest, {xa, ka, b.xr, -freeR * dT}});
        }
        // the rounding of the front edges grows with the block (TALUS.relief x the height, clamped): large
        // rounded masses
        const double relief =
            clamp(TALUS.relief[0] * (b.yb - std::min(yL, yR)), TALUS.relief[1], TALUS.relief[2]);
        for (const Strip& s : strips) {
            const double zs = z + (rnd() - 0.5) * 1.2;
            const std::array<double, 3> normal = nrm();
            add(PlateKind::Talus, zs, dT / py, s.r, normal, -1, std::nullopt, s.shear);
            plates.back().relief = r2(relief);
        }
    }
}

// ---------------------------------------------------------------- body plates
// intersection of fields (>= 0 inside, ~ distance) with its convex corners rounded by r (no right angles)
double rmin(double r, double a, double b, double c, double d, double e) {
    if (a >= r && b >= r && c >= r && d >= r && e >= r) {
        return std::min(std::min(std::min(std::min(a, b), c), d), e);
    }
    const double p = std::max(r - a, 0.0), q = std::max(r - b, 0.0), s = std::max(r - c, 0.0),
                 t = std::max(r - d, 0.0), v = std::max(r - e, 0.0);
    return r - std::sqrt(p * p + q * q + s * s + t * t + v * v);
}
// ---------------------------------------------------------------- peeled patches (OchreV1)
/// Distance of (x, y) to the segments `E` (x0, y0, x1, y1 each); infinity without any.
double toSegments(const std::vector<double>& E, double x, double y) {
    double best = INF;
    for (std::size_t k = 0; k + 3 < E.size(); k += 4) {
        const double ax = E[k], ay = E[k + 1], dx = E[k + 2] - ax, dy = E[k + 3] - ay, l = dx * dx + dy * dy;
        const double t = l > 0 ? clamp(((x - ax) * dx + (y - ay) * dy) / l, 0, 1) : 0;
        const double ex = x - ax - t * dx, ey = y - ay - t * dy;
        best = std::min(best, ex * ex + ey * ey);
    }
    return std::sqrt(best);
}
/// The edges of `ring` as segments for toSegments.
void addEdges(std::vector<double>& E, const Ring& ring) {
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i + 1 < n; i += 2) {
        const std::size_t j = (i + 2) % n;
        E.insert(E.end(), {ring[i], ring[i + 1], ring[j], ring[j + 1]});
    }
}
/// Whether two boxes come within `reach` of each other.
bool boxesNear(const std::array<double, 4>& a, const std::array<double, 4>& b, double reach) {
    return a[0] - reach <= b[2] && b[0] - reach <= a[2] && a[1] - reach <= b[3] && b[1] - reach <= a[3];
}
/// Whether the outline of `a` comes within `reach` of the outline of `b`, or one lies in the other.
bool touches(const Ring& a, const Ring& b, double reach) {
    std::vector<double> ea, eb;
    addEdges(ea, a);
    addEdges(eb, b);
    const Rings ra{a}, rb{b};
    for (std::size_t i = 0; i + 1 < a.size(); i += 2) {
        if (core::pointInRings(rb, a[i], a[i + 1]) || toSegments(eb, a[i], a[i + 1]) < reach) {
            return true;
        }
    }
    for (std::size_t i = 0; i + 1 < b.size(); i += 2) {
        if (core::pointInRings(ra, b[i], b[i + 1]) || toSegments(ea, b[i], b[i + 1]) < reach) {
            return true;
        }
    }
    return false;
}
/// The largest distance between two vertices of a ring.
double diameter(const Ring& r) {
    double best = 0;
    for (std::size_t i = 0; i + 1 < r.size(); i += 2) {
        for (std::size_t j = i + 2; j + 1 < r.size(); j += 2) {
            const double dx = r[j] - r[i], dy = r[j + 1] - r[i + 1];
            best = std::max(best, dx * dx + dy * dy);
        }
    }
    return std::sqrt(best);
}

// The peeled patches of the body's front face (OchrePeelTable) in the free space `freeN` of its nodes (body,
// off the openings and the plates). Every candidate is an ellipse along the layers whose outline wanders,
// grown from its centre inside the free space by `marginM` and off the final outlines of the openings
// (`o.voids`) by `openingM`; only the part connected to its centre is kept.
std::vector<Peel> peels(const layout::Layout& L, const BodyOptions& o,
                        const std::vector<std::uint8_t>& freeN) {
    namespace vis = visual;
    using Channels = vis::VisualChannels;
    const OchreBody& ob = *o.ochre;
    const OchrePeelTable& T = ob.table;
    const vis::WorldFrame& F = ob.frame;
    const std::uint32_t seed = ob.seed;
    const int nx = o.nx, ny = o.ny;
    const double g = o.g, y0 = o.y0, perM = vis::unitsPerMetre;
    const double margin = T.marginM * perM, clearance = T.openingM * perM;
    const auto X = [&](int i) { return i * g; };
    const auto Y = [&](int j) { return y0 + j * g; };
    const auto at = [nx](int i, int j) {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(i);
    };
    std::vector<Peel> out;
    if (nx < 2 || ny < 2 || !(T.share > 0) || !(T.cellM > 0)) {
        return out;
    }
    const std::vector<float> D = core::chamferDT(freeN, nx, ny, g);
    const auto dAt = [&](double x, double y) { // bilinear between the nodes
        const double fx = x / g, fy = (y - y0) / g;
        const double id = clamp(std::floor(fx), 0, nx - 2), jd = clamp(std::floor(fy), 0, ny - 2);
        const double tx = clamp(fx - id, 0, 1), ty = clamp(fy - jd, 0, 1);
        const std::size_t k = at(static_cast<int>(id), static_cast<int>(jd)),
                          row = static_cast<std::size_t>(nx);
        return lerp(lerp(D[k], D[k + 1], tx), lerp(D[k + row], D[k + row + 1], tx), ty);
    };
    // (the chamfer distance overestimates the plane's by at most 8.3 %, and an opening's nodes lie at most
    // two nodes inside its outline: beyond `sure` the outline is certainly farther than the clearance)
    const double sure = 1.0824 * (clearance + 1 + 2 * g);
    std::vector<std::array<double, 4>> boxes; // of the patches kept
    std::vector<std::uint8_t> m, cm;
    std::vector<std::int32_t> lab;
    std::vector<int> stack;
    const double cell = T.cellM;
    const std::int32_t i0 = vis::latticeIndex(F.xM(0) / cell), i1 = vis::latticeIndex(F.xM(L.W) / cell);
    const std::int32_t j0 = vis::latticeIndex(F.yM(0) / cell), j1 = vis::latticeIndex(F.yM(L.H) / cell);
    for (std::int32_t cj = j0; cj <= j1; cj++) {
        for (std::int32_t ci = i0; ci <= i1; ci++) {
            if (!(vis::U(seed, ci, cj, Channels::peelKeep) < T.share)) {
                continue;
            }
            // the centre in the middle half of the cell, in this piece's world, on a free node
            const double cx = F.xUnits((ci + 0.25 + 0.5 * vis::U(seed, ci, cj, Channels::peelX)) * cell);
            const double cy = F.yUnits((cj + 0.25 + 0.5 * vis::U(seed, ci, cj, Channels::peelY)) * cell);
            if (!(cx >= 0 && cx <= L.W && cy >= y0 && cy <= Y(ny - 1))) {
                continue;
            }
            const int ic = static_cast<int>(jsm::round(cx / g)),
                      jc = static_cast<int>(jsm::round((cy - y0) / g));
            if (ic < 0 || jc < 0 || ic >= nx || jc >= ny || !freeN[at(ic, jc)] ||
                !(static_cast<double>(D[at(ic, jc)]) >= margin)) {
                continue;
            }
            // its size (small ones more often), axes along the layers and its sharp edge
            const double us = vis::U(seed, ci, cj, Channels::peelSize);
            const double size = lerp(T.sizeM[0], T.sizeM[1], us * us);
            const double a = size * perM / 2,
                         b = a / lerp(T.aspect[0], T.aspect[1], vis::U(seed, ci, cj, Channels::peelAspect));
            double slope = 0;
            if (ob.bedding) {
                const vis::BedSample bed = ob.bedding->at(cx, cy);
                slope = bed.surface >= 0 ? bed.slopeDeg : 0;
            }
            const double turn = T.turnDeg * (2 * vis::U(seed, ci, cj, Channels::peelTurn) - 1);
            const double theta = (slope + turn) * jsm::PI / 180, ct = jsm::cos(theta), st = jsm::sin(theta);
            const double lip = r2(-90 + T.lipDeg * (2 * vis::U(seed, ci, cj, Channels::peelLip) - 1));
            const double wave = std::max(0.15, size / 4); // metres: how fast the outline wanders
            // the outlines of the openings that come near
            const std::array<double, 4> box{cx - a, cy - a, cx + a, cy + a};
            std::vector<double> E;
            for (const Ring& r : o.voids) {
                if (boxesNear(core::ringBBox(r), box, clearance + 4 * g)) {
                    addEdges(E, r);
                }
            }
            // >= 0 inside the patch, about the distance to its outline in units
            const auto field = [&](double x, double y) {
                const double ex = x - cx, ey = y - cy;
                const double u = (ex * ct + ey * st) / a, v = (-ex * st + ey * ct) / b;
                const double wander =
                    T.rough * (2 * vis::N(seed, F.xM(x) / wave, F.yM(y) / wave, Channels::peelEdge) - 1);
                const double shape = (std::min(1.0, 0.82 + wander) - std::sqrt(u * u + v * v)) * b;
                const double d = dAt(x, y), free = d - margin;
                const double open = d >= sure ? INF : toSegments(E, x, y) - clearance - 1;
                return std::min({shape, free, open});
            };
            // the nodes inside, and the piece connected to the centre
            const int qa = std::max(0, static_cast<int>(std::floor((cx - a) / g)) - 1),
                      qb = std::min(nx - 1, static_cast<int>(std::ceil((cx + a) / g)) + 1);
            const int qc = std::max(0, static_cast<int>(std::floor((cy - a - y0) / g)) - 1),
                      qd = std::min(ny - 1, static_cast<int>(std::ceil((cy + a - y0) / g)) + 1);
            const int w = qb - qa + 1, h = qd - qc + 1;
            if (ic < qa || ic > qb || jc < qc || jc > qd) {
                continue;
            }
            const std::size_t cells = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
            m.assign(cells, 0);
            for (int j = qc; j <= qd; j++) {
                for (int i = qa; i <= qb; i++) {
                    if (freeN[at(i, j)] && field(X(i), Y(j)) >= 0) {
                        m[static_cast<std::size_t>(j - qc) * w + static_cast<std::size_t>(i - qa)] = 1;
                    }
                }
            }
            const int start = (jc - qc) * w + (ic - qa);
            if (!m[static_cast<std::size_t>(start)]) {
                continue;
            }
            lab.assign(cells, 0);
            lab[static_cast<std::size_t>(start)] = 1;
            stack.assign(1, start);
            int la = w, lb = -1, lc = h, ld = -1;
            while (!stack.empty()) {
                const int q = stack.back();
                stack.pop_back();
                const int qi = q % w, qj = q / w;
                la = std::min(la, qi);
                lb = std::max(lb, qi);
                lc = std::min(lc, qj);
                ld = std::max(ld, qj);
                const auto visit = [&](int n) {
                    const std::size_t u = static_cast<std::size_t>(n);
                    if (m[u] && !lab[u]) {
                        lab[u] = 1;
                        stack.push_back(n);
                    }
                };
                if (qi > 0) {
                    visit(q - 1);
                }
                if (qi + 1 < w) {
                    visit(q + 1);
                }
                if (qj > 0) {
                    visit(q - w);
                }
                if (qj + 1 < h) {
                    visit(q + w);
                }
            }
            const int bw = lb - la + 1, bh = ld - lc + 1;
            cm.assign(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh), 0);
            for (int qj = lc; qj <= ld; qj++) {
                for (int qi = la; qi <= lb; qi++) {
                    cm[static_cast<std::size_t>(qj - lc) * bw + static_cast<std::size_t>(qi - la)] =
                        lab[static_cast<std::size_t>(qj) * w + static_cast<std::size_t>(qi)] ? 1 : 0;
                }
            }
            const trace::Inside inside = [&](double x, double y) { return field(x, y) >= 0; };
            const Rings rings = trace::gridContours(X(qa + la), Y(qc + lc), bw, bh, g, cm, inside, 4, 0.6);
            // one outline without a hole, 0.5 to 4 m across and not a sliver
            if (rings.size() != 1 || !(core::ringArea(rings[0]) > 0)) {
                continue;
            }
            Ring ring = roundRing(rings[0]);
            const double across = diameter(ring), area = core::ringArea(ring);
            if (!(across >= T.sizeM[0] * perM && across <= T.sizeM[1] * perM) ||
                !(area >= 0.2 * jsm::PI / 4 * across * across)) {
                continue;
            }
            // exactly clear of the openings (the nearest points of two outlines include a vertex of one of
            // them) and of the patches kept before it
            const std::array<double, 4> rb = core::ringBBox(ring);
            bool clear = true;
            std::vector<double> own;
            addEdges(own, ring);
            const Rings self{ring};
            for (std::size_t i = 0; i + 1 < ring.size() && clear; i += 2) {
                clear = toSegments(E, ring[i], ring[i + 1]) >= clearance;
            }
            for (std::size_t k = 0; k + 3 < E.size() && clear; k += 4) {
                clear =
                    !core::pointInRings(self, E[k], E[k + 1]) && toSegments(own, E[k], E[k + 1]) >= clearance;
            }
            for (std::size_t k = 0; k < boxes.size() && clear; k++) {
                clear = !boxesNear(boxes[k], rb, margin) || !touches(out[k].ring, ring, margin);
            }
            if (!clear) {
                continue;
            }
            boxes.push_back(rb);
            out.push_back({std::move(ring), lip, ci, cj});
        }
    }
    return out;
}
} // namespace

std::vector<Plate> build(const layout::Layout& L, const BuildOptions& opts) {
    Builder builder(L, opts);
    // ---------------------------------------------------------------- cap
    for (const layout::Surface& S : L.surfs) {
        builder.buildCap(S);
    }
    builder.buildTalus();
    return std::move(builder.plates);
}

// BODY PLATES (kind "bodyPlate", see BODY_PLATES): a few large flakes laid over the body below the cap, lying
// along the bedding (the sets of layout::setAt: the beds the differential erosion wears back), not along the
// ribs. Every bed (set) is cracked into cells BODY_PLATES.len apart; a share of the cells carries a plate. A
// plate covers its cell from just below the top of the set down to the soft bed at its bottom (left open: the
// body shows there, in the plate's shadow), cut by the openings of the body (a hole in the plate around every
// opening, `margin` away) and kept off the body's outline and the other plates. The pieces of a cell that are
// small or narrow (on a thin rib) are dropped: only large plates remain. Visual only: the collision and the
// walk lines come from the layout.
BodyFlakes body(const layout::Layout& L, const BodyOptions& o) {
    const BodyPlatesTable& BP = o.style;
    if (!(BP.share > 0) && !o.ochre) {
        return {};
    }
    const int nx = o.nx, ny = o.ny;
    const double g = o.g, y0 = o.y0, py = orElse(o.py, 0.4), zBody = o.zBody;
    Mulberry32 rnd(jsm::toUint32(L.seed * 2654435761.0) ^ 0x6b0d1u);
    const std::int32_t seed = jsm::toInt32(L.seed * 31 + 0x5b1);
    const auto X = [&](int i) { return i * g; };
    const auto Y = [&](int j) { return y0 + j * g; };
    const auto at = [nx](int i, int j) {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(i);
    };
    const std::size_t N = static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny);
    // 1. free nodes: body, not in an opening, not under another plate
    std::vector<std::uint8_t> freeN(N);
    for (std::size_t k = 0; k < N; k++) {
        freeN[k] = o.mask[k] ? 1 : 0;
    }
    const auto clearIn = [&](std::vector<std::uint8_t>& freeMask, const Ring& ring) {
        const std::array<double, 4> b = core::ringBBox(ring);
        const double i0 = std::max(0.0, std::floor(b[0] / g)),
                     i1 = std::min<double>(nx - 1, std::ceil(b[2] / g));
        const double j0 = std::max(0.0, std::floor((b[1] - y0) / g)),
                     j1 = std::min<double>(ny - 1, std::ceil((b[3] - y0) / g));
        if (!(i0 <= i1) || !(j0 <= j1)) { // (an empty ring: no node)
            return;
        }
        const Rings one{ring};
        for (int j = static_cast<int>(j0); j <= static_cast<int>(j1); j++) {
            for (int i = static_cast<int>(i0); i <= static_cast<int>(i1); i++) {
                const std::size_t k = at(i, j);
                if (freeMask[k] && core::pointInRings(one, X(i), Y(j))) {
                    freeMask[k] = 0;
                }
            }
        }
    };
    for (const Ring& r : o.voids) {
        clearIn(freeN, r);
    }
    for (const Plate& p : o.plates) {
        clearIn(freeN, p.ring);
    }
    // OchreV1: the peeled patches keep to the same free space, less the plates made here (not to the
    // bedding's jumps: a patch is no plate that would step with them)
    BodyFlakes made;
    std::vector<std::uint8_t> freePeel;
    if (o.ochre) {
        freePeel = freeN;
    }
    const auto peeled = [&]() {
        if (o.ochre) {
            for (const Plate& p : made.plates) {
                clearIn(freePeel, p.ring);
            }
            made.peels = peels(L, o, freePeel);
        }
        return std::move(made);
    };
    if (!(BP.share > 0)) {
        return peeled();
    }
    int jMin = ny, jMax = -1, iMin = nx, iMax = -1;
    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            if (freeN[at(i, j)]) {
                jMin = std::min(jMin, j);
                jMax = std::max(jMax, j);
                iMin = std::min(iMin, i);
                iMax = std::max(iMax, i);
            }
        }
    }
    if (jMax < 0) {
        return peeled();
    }
    // 2. the bedding depth on a coarse grid (every `cs` nodes; it is smooth), NaN off the front rock; only at
    // the corners of the coarse cells with free nodes and of their neighbours (a large world is mostly air or
    // covered; the jumps below and the bisection of the outlines read the cells around the free nodes too)
    const int cs = 2, ncx = (nx - 1) / cs + 1, ncy = (ny - 1) / cs + 1;
    const auto cat = [ncx](int I, int J) {
        return static_cast<std::size_t>(J) * static_cast<std::size_t>(ncx) + static_cast<std::size_t>(I);
    };
    std::vector<float> Bd(static_cast<std::size_t>(ncx) * static_cast<std::size_t>(ncy),
                          std::numeric_limits<float>::quiet_NaN());
    std::vector<std::uint8_t> need(Bd.size());
    for (int j = jMin; j <= jMax; j++) {
        for (int i = iMin; i <= iMax; i++) {
            if (freeN[at(i, j)]) {
                const int I = i / cs, J = j / cs;
                for (int b = std::max(0, J - 1); b <= std::min(ncy - 1, J + 2); b++) {
                    for (int a = std::max(0, I - 1); a <= std::min(ncx - 1, I + 2); a++) {
                        need[cat(a, b)] = 1;
                    }
                }
            }
        }
    }
    parallelRanges(ncx, 8, [&](int begin, int end) { // column by column on several threads
        const std::size_t rows = static_cast<std::size_t>(ncy);
        std::vector<double> ys(rows), dep(rows), bd(rows);
        std::vector<layout::Region> codes(rows);
        std::vector<int> Js(rows);
        for (int I = begin; I < end; I++) {
            std::size_t n = 0;
            for (int J = 0; J < ncy; J++) {
                if (need[cat(I, J)]) {
                    Js[n] = J;
                    ys[n++] = Y(J * cs);
                }
            }
            if (!n) {
                continue;
            }
            layout::regionColumn(L, X(I * cs), std::span<const double>(ys.data(), n), codes, dep, bd);
            for (std::size_t q = 0; q < n; q++) {
                Bd[cat(I, Js[q])] = static_cast<float>(bd[q]);
            }
        }
    });
    const auto bAt = [&](double x, double y) { // bilinear over the valid corners
        const double fx = x / (g * cs), fy = (y - y0) / (g * cs);
        const double Id = clamp(std::floor(fx), 0, ncx - 2), Jd = clamp(std::floor(fy), 0, ncy - 2);
        const double tx = clamp(fx - Id, 0, 1), ty = clamp(fy - Jd, 0, 1);
        const int I = static_cast<int>(Id), J = static_cast<int>(Jd);
        double s = 0, w = 0;
        const auto acc = [&](std::size_t k, double ww) {
            const double v = Bd[k];
            if (v == v && ww > 0) {
                s += v * ww;
                w += ww;
            }
        };
        acc(cat(I, J), (1 - tx) * (1 - ty));
        acc(cat(I, J) + 1, tx * (1 - ty));
        acc(cat(I, J + 1), (1 - tx) * ty);
        acc(cat(I, J + 1) + 1, tx * ty);
        return w > 1e-6 ? s / w : NaN;
    };
    // where the bedding jumps (another surface owns the rock: a cliff, a level above) no plate crosses: those
    // coarse cells count as void (a plate across the jump would step with it)
    for (int J = 0; J + 1 < ncy; J++) {
        for (int I = 0; I + 1 < ncx; I++) {
            const double a = Bd[cat(I, J)], b = Bd[cat(I, J) + 1], c = Bd[cat(I, J + 1)],
                         d = Bd[cat(I, J + 1) + 1];
            const double lim = BP.jump * g * cs;
            if (!(std::abs(a - b) > lim || std::abs(c - d) > lim || std::abs(a - c) > lim ||
                  std::abs(b - d) > lim)) {
                continue;
            }
            for (int j = J * cs; j <= std::min(ny - 1, J * cs + cs); j++) {
                for (int i = I * cs; i <= std::min(nx - 1, I * cs + cs); i++) {
                    freeN[at(i, j)] = 0;
                }
            }
        }
    }
    // 3. distance to the void (the body's outline, its openings, the other plates), and the margin kept from
    // it
    const std::vector<float> D = core::chamferDT(freeN, nx, ny, g);
    const auto dAt = [&](double x, double y) {
        const double fx = x / g, fy = (y - y0) / g;
        const double id = clamp(std::floor(fx), 0, nx - 2), jd = clamp(std::floor(fy), 0, ny - 2);
        const double tx = clamp(fx - id, 0, 1), ty = clamp(fy - jd, 0, 1);
        const std::size_t k = at(static_cast<int>(id), static_cast<int>(jd)),
                          row = static_cast<std::size_t>(nx);
        return lerp(lerp(D[k], D[k + 1], tx), lerp(D[k + row], D[k + row + 1], tx), ty);
    };
    const auto marginAt = [&](double x, double y) {
        return lerp(BP.margin[0], BP.margin[1], clamp(0.5 + 0.5 * core::perlin(x / 45, y / 45, seed), 0, 1));
    };
    // 4. the set (bed) of every node that can carry a plate: index, depth below the set's top, set height
    // (row by row on several threads; the highest set of each range is combined afterwards)
    std::vector<std::int16_t> Jn(N, -1);
    std::vector<float> Un(N), Hn(N), Fn_(N);
    std::vector<int> rangeMax(static_cast<std::size_t>(jMax - jMin + 1), -1);
    parallelRanges(jMax - jMin + 1, 4, [&](int begin, int end) {
        int highest = -1;
        for (int j = jMin + begin; j < jMin + end; j++) {
            for (int i = iMin; i <= iMax; i++) {
                const std::size_t k = at(i, j);
                if (!freeN[k] || static_cast<double>(D[k]) < BP.margin[0]) {
                    continue;
                }
                const double x = X(i), y = Y(j);
                const std::optional<layout::BedSet> s = layout::setAt(L, x, bAt(x, y));
                if (!s) {
                    continue;
                }
                Jn[k] = static_cast<std::int16_t>(s->j);
                Un[k] = static_cast<float>(s->v * s->H);
                Hn[k] = static_cast<float>(s->H);
                Fn_[k] = static_cast<float>(static_cast<double>(D[k]) - marginAt(x, y));
                highest = std::max(highest, s->j);
            }
        }
        rangeMax[static_cast<std::size_t>(begin)] = highest;
    });
    const int setMax = *std::ranges::max_element(rangeMax);
    // the rows of every set per column (a cell scans only those)
    const int S = setMax + 1;
    const auto sat = [S](int i, int sj) {
        return static_cast<std::size_t>(i) * static_cast<std::size_t>(S) + static_cast<std::size_t>(sj);
    };
    std::vector<std::int32_t> rLo(static_cast<std::size_t>(nx) * static_cast<std::size_t>(S), ny),
        rHi(rLo.size(), -1);
    for (int j = jMin; j <= jMax; j++) {
        for (int i = iMin; i <= iMax; i++) {
            const int sj = Jn[at(i, j)];
            if (sj < 0) {
                continue;
            }
            const std::size_t q = sat(i, sj);
            if (j < rLo[q]) {
                rLo[q] = j;
            }
            if (j > rHi[q]) {
                rHi[q] = j;
            }
        }
    }
    // 5. cells: every set is cracked BP.len apart (slanted cracks, mostly leaning with the shingle
    // direction); at a crack the two plates leave a gap or overlap (the nearer one over the other: z differs
    // by at least BP.overStep)
    const double shingle = orElse(L.P.flowAngle, 0) <= 0 ? -1 : 1, U0 = 20;
    const double xA = X(iMin) - BP.len[1], xB = X(iMax) + BP.len[1];
    struct CellCrack {
        double c{}, slant{}, inset{};
    };
    std::vector<Plate>& out = made.plates;
    std::vector<std::array<double, 2>> above,
        here; // the x ranges of the plates of the bed above / of this bed
    for (int sj = 0; sj <= setMax; sj++) {
        above = std::move(here);
        here.clear();
        std::vector<CellCrack> cr;
        for (double x = xA + BP.len[0] * rnd(); x < xB; x += lerp(BP.len[0], BP.len[1], rnd())) {
            const bool over = rnd() < BP.overlap;
            CellCrack c;
            c.c = x;
            const bool with = rnd() < 0.8;
            c.slant =
                with ? shingle * lerp(BP.slant[0], BP.slant[1], rnd()) : -shingle * lerp(0.2, 0.4, rnd());
            c.inset = over ? -lerp(BP.over[0], BP.over[1], rnd()) / 2 : lerp(BP.gap[0], BP.gap[1], rnd()) / 2;
            cr.push_back(c);
        }
        std::optional<double> zPrev;
        for (std::size_t ci = 0; ci + 1 < cr.size(); ci++) {
            const CellCrack& A = cr[ci];
            const CellCrack& B = cr[ci + 1];
            // all random numbers of a cell are drawn whether it carries a plate or not (the others stay where
            // they are) under a plate of the bed above (over more than 30 % of the cell) the chance drops to
            // BP.stack x share: plates in every bed over the same stretch read as courses of a wall; a bed
            // between two plates shows the body
            double covered = 0;
            for (const std::array<double, 2>& s : above) {
                covered = covered + std::max(0.0, std::min(s[1], B.c) - std::max(s[0], A.c));
            }
            const double ov = covered / std::max(1.0, B.c - A.c);
            const bool keep = rnd() < BP.share * (ov > 0.3 ? BP.stack : 1);
            const double top = lerp(BP.top[0], BP.top[1], rnd());
            const double bot = lerp(BP.bottom[0], BP.bottom[1], rnd());
            const Profile wT = profile(rnd, A.c - 40, B.c + 40, BP.wave[1], 1);
            const Profile wB = profile(rnd, A.c - 40, B.c + 40, BP.rough[1], 1);
            // the edges lean against the bed a little (a plate is not a rectangle) and the corners are
            // rounded
            const double xm = (A.c + B.c) / 2;
            const double tT = (rnd() - 0.5) * 2 * BP.lean[0];
            const double tB = (rnd() - 0.5) * 2 * BP.lean[1];
            const double rc = lerp(BP.corner[0], BP.corner[1], rnd());
            double lift = lerp(BP.lift[0], BP.lift[1], rnd());
            if (zPrev && A.inset < 0 &&
                std::abs(lift - *zPrev) < BP.overStep) { // overlapping neighbours differ in depth
                const double st = BP.overStep * (1 + 0.5 * rnd());
                lift = *zPrev + st <= BP.lift[1] ? *zPrev + st : *zPrev - st;
            }
            zPrev = keep ? std::optional<double>(lift) : std::nullopt;
            const double depth = lerp(BP.depth[0], BP.depth[1], rnd());
            const double up = lerp(BP.up[0], BP.up[1], rnd());
            const std::array<double, 3> nrm = tiltedNormal(rnd, up, 0.6);
            if (!keep) {
                continue;
            }
            const auto lineX = [U0](const CellCrack& C, double u) { return C.c + C.slant * (u - U0); };
            // the cell field (>= 0 inside) at a node / at any point (for the bisection of the outline)
            const auto field = [&](double x, double u, double H, double d) {
                return rmin(rc, u - top - BP.wave[0] * (wT(x) - 1) - tT * (x - xm),
                            H * (1 - bot) + BP.rough[0] * (wB(x) - 1) + tB * (x - xm) - u,
                            x - lineX(A, u) - A.inset, lineX(B, u) - B.inset - x, d);
            };
            const trace::Inside inside = [&](double x, double y) {
                const double bd = bAt(x, y);
                const std::optional<layout::BedSet> s = bd == bd ? layout::setAt(L, x, bd) : std::nullopt;
                return s && s->j == sj && field(x, s->v * s->H, s->H, dAt(x, y) - marginAt(x, y)) >= 0;
            };
            // the cell's nodes on its bounding columns, then its connected pieces (4-neighbours)
            // (a set is at most ~80 high: the crack line moves by slant x (u - U0) over it)
            const int i0 = static_cast<int>(
                std::max<double>(iMin, std::floor((std::min(lineX(A, 0), lineX(A, 80)) + A.inset - 4) / g)));
            const int i1 = static_cast<int>(
                std::min<double>(iMax, std::ceil((std::max(lineX(B, 0), lineX(B, 80)) - B.inset + 4) / g)));
            if (i1 <= i0) {
                continue;
            }
            int lo = ny, hi = -1;
            for (int i = i0; i <= i1; i++) {
                lo = std::min(lo, rLo[sat(i, sj)]);
                hi = std::max(hi, rHi[sat(i, sj)]);
            }
            if (hi < lo) {
                continue;
            }
            const int w = i1 - i0 + 1, h = hi - lo + 1;
            const std::size_t cells = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
            std::vector<std::uint8_t> m(cells);
            std::vector<float> fv(cells);
            for (int j = lo; j <= hi; j++) {
                for (int i = i0; i <= i1; i++) {
                    const std::size_t k = at(i, j);
                    if (Jn[k] != sj) {
                        continue;
                    }
                    const double f = field(X(i), Un[k], Hn[k], Fn_[k]);
                    if (f >= 0) {
                        const std::size_t q = static_cast<std::size_t>(j - lo) * static_cast<std::size_t>(w) +
                                              static_cast<std::size_t>(i - i0);
                        m[q] = 1;
                        fv[q] = static_cast<float>(f);
                    }
                }
            }
            std::vector<std::int32_t> lab(cells);
            std::vector<int> stack;
            int nLab = 0;
            for (int q0 = 0; q0 < w * h; q0++) {
                if (!m[static_cast<std::size_t>(q0)] || lab[static_cast<std::size_t>(q0)]) {
                    continue;
                }
                lab[static_cast<std::size_t>(q0)] = ++nLab;
                stack.push_back(q0);
                int cnt = 0, qa = w, qb = -1, qc = h, qd = -1;
                double coreW = 0;
                const auto visit = [&](int q) {
                    const std::size_t u = static_cast<std::size_t>(q);
                    if (m[u] && !lab[u]) {
                        lab[u] = nLab;
                        stack.push_back(q);
                    }
                };
                while (!stack.empty()) {
                    const int q = stack.back();
                    stack.pop_back();
                    const int qi = q % w, qj = (q - qi) / w;
                    cnt++;
                    coreW = std::max(coreW, static_cast<double>(fv[static_cast<std::size_t>(q)]));
                    qa = std::min(qa, qi);
                    qb = std::max(qb, qi);
                    qc = std::min(qc, qj);
                    qd = std::max(qd, qj);
                    if (qi > 0) {
                        visit(q - 1);
                    }
                    if (qi + 1 < w) {
                        visit(q + 1);
                    }
                    if (qj > 0) {
                        visit(q - w);
                    }
                    if (qj + 1 < h) {
                        visit(q + w);
                    }
                }
                // only large pieces: area, and somewhere at least 2 x minCore wide (not a strip along a thin
                // rib)
                if (cnt * g * g < BP.minArea || coreW < BP.minCore) {
                    continue;
                }
                const int bw = qb - qa + 1, bh = qd - qc + 1, L0 = nLab;
                std::vector<std::uint8_t> cm(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh));
                for (int qj = qc; qj <= qd; qj++) {
                    for (int qi = qa; qi <= qb; qi++) {
                        if (lab[static_cast<std::size_t>(qj * w + qi)] == L0) {
                            cm[static_cast<std::size_t>((qj - qc) * bw + (qi - qa))] = 1;
                        }
                    }
                }
                const Rings rings =
                    trace::gridContours(X(i0 + qa), Y(lo + qc), bw, bh, g, cm, inside, 4, 0.6);
                const Ring* outer = nullptr;
                double oa = 0;
                for (const Ring& r : rings) {
                    const double a = core::ringArea(r);
                    if (a > oa) {
                        oa = a;
                        outer = &r;
                    }
                }
                if (!outer || oa < BP.minArea * 0.7) {
                    continue;
                }
                const Rings outerOnly{*outer};
                double topY = INF, x0 = INF, x1 = -INF;
                for (std::size_t i = 0; i < outer->size(); i += 2) {
                    topY = std::min(topY, (*outer)[i + 1]);
                    x0 = std::min(x0, (*outer)[i]);
                    x1 = std::max(x1, (*outer)[i]);
                }
                const double kt = 0.8 * py * depth; // the top face recedes at the plate's ends (see SHEAR)
                const double relief =
                    clamp(BP.relief[0] * std::min(60.0, (qd - qc + 1) * g), BP.relief[1], BP.relief[2]);
                Plate p;
                p.kind = PlateKind::BodyPlate;
                p.z = r2(zBody - lift);
                p.depth = r2(depth);
                p.relief = r2(relief);
                p.ring = roundRing(*outer);
                p.normal = roundNormal(nrm);
                p.topY = r2(topY);
                p.surf = -1;
                p.shear = {{r2(x0), r2(kt), r2(x1), r2(-kt)}};
                for (const Ring& r : rings) { // holes: reversed rings inside the outline
                    if (core::ringArea(r) < 0 && core::pointInRings(outerOnly, r[0], r[1])) {
                        p.holes.push_back(roundRing(r));
                    }
                }
                out.push_back(std::move(p));
                here.push_back({x0, x1});
            }
        }
    }
    return peeled();
}

// ---------------------------------------------------------------- the ground strip
// GROUND STRIP (kind "ground", GROUND): the paving of the painted reference - one row of long flat slabs
// along the whole world, its top face level around the ground line, its front below it; the rock, its legs
// and the talus stand on it, and it shows through the arches and between the formations. Drawn behind the
// body (sortZ `sort`: the body covers the part of its top face behind the ground line, as a rock standing on
// the floor would) and in front of the gallery back walls. Visual only: below the ground line everything is
// solid already.
std::vector<Plate> ground(const layout::Layout& L, const GroundOptions& o) {
    const GroundTable& GS = o.style;
    const double py = orElse(o.py, 0.4), zBody = o.zBody, G = L.G;
    Mulberry32 rnd(jsm::toUint32(L.seed * 2654435761.0) ^ 0x9e0d5u);
    // the top face spans G - back x top .. G + (1 - back) x top; the ground line at the depth of the body's
    // front face
    const double D = GS.top / py, yF = G + (1 - GS.back) * GS.top, zs = zBody - (yF - G) / py;
    const double X0 = 0, X1 = L.W; // the world (its ends cut straight)
    const double T = lerp(GS.thick[0], GS.thick[1], rnd());
    const Profile wave = profile(rnd, X0, X1, GS.wave[1], GS.wave[0]);
    const Fn top = [yF](double) { return yF; };
    const Fn bot = [&](double x) { return yF + T * wave(x); };
    std::vector<Crack> cr;
    for (double x = X0 + lerp(GS.len[0], GS.len[1], rnd()); x < X1 - GS.len[0] * 0.5;
         x += lerp(GS.len[0], GS.len[1], rnd())) {
        Crack c;
        c.x = x;
        c.slant = (rnd() - 0.5) * 2 * GS.slant;
        c.kink = (rnd() - 0.5) * 2 * GS.kink;
        c.kt = 0.3 + 0.4 * rnd();
        c.ch = lerp(GS.chamfer[0], GS.chamfer[1], rnd());
        cr.push_back(c);
    }
    std::vector<Plate> out;
    FlakeOptions fo;
    fo.endL = 0;
    fo.endR = 0;
    fo.seg = 10;
    fo.roughBot = GS.rough;
    fo.kCrack = 0.5 * GS.top;
    fo.maxOff = 6;
    for (Flake& f : flakeRings(rnd, X0, X1, top, bot, cr, fo)) {
        const double jt = (rnd() - 0.5) * 2 * GS.jitterY;
        for (std::size_t i = 1; i < f.ring.size(); i += 2) {
            f.ring[i] += jt;
        }
        double topY = INF;
        for (std::size_t i = 1; i < f.ring.size(); i += 2) {
            topY = std::min(topY, f.ring[i]);
        }
        Plate p;
        p.kind = PlateKind::Ground;
        p.z = r2(zs + (rnd() - 0.5) * 2 * GS.jitterZ);
        p.depth = r2(D);
        p.relief = GS.relief;
        p.ring = roundRing(f.ring);
        p.normal = roundNormal(tiltedNormal(rnd, GS.up, GS.spread));
        p.topY = r2(topY);
        p.surf = -1;
        p.sortZ = GS.sort;
        if (f.shear) {
            const std::array<double, 4>& s = *f.shear;
            p.shear = {{r2(s[0]), r2(s[1]), r2(s[2]), r2(s[3])}};
        }
        out.push_back(std::move(p));
    }
    return out;
}
} // namespace prkos::terrain::plates
