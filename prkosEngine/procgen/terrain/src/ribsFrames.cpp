// Port of the rib gap frames of src/ribs.js (Rock.ribs.struts, voronoi, ribFrame). The closures of
// the reference that the opening potential `air` captures become a struct per frame (StrutField,
// RibField), shared by the returned Frame. Keep the order of floating-point operations: see DETERMINISM.md.
#include "parallel.hpp"
#include "prkos/procgen/terrain/ribs.hpp"
#include "prkos/procgen/terrain/trace.hpp"
#include "ribsInternal.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>

namespace prkos::terrain::ribs {
namespace {
using namespace detail;
using core::clamp;
using core::ihash;
using core::perlin;
using core::r2;
using core::smoothstep;

/// Smooth minimum of a and b: the corner between the two is rounded with a radius of about k.
double smin(double a, double b, double k) {
    const double h = jsMax(k - std::abs(a - b), 0) / k;
    return jsMin(a, b) - h * h * k / 4;
}

/// The node grid of the masks with the distance fields of a frame: what `bil`, `Dat`, `Dair` and
/// `Dcap` of the reference close over.
struct Distances {
    int nx{}, ny{};
    double g{}, y0{};
    std::vector<float> D;    ///< distance to the part's outline (world units)
    std::vector<float> airD; ///< with a cap: distance to the open air (outside the part and the cap)
    std::vector<float> capD; ///< with a cap: distance to the cap
    bool hasCap{};           ///< `Dcap != null`

    /// Distance from node `k` to the open air (Dair at a node).
    double airAt(std::size_t k) const {
        return static_cast<double>((hasCap ? airD : D)[k]);
    }

    /// bil(A)(x, y): bilinear interpolation of a node array.
    double bil(const std::vector<float>& A, double x, double y) const {
        const double fx = clamp(x / g, 0, nx - 1.001), fy = clamp((y - y0) / g, 0, ny - 1.001);
        if (!(fx >= 0) || !(fy >= 0)) {
            return NOT_A_NUMBER; // a NaN point, or a grid of one row / column: the reference reads undefined
        }
        const int i = static_cast<int>(std::floor(fx)), j = static_cast<int>(std::floor(fy));
        const double u = fx - i, v = fy - j;
        const std::size_t k = static_cast<std::size_t>(j) * nx + i;
        return (A[k] * (1 - u) + A[k + 1] * u) * (1 - v) + (A[k + nx] * (1 - u) + A[k + nx + 1] * u) * v;
    }
    double Dat(double x, double y) const {
        return bil(D, x, y);
    }
    double Dair(double x, double y) const {
        return bil(hasCap ? airD : D, x, y);
    }
    double Dcap(double x, double y) const {
        return bil(capD, x, y);
    }

    /// The common start of struts and ribFrame: the distance to the body outline and, with the cap band
    /// given, the distance to the open air (outside the body and the cap) and to the cap. The openings
    /// keep `rim` from the open air but only `capRim` from the cap, joined by a wide smooth minimum: the
    /// struts flare into the cap's underside instead of a beam of rock running along under it.
    void measure(const FrameOptions& o) {
        nx = o.nx;
        ny = o.ny;
        g = o.g;
        y0 = o.y0;
        const std::size_t N = static_cast<std::size_t>(nx) * ny;
        D = core::chamferDT(std::vector<std::uint8_t>(o.mask.begin(), o.mask.end()), nx, ny, g);
        if (!o.cap.empty()) {
            std::vector<std::uint8_t> a(N), c(N);
            for (std::size_t k = 0; k < N; k++) {
                a[k] = o.mask[k] || o.cap[k] ? 1 : 0;
                c[k] = o.cap[k] ? 0 : 1;
            }
            airD = core::chamferDT(a, nx, ny, g);
            capD = core::chamferDT(c, nx, ny, g);
            hasCap = true;
        }
    }
};
/// The masks must cover the grid (a precondition; the reference would read undefined nodes as empty).
bool validGrid(const FrameOptions& o) {
    if (o.nx < 2 || o.ny < 2) {
        return false;
    }
    const std::size_t N = static_cast<std::size_t>(o.nx) * o.ny;
    return o.mask.size() >= N && (o.cap.empty() || o.cap.size() >= N);
}
/// `ring.map(r2)` of the reversed ring: the outline of a hole.
Ring holeRing(const Ring& r) {
    Ring out = core::reverseRing(r);
    for (double& v : out) {
        v = r2(v);
    }
    return out;
}
/// `o.steps || 5`
int stepsOf(const FrameOptions& o) {
    return o.steps && *o.steps != 0 ? *o.steps : 5;
}

// ---------------------------------------------------------------- struts
// OVAL OPENINGS (option oval = radius, see VORONOI): the outline of an opening smoothed like a curve under
// curvature flow over about `radius` world units - the sharp corners of a Voronoi cell round off, its long
// sides stay - and then scaled about its centroid back to its area (the flow shrinks it), so the openings
// keep their size and number. Resampled at ~2 units first; N steps of p += 0.5 * (mean of the two
// neighbours - p) smooth like a Gaussian of sigma = spacing * sqrt(N / 2), so N = 2 * (radius / spacing)^2
Ring ovalRing(const Ring& r, double radius) {
    const int n0 = static_cast<int>(r.size() / 2);
    double per = 0;
    for (int i = 0; i < n0; i++) {
        const int j = (i + 1) % n0;
        per += jsm::hypot(r[2 * j] - r[2 * i], r[2 * j + 1] - r[2 * i + 1]);
    }
    const int n = static_cast<int>(std::max(16.0, jsm::round(per / 2)));
    const double h = per / n;
    std::vector<double> P(2 * static_cast<std::size_t>(n));
    double acc = 0;
    for (int k = 0, i = 0; k < n; k++) { // point k at arc length k * h
        const double want = k * h;
        for (;;) {
            const int j = (i + 1) % n0;
            const double sl = jsm::hypot(r[2 * j] - r[2 * i], r[2 * j + 1] - r[2 * i + 1]);
            if (acc + sl >= want || i >= n0 - 1) {
                const double t = sl > 0 ? std::min(1.0, std::max(0.0, (want - acc) / sl)) : 0;
                P[2 * k] = r[2 * i] + (r[2 * j] - r[2 * i]) * t;
                P[2 * k + 1] = r[2 * i + 1] + (r[2 * j + 1] - r[2 * i + 1]) * t;
                break;
            }
            acc += sl;
            i++;
        }
    }
    const double steps = jsMin(400, std::ceil(2 * ((radius / h) * (radius / h))));
    std::vector<double> Q(2 * static_cast<std::size_t>(n));
    for (double s = 0; s < steps; s++) {
        for (int k = 0; k < n; k++) {
            const int a = (k + n - 1) % n, b = (k + 1) % n;
            Q[2 * k] = P[2 * k] + 0.5 * ((P[2 * a] + P[2 * b]) / 2 - P[2 * k]);
            Q[2 * k + 1] = P[2 * k + 1] + 0.5 * ((P[2 * a + 1] + P[2 * b + 1]) / 2 - P[2 * k + 1]);
        }
        P = Q;
    }
    Ring out = P;
    const double A0 = std::abs(core::ringArea(r)), A1 = std::abs(core::ringArea(out));
    if (!(A1 > 0)) {
        return r;
    }
    double cx = 0, cy = 0;
    for (int k = 0; k < n; k++) {
        cx += out[2 * k];
        cy += out[2 * k + 1];
    }
    cx /= n;
    cy /= n;
    const double f = std::sqrt(A0 / A1);
    for (int k = 0; k < n; k++) {
        out[2 * k] = cx + (out[2 * k] - cx) * f;
        out[2 * k + 1] = cy + (out[2 * k + 1] - cy) * f;
    }
    return out;
}

/// A seed of the Voronoi diagram, in the frame (u along the rib direction, v across).
struct Seed {
    double u{}, v{};
    double r{}; ///< the cell size asked for at the seed
    int id{};   ///< index in StrutField::S
};
/// The cell at a point: the cell potential (> 0 inside the cell shrunk by half the strut width) and
/// the index of its seed.
struct Cell {
    double c{};
    int id{};
};

/// Everything the opening potential of struts needs.
struct StrutField : Distances {
    double G{}; ///< the ground line
    double rim{}, capRim{}, base{}, round{}, flare{}, warp{}, elong{}, wScale{};
    std::array<double, 2> wR{};
    double cellMax{}, cellMin{}, smallShare{}, solidShare{};
    double dx{}, dy{}; ///< the rib direction (y down)
    double seed{};     ///< an int32 value; `seed + n` is converted with `| 0` where it is used
    std::vector<Seed> S;
    /// Spatial hash of the seeds (cells of `hs` units in the frame): indices into S, in insertion order.
    std::unordered_map<double, std::vector<int>> H;
    double hs{};

    // the frame: rib direction d (y down), stretched space (u along d compressed by elong, v across)
    std::array<double, 2> T(double x, double y) const {
        const double wx = x + warp * perlin(x / 170, y / 170, seed + 5);
        const double wy = y + warp * perlin(x / 170 + 31.7, y / 170 + 11.3, seed + 6);
        return {(wx * dx + wy * dy) / elong, -wx * dy + wy * dx};
    }
    // cell size: cellMax, down to cellMin where the small-cell field is on (about smallShare of the area)
    double fine(double x, double y) const {
        return smallShare > 0
                   ? smoothstep(-0.15, 0.15, perlin(x / 300, y / 300, seed + 91) + (smallShare - 0.5) * 0.8)
                   : 0;
    }
    double radAt(double x, double y) const {
        return cellMax + (cellMin - cellMax) * fine(x, y);
    }
    static double hk(double i, double j) {
        return i * 100003 + j;
    }
    /// Calls f for every seed in the hash cells that the square of half size r around (u, v) touches.
    template <typename Visit> void near(double u, double v, double r, Visit&& f) const {
        const double i0 = std::floor((u - r) / hs), i1 = std::floor((u + r) / hs);
        const double j0 = std::floor((v - r) / hs), j1 = std::floor((v + r) / hs);
        for (double i = i0; i <= i1; i++) {
            for (double j = j0; j <= j1; j++) {
                const auto l = H.find(hk(i, j));
                if (l != H.end()) {
                    for (const int s : l->second) {
                        f(S[static_cast<std::size_t>(s)]);
                    }
                }
            }
        }
    }
    void addSeed(double u, double v, double r) {
        const int id = static_cast<int>(S.size());
        S.push_back({u, v, r, id});
        H[hk(std::floor(u / hs), std::floor(v / hs))].push_back(id);
    }
    // strut width between two cells (thinner between small cells)
    double width(int a, int b) const {
        const double h = unit1024(ihash(std::min(a, b), std::max(a, b), seed));
        const double f = clamp(
            (S[static_cast<std::size_t>(a)].r + S[static_cast<std::size_t>(b)].r) / (2 * cellMax), 0.7, 1);
        return (wR[0] + (wR[1] - wR[0]) * h) * f * wScale;
    }
    // the seed of the cell at (x, y)
    const Seed* owner(double x, double y) const {
        const std::array<double, 2> uv = T(x, y);
        const double u = uv[0], v = uv[1];
        const Seed* best = nullptr;
        double bd = INF;
        near(u, v, 1.5 * cellMax, [&](const Seed& s) {
            const double d = (s.u - u) * (s.u - u) + (s.v - v) * (s.v - v);
            if (d < bd) {
                bd = d;
                best = &s;
            }
        });
        return best;
    }
    double solid(double x, double y) const {
        return solidShare > 0.001
                   ? 60 * smoothstep(-0.12, 0.18,
                                     perlin(x / 260, y / 260, seed + 71) + (solidShare - 0.4) * 0.6)
                   : 0;
    }
    // the cell at (x, y): its seed and the cell potential (> 0 inside the cell shrunk by half the strut
    // width)
    std::optional<Cell> cellAt(double x, double y) const {
        const std::array<double, 2> uv = T(x, y);
        const double u = uv[0], v = uv[1];
        const Seed* best = nullptr;
        double bd = INF;
        near(u, v, 1.5 * cellMax, [&](const Seed& s) {
            const double d = (s.u - u) * (s.u - u) + (s.v - v) * (s.v - v);
            if (d < bd) {
                bd = d;
                best = &s;
            }
        });
        if (!best) {
            return std::nullopt;
        }
        double c = INF;
        near(u, v, 2.5 * cellMax, [&](const Seed& s) {
            if (&s == best) {
                return;
            }
            const double ex = s.u - best->u, ey = s.v - best->v, len = jsm::hypot(ex, ey);
            const double b =
                ((s.u - u) * (s.u - u) + (s.v - v) * (s.v - v) - bd) / (2 * len); // distance to the bisector
            if (b > 3 * cellMax) {
                return;
            }
            const double t = b - width(best->id, s.id) / 2;
            c = c == INF ? t : smin(c, t, round);
        });
        return Cell{c, best->id};
    }
    // the opening potential
    double air(double x, double y) const {
        const double rA = Dair(x, y) - rim, rC = hasCap ? Dcap(x, y) - capRim : INF, gr = G - y - base;
        const double r = jsMin(rA, rC);
        if (Dat(x, y) <= 0 || r < -round || gr < -round) {
            return jsMin(jsMin(r, gr), Dat(x, y) - 1);
        }
        const std::optional<Cell> k = cellAt(x, y);
        if (!k) {
            return jsMin(r, gr);
        }
        const double s = smin(smin(k->c, rA, round), gr, round);
        return (rC < INF ? smin(s, rC, flare) : s) - solid(x, y);
    }
};

/// A kept opening of struts: its nodes and the seed of its cell (-1 = not looked up).
struct Opening {
    std::vector<int> comp;
    int id{-1};
    bool closed{};
};
} // namespace

double Frame::air(double x, double y) const {
    if (!potential) {
        return -1e9;
    }
    if (!std::isfinite(x) || !std::isfinite(y)) {
        return NOT_A_NUMBER;
    }
    return potential(x, y);
}

// struts(layout, { mask, cap?, nx, ny, g, y0, steps?, eps?, salt?, solid?, small?, through?, blind?, scale?,
// angle?,
//     elong?, rim?, round?, warp?, widthScale?, minInner?, minBand?, minThick?, width?, capRim?, flare?,
//     base?, jitter? }) -> { holes, air(x, y), count }
//   mask = body node mask (nx x ny nodes, spacing g, first row at y0), cap = cap band node mask (same grid);
//   salt = seed salt (another part: another frame), solid = solid share at struts = 1 (default STRUTS.solid),
//   small = share of small cells 0..1 (default 0: all about `cell`), through = share of through cells
//   (default 1), blind = depth range of the blind ones, scale = cell size factor, angle = direction of the
//   cells in degrees (y down; default the rib angle), elong / rim / round / warp = STRUTS.elong / rim / round
//   / warp instead, widthScale = factor of the strut width, minInner = smallest largest distance of an
//   opening to its edge (default 0: any), minBand = smallest largest distance of an opening to the body
//   outline (default 0: any); width / capRim / flare / base = STRUTS.width / capRim / flare / base instead;
//   jitter = seeds on a jittered lattice (see below) instead of dart throwing; whole = smallest share of its
//   cell (cut only by the cap and the ground) an opening must keep (default 0: any); cluster = close openings
//   without an open neighbour cell (see below); minLen = smallest length of an opening as a multiple of its
//   width (principal axes; default 0: any); blindLen = the same for a blind opening, a shorter one goes
//   through (default 0: any); minThick = smallest thickness of a gallery ceiling with an opening (default 0:
//   any); holes = cuts [{ kind: 'hole', through, depth, ring }] (depth null when through); air(x, y) = the
//   opening potential (> 0 inside an opening, about the distance to its edge)
Frame struts(const layout::Layout& L, const FrameOptions& o) {
    const StrutsTable& C = STRUTS;
    const std::span<const std::uint8_t> mask = o.mask;
    const int nx = o.nx, ny = o.ny;
    const double g = o.g, y0 = o.y0, G = L.G;
    const layout::Params& P = L.P;
    const Frame none;
    const double amount = P.struts; // layout param: 0 = none, 1 = STRUTS.solid of the thick body stays a mass
    if (amount <= 0.01 || !validGrid(o)) {
        return none;
    }
    const auto field = std::make_shared<StrutField>();
    StrutField& F = *field;
    F.G = G;
    F.solidShare = clamp(1 - (1 - o.solid.value_or(C.solid)) * amount, 0, 1);
    F.smallShare = clamp(orElse(o.small, 0), 0, 1);
    const double throughShare = o.through ? clamp(*o.through, 0, 1) : 1;
    const std::array<double, 2> blindD = o.blind ? *o.blind : C.blind;
    const double cellMax = C.cell * orElse(o.scale, 1), cellMin = cellMax * (F.smallShare > 0 ? C.small : 1);
    F.cellMax = cellMax;
    F.cellMin = cellMin;
    const double elong = orElse(o.elong, C.elong), rim = o.rim.value_or(C.rim);
    F.elong = elong;
    F.rim = rim;
    F.wScale = orElse(o.widthScale, 1);
    const double round = orElse(o.round, C.round);
    F.round = round;
    F.warp = o.warp.value_or(C.warp);
    F.wR = o.width ? *o.width : C.width;
    const double capRim = o.capRim.value_or(C.capRim), flare = orElse(o.flare, C.flare);
    const double base = o.base.value_or(C.base);
    F.capRim = capRim;
    F.flare = flare;
    F.base = base;
    F.measure(o); // D = distance to the body outline (world units), Dair, Dcap
    const std::vector<float>& D = F.D;
    // the thick body: where an opening can be (bounding box of the candidate nodes)
    const double need = rim + 6;
    double bx0 = INF, by0 = INF, bx1 = -INF, by1 = -INF;
    int cand = 0;
    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            if (D[static_cast<std::size_t>(j) * nx + i] >= need) {
                cand++;
                const double x = i * g, y = y0 + j * g;
                if (x < bx0) {
                    bx0 = x;
                }
                if (x > bx1) {
                    bx1 = x;
                }
                if (y < by0) {
                    by0 = y;
                }
                if (y > by1) {
                    by1 = y;
                }
            }
        }
    }
    if (!cand) {
        return none;
    }
    const double salt = orElse(o.salt, 0);
    core::Mulberry32 rnd(jsm::toUint32(L.seed * 2246822519.0) ^ 0x51a7eu ^ jsm::toUint32(salt));
    const double seed = jsm::toInt32(L.seed * 7919 + 17 + salt);
    F.seed = seed;
    // the frame: rib direction d (y down), stretched space (u along d compressed by elong, v across)
    const double ang =
        (o.angle ? *o.angle : clamp(orElse(P.flowAngle, 0) * STEEPEN, -75, 75)) * jsm::PI / 180;
    F.dx = jsm::cos(ang);
    F.dy = jsm::sin(ang);
    // seeds: dart throwing (Poisson disc) over the body around the thick part, at least 0.8 x the mean cell
    // size of the two apart in the frame
    std::vector<Seed>& S = F.S;
    F.hs = cellMax;
    const double pad = cellMax, ax = bx0 - pad, ay = by0 - pad, aw = bx1 - bx0 + 2 * pad,
                 ah = by1 - by0 + 2 * pad;
    if (o.jitter) {
        // a jittered lattice instead (option jitter): rows along the rib direction `cellMax` apart in the
        // frame, every other row moved by half, each seed moved by up to jitter x cellMax - cells of about
        // one size
        const double a = cellMax, rh = a * 0.866, jitter = *o.jitter;
        const std::array<std::array<double, 2>, 4> cs{F.T(ax, ay), F.T(ax + aw, ay), F.T(ax, ay + ah),
                                                      F.T(ax + aw, ay + ah)};
        const double fu0 = jsMin(jsMin(cs[0][0], cs[1][0]), jsMin(cs[2][0], cs[3][0])) - a;
        const double fu1 = jsMax(jsMax(cs[0][0], cs[1][0]), jsMax(cs[2][0], cs[3][0])) + a;
        const double fv0 = jsMin(jsMin(cs[0][1], cs[1][1]), jsMin(cs[2][1], cs[3][1])) - a;
        const double fv1 = jsMax(jsMax(cs[0][1], cs[1][1]), jsMax(cs[2][1], cs[3][1])) + a;
        for (double j = std::floor(fv0 / rh); j * rh <= fv1; j++) {
            const double odd = jsm::toInt32(j) & 1;
            for (double i = std::floor(fu0 / a) - 1; i * a <= fu1; i++) {
                const double u =
                    (i + odd * 0.5 + (unit1024(ihash(i, j * 2 + 1, seed)) - 0.5) * 2 * jitter) * a;
                const double v = j * rh + (unit1024(ihash(i, j * 2, seed + 3)) - 0.5) * 2 * jitter * a;
                F.addSeed(
                    u, v,
                    cellMax); // (outside the body too: every cell is bounded, so `whole` can measure it)
            }
        }
    }
    const double tries = o.jitter ? 0 : std::ceil(30 * aw * ah / (cellMin * cellMin));
    for (double t = 0; t < tries; t++) {
        const double x = ax + rnd() * aw;
        const double y = ay + rnd() * ah;
        if (y > G || F.Dat(x, y) <= 0) {
            continue;
        }
        const std::array<double, 2> uv = F.T(x, y);
        const double u = uv[0], v = uv[1], r = F.radAt(x, y);
        bool ok = true;
        F.near(u, v, 0.8 * cellMax, [&](const Seed& s) {
            if (ok && jsm::hypot(s.u - u, s.v - v) < 0.4 * (r + s.r)) {
                ok = false;
            }
        });
        if (!ok) {
            continue;
        }
        F.addSeed(u, v, r);
    }
    if (S.size() < 2) {
        return none;
    }
    // openings: on a grid of 2 x the body grid (the edges are refined on the exact potential), only around
    // the thick body; connected parts of at least minArea
    const double q = 2 * g;
    const int mx = static_cast<int>(std::ceil((nx - 1) / 2.0)) + 1,
              my = static_cast<int>(std::ceil((ny - 1) / 2.0)) + 1;
    std::vector<std::uint8_t> m(static_cast<std::size_t>(mx) * my);
    const int jy0 = static_cast<int>(std::max(1.0, std::floor((by0 - y0) / q) - 1));
    const int jy1 = static_cast<int>(std::min(my - 2.0, std::ceil((by1 - y0) / q) + 1));
    const int ix0 = static_cast<int>(std::max(1.0, std::floor(bx0 / q) - 1));
    const int ix1 = static_cast<int>(std::min(mx - 2.0, std::ceil(bx1 / q) + 1));
    // the body node of a node of the coarser grid
    const auto bodyNode = [nx, ny](int i, int j) {
        return static_cast<std::size_t>(std::min(ny - 1, 2 * j)) * nx + std::min(nx - 1, 2 * i);
    };
    // (row by row on several threads; the potential of every node an opening may hold is kept for the
    // tests of the openings below)
    std::vector<double> airM(m.size(), NOT_A_NUMBER);
    parallelRanges(jy1 - jy0 + 1, 2, [&](int begin, int end) {
        for (int j = jy0 + begin; j < jy0 + end; j++) {
            for (int i = ix0; i <= ix1; i++) {
                const std::size_t k = bodyNode(i, j), n = static_cast<std::size_t>(j) * mx + i;
                if (mask[k] && D[k] > 0) {
                    airM[n] = F.air(i * q, y0 + j * q);
                    if (airM[n] > 0) {
                        m[n] = 1;
                    }
                }
            }
        }
    });
    // option whole: the area of every cell cut only by the cap and the ground (not by the rim along the
    // outline)
    std::vector<float> cellArea;
    const bool hasCellArea = truthy(o.whole);
    if (hasCellArea) {
        cellArea.assign(S.size(), 0.0f);
        const double ext = 1.5 * cellMax * elong;
        const int wi0 = static_cast<int>(std::max(0.0, std::floor((bx0 - ext) / q)));
        const int wi1 = static_cast<int>(std::min(mx - 1.0, std::ceil((bx1 + ext) / q)));
        const int wj0 = static_cast<int>(std::max(0.0, std::floor((by0 - ext - y0) / q)));
        const int wj1 = static_cast<int>(std::min(my - 1.0, std::ceil((by1 + ext - y0) / q)));
        for (int j = wj0; j <= wj1; j++) {
            for (int i = wi0; i <= wi1; i++) {
                const double x = i * q, y = y0 + j * q;
                const std::optional<Cell> k = F.cellAt(x, y);
                if (!k) {
                    continue;
                }
                const double rC = F.hasCap ? F.Dcap(x, y) - capRim : INF, s = smin(k->c, G - y - base, round);
                if ((rC < INF ? smin(s, rC, flare) : s) > 0) {
                    cellArea[static_cast<std::size_t>(k->id)] += 1.0f;
                }
            }
        }
    }
    std::vector<std::uint8_t> seen(m.size());
    std::vector<int> st;
    std::vector<Opening> kept;
    int count = 0;
    const int nodes = mx * my;
    for (int k0 = 0; k0 < nodes; k0++) {
        if (!m[static_cast<std::size_t>(k0)] || seen[static_cast<std::size_t>(k0)]) {
            continue;
        }
        std::vector<int> comp;
        st.push_back(k0);
        seen[static_cast<std::size_t>(k0)] = 1;
        while (!st.empty()) {
            const int k = st.back();
            st.pop_back();
            comp.push_back(k);
            const int i = k % mx, j = k / mx;
            const std::array<std::array<int, 2>, 4> around{{{i - 1, j}, {i + 1, j}, {i, j - 1}, {i, j + 1}}};
            for (const std::array<int, 2>& ab : around) {
                const int a = ab[0], b = ab[1];
                if (a < 0 || b < 0 || a >= mx || b >= my) {
                    continue;
                }
                const std::size_t n = static_cast<std::size_t>(b) * mx + a;
                if (m[n] && !seen[n]) {
                    seen[n] = 1;
                    st.push_back(static_cast<int>(n));
                }
            }
        }
        // (minInner: an opening must be at least that far from its edge somewhere - in a thin band of rock
        // the cells shrink to narrow slots with round ends, a chain of ovals cut out of a beam) minBand: or
        // at least that far from the body outline somewhere (a thin band: the slots lie all near it)
        // HOLES (layout.hpp): an opening nowhere near enough to the open air stays closed
        double inner = INF, band = INF, open = INF;
        for (const int k : comp) {
            open = jsMin(open, F.airAt(bodyNode(k % mx, k / mx)));
        }
        const int middle = comp[comp.size() >> 1];
        const bool farIn =
            open > layout::holeReach(L, (middle % mx) * q, y0 + (middle / mx) * q, layout::HOLES.frames);
        if (truthy(o.minInner)) {
            inner = 0;
            for (const int k : comp) {
                inner = jsMax(inner, airM[static_cast<std::size_t>(k)]);
            }
        }
        if (truthy(o.minBand)) {
            band = 0;
            for (const int k : comp) {
                band = jsMax(band, D[bodyNode(k % mx, k / mx)]);
            }
        }
        // whole: an opening the rim along the outline cut down to less than that share of its cell stays
        // closed (its edge would follow the eroded outline, a squiggle, instead of the struts) minLen: an
        // opening shorter along the ribs than minLen x its width reads as an oval socket, not a gap between
        // ribs
        bool cut = false;
        int id = -1;
        // (length / width from the principal axes of the opening: independent of its slant)
        if (truthy(o.minLen)) {
            double n = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
            for (const int k : comp) {
                const double x = (k % mx) * q, y = (k / mx) * q;
                n++;
                sx += x;
                sy += y;
                sxx += x * x;
                syy += y * y;
                sxy += x * y;
            }
            const double cxx = sxx / n - (sx / n) * (sx / n), cyy = syy / n - (sy / n) * (sy / n);
            const double cxy = sxy / n - (sx / n) * (sy / n);
            const double h = std::sqrt(((cxx - cyy) / 2) * ((cxx - cyy) / 2) + cxy * cxy);
            const double l1 = (cxx + cyy) / 2 + h, l2 = jsMax((cxx + cyy) / 2 - h, q * q / 12);
            cut = std::sqrt(l1 / l2) < *o.minLen;
        }
        if (hasCellArea || truthy(o.cluster)) {
            const int k = comp[comp.size() >> 1];
            const std::optional<Cell> c = F.cellAt((k % mx) * q, y0 + (k / mx) * q);
            id = c ? c->id : -1;
            cut = cut || !c ||
                  (hasCellArea &&
                   static_cast<double>(comp.size()) < *o.whole * cellArea[static_cast<std::size_t>(c->id)]);
        }
        // minThick: a GALLERY CEILING - a beam of the body under an upper level, below it the passage and
        // then rock again (not air down to the ground, as under an arch or a leg) - keeps an opening only
        // where it is at least that thick vertically through the opening's deepest point (the body only, the
        // cap not counted). A cell that fits into a thinner ceiling (or one of its hanging bumps) reads as an
        // oval cut out of the beam, not as a gap between ribs; smaller cells fit there more often
        double thick = INF;
        if (truthy(o.minThick)) {
            int kb = comp[0];
            double best = -INF;
            for (const int k : comp) {
                const double a = airM[static_cast<std::size_t>(k)];
                if (a > best) {
                    best = a;
                    kb = k;
                }
            }
            const int i = std::min(nx - 1, 2 * (kb % mx)), j0 = std::min(ny - 1, 2 * (kb / mx));
            const auto at = [nx, i](int j) { return static_cast<std::size_t>(j) * nx + i; };
            int ja = j0, jb = j0;
            while (ja > 0 && mask[at(ja - 1)]) {
                ja--;
            }
            while (jb < ny - 1 && mask[at(jb + 1)]) {
                jb++;
            }
            bool ceiling = false;
            for (int j = jb + 1; j < ny && y0 + j * g < G - 2; j++) {
                if (mask[at(j)] || (!o.cap.empty() && o.cap[at(j)])) {
                    ceiling = true;
                    break;
                }
            }
            if (ceiling) {
                thick = (jb - ja + 1) * g;
            }
        }
        // (a comparison with an option that is not given is false, as with `undefined` in the reference)
        if (static_cast<double>(comp.size()) * q * q < C.minArea || (o.minInner && inner < *o.minInner) ||
            (o.minBand && band < *o.minBand) || (o.minThick && thick < *o.minThick) || cut || farIn) {
            for (const int k : comp) {
                m[static_cast<std::size_t>(k)] = 0;
            }
        } else {
            count++;
            kept.push_back({std::move(comp), id, false});
        }
    }
    // cluster: an opening without an open neighbour cell (a seed within 1.75 x cell in the frame) stays
    // closed - a lone cell in a mass reads as a shape cut out of it, two or more side by side as struts
    // between openings
    if (truthy(o.cluster)) {
        bool changed = true;
        for (int pass = 0; changed && pass < 4; pass++) {
            changed = false;
            // (a neighbour counts only when it is a real opening, not a scrap of a cell: at least 2 x
            // minArea)
            std::vector<Opening*> open, big;
            for (Opening& k : kept) {
                if (k.id >= 0 && !k.closed) {
                    open.push_back(&k);
                }
            }
            const double lim = (1.75 * cellMax) * (1.75 * cellMax);
            for (Opening* k : open) {
                if (static_cast<double>(k->comp.size()) * q * q >= 2 * C.minArea) {
                    big.push_back(k);
                }
            }
            for (Opening* k : open) {
                const Seed& a = S[static_cast<std::size_t>(k->id)];
                const bool some = std::any_of(big.begin(), big.end(), [&](const Opening* n) {
                    const Seed& b = S[static_cast<std::size_t>(n->id)];
                    return n != k && n->id != k->id &&
                           (b.u - a.u) * (b.u - a.u) + (b.v - a.v) * (b.v - a.v) < lim;
                });
                if (some) {
                    continue;
                }
                k->closed = true;
                changed = true;
                count--;
                for (const int c : k->comp) {
                    m[static_cast<std::size_t>(c)] = 0;
                }
            }
        }
    }
    if (!count) {
        return none;
    }
    const std::shared_ptr<const StrutField> shared = field;
    const Rings rings = trace::gridContours(
        0, y0, mx, my, q, m, [&F](double x, double y) { return F.air(x, y) > 0; }, stepsOf(o),
        orElse(o.eps, 0.5));
    // through or blind per cell (the seed that owns the opening's centroid; a Voronoi cell is convex in the
    // frame)
    Frame frame;
    for (const Ring& r0 : rings) {
        const double A = core::ringArea(r0);
        if (A <= C.minArea * 0.5) {
            continue;
        }
        const Ring r = truthy(o.oval) ? ovalRing(r0, *o.oval) : r0;
        double cx = 0, cy = 0;
        for (std::size_t i = 0, n = r.size(); i < n; i += 2) {
            const std::size_t j = (i + 2) % n;
            const double w = r[i] * r[j + 1] - r[j] * r[i + 1];
            cx += (r[i] + r[j]) * w;
            cy += (r[i + 1] + r[j + 1]) * w;
        }
        const Seed* own = F.owner(cx / (6 * A), cy / (6 * A));
        const int id = own ? own->id : 0;
        const bool large =
            A > C.blindArea; // (by the opening's area: a small seed can still own a large cell)
        // blindLen: a blind opening must be at least that long for its width (principal axes of the ring), a
        // shorter one goes through - a short dark cavity reads as an eye socket, a long one as a slot between
        // two ribs
        bool longEnough = true;
        if (truthy(o.blindLen)) {
            double n = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
            for (std::size_t i = 0; i < r.size(); i += 2) {
                const double x = r[i], y = r[i + 1];
                n++;
                sx += x;
                sy += y;
                sxx += x * x;
                syy += y * y;
                sxy += x * y;
            }
            const double cxx = sxx / n - (sx / n) * (sx / n), cyy = syy / n - (sy / n) * (sy / n);
            const double cxy = sxy / n - (sx / n) * (sy / n);
            const double h = std::sqrt(((cxx - cyy) / 2) * ((cxx - cyy) / 2) + cxy * cxy);
            longEnough = (cxx + cyy) / 2 + h >= *o.blindLen * *o.blindLen * jsMax((cxx + cyy) / 2 - h, 1e-6);
        }
        const bool through =
            throughShare >= 1 || large || !longEnough || unit1024(ihash(id, 7, seed)) < throughShare;
        Hole hole;
        hole.kind = HoleKind::Hole;
        hole.through = through;
        if (!through) {
            hole.depth = r2(blindD[0] + (blindD[1] - blindD[0]) * unit1024(ihash(id, 13, seed)));
        }
        hole.ring = holeRing(r);
        frame.holes.push_back(std::move(hole));
    }
    frame.count = static_cast<int>(frame.holes.size());
    frame.potential = [shared](double x, double y) { return shared->air(x, y); };
    return frame;
}

// ---------------------------------------------------------------- Voronoi ribs
// VORONOI (layout param ribStyle = 2, the default with rib gaps): RIBS THAT FOLLOW A VORONOI PATTERN. The
// parallel ribs (RIBS) read as too regular, a net of round cells as holes cut into a mass. Here the cells are
// stretched `elong` x along the rib direction, so their edges - the ribs, straight beams 18..26 wide - run
// roughly along it, a little off it each, and meet at nodes where a rib forks or two ribs join; between them
// the long openings. The seeds sit on a jittered lattice (`cell` apart across the ribs, moved by up to
// `jitter` x cell; outside the body too), with no warp, no solid patches and no small cells, so every rib is
// straight and every node is a real fork. The ribs flare into the cap (`flare`) and the openings keep
// `capRim` below it (the cap plates are drawn lower in the projection). An opening less than `minInner` deep
// anywhere stays closed (a sliver along the cap or the outline), and so does one shorter than `minLen` x its
// width (0: off - it closed the good polygonal cells too). A blind opening shorter than `blindLen` x its
// width goes through: short dark cavities read as eye sockets, the see-through ones as gaps between ribs (the
// elongation alone did not tell the sockets from the good cells: 1.7..2.5 vs 1.3..2.1). The gallery back
// walls keep the colonnade of RIBS with the pillars moved by up to `pillarJitter` x their pitch (openings
// less than 12 deep closed: two pillars moved together left a slit). MORE, SMALLER OPENINGS: cells 60 (were
// 80), openings kept from 6 deep (were 10) and 18 below the cap (were 22) - smaller cells closed more often
// under the old limits, so the count fell. A gallery ceiling keeps an opening only where it is at least
// `minThick` thick (see struts): smaller cells fitted into its hanging bumps as ovals. With that rule the
// band an opening needs (`ribBand`, instead of STRUTS.ribBand 34 when the caller asks for one) is 20: at 34
// the spans over the arches and legs of a hill stayed blank masses, and a narrower band alone (20..28) let
// ovals into the gallery ceilings. Options kept for experiments: `whole` (close openings the outline rim cut
// down to less than that share of their cell) and `cluster` (close lone openings). PAINTED HOLES: the
// openings are smooth ovals and every one is see-through. `oval` = radius of the smoothing of every outline
// (see ovalRing), `through` = share of see-through openings instead of the layout param throughRatio (blind
// slots read as dark sockets; the layout keeps its own voids, so the collision does not change)
// voronoi(layout, options as struts) -> as struts
Frame voronoi(const layout::Layout& L, const FrameOptions& o) {
    const VoronoiTable& V = VORONOI;
    FrameOptions merged = o; // Object.assign({}, o, { ... })
    merged.warp = 0;
    merged.solid = 0;
    merged.small = 0;
    merged.jitter = V.jitter;
    merged.scale = orElse(o.scale, 1) * V.cell / STRUTS.cell;
    merged.elong = V.elong;
    merged.round = V.round;
    merged.flare = V.flare;
    merged.capRim = V.capRim;
    merged.width = V.width;
    merged.minInner = std::max(orElse(o.minInner, 0), V.minInner);
    merged.minThick = V.minThick;
    merged.minBand = truthy(o.minBand) ? V.ribBand : 0;
    merged.whole = V.whole;
    merged.cluster = V.cluster;
    merged.minLen = V.minLen;
    merged.blindLen = V.blindLen;
    merged.oval = V.oval;
    merged.through = V.through ? V.through : o.through;
    return struts(L, merged);
}

// ---------------------------------------------------------------- clean ribs
namespace {
/// The middle and the half width of the gap between two neighbouring ribs.
struct Gap {
    double vc{}, hw{};
};

/// Everything the opening potential of ribFrame needs.
struct RibField : Distances {
    double G{}; ///< the ground line
    double rim{}, capRim{}, round{}, bridge{}, wide{}, pitch{}, vOff{}, jit{};
    std::array<double, 2> wR{};
    double dx{}, dy{}; ///< the rib direction (y down)
    double seed{};     ///< an int32 value
    std::optional<std::array<double, 3>> bend;
    std::optional<std::array<double, 2>> waist;
    /// Per gap (its index k): the y of its horizontal bands.
    std::unordered_map<double, std::vector<double>> bands;

    double h01(jsm::Int32 a, jsm::Int32 b) const {
        return unit1024(ihash(a, b, seed));
    }
    // the frame: > 0 inside it, about the distance to its inner edge
    double clear(double x, double y) const {
        return jsMin(jsMin(jsMin(Dat(x, y) - 1, Dair(x, y) - rim), hasCap ? Dcap(x, y) - capRim : INF),
                     G - y - RIBS.base);
    }
    double ribV(double k) const {
        return vOff + k * pitch + (h01(k, 3) - 0.5) * 2 * jit * pitch;
    }
    double ribW(double k) const {
        return wR[0] + (wR[1] - wR[0]) * h01(k, 5);
    }
    // the gap at v (between the ribs k and k + 1): its middle and half width
    double gapK(double v) const {
        double k = std::floor((v - vOff) / pitch);
        while (v < ribV(k)) {
            k--;
        }
        while (v >= ribV(k + 1)) {
            k++;
        }
        return k;
    }
    Gap gap(double k) const {
        const double a = ribV(k) + ribW(k) / 2, b = ribV(k + 1) - ribW(k + 1) / 2;
        return {(a + b) / 2, (b - a) / 2 * wide};
    }
    // BENT pillars (o.bend = [amplitude, wavelength along, wavelength across]): the rib lines are moved
    // across by a smooth noise of both coordinates, so each rib curves its own way (straight parallel pillars
    // read as an aqueduct); WAIST (o.waist = [share, distance]): the gaps narrow by up to that share within
    // `distance` of the frame, the ribs flare into the ceiling and the floor
    double vAt(double x, double y) const {
        const double v = -x * dy + y * dx;
        return bend ? v - (*bend)[0] * perlin((x * dx + y * dy) / (*bend)[1], v / (*bend)[2], seed + 7) : v;
    }
    double air(double x, double y) const {
        const double v = vAt(x, y), k = gapK(v);
        const Gap gp = gap(k);
        const double cl = clear(x, y);
        const double hw = waist ? gp.hw * (1 - (*waist)[0] * (1 - smoothstep(0, (*waist)[1], cl))) : gp.hw;
        double a = smin(hw - std::abs(v - gp.vc), cl, round);
        const auto ys = bands.find(k);
        if (ys != bands.end()) {
            for (const double yt : ys->second) {
                a = smin(a, std::abs(y - yt) - bridge / 2, round);
            }
        }
        return a;
    }
};
} // namespace

// RIBS (layout param ribStyle = 1): the thick rock is a FRAME - the cap above, a rim along the lower outline,
// and between them a row of PARALLEL STRAIGHT RIBS along the rib direction. The openings are not shapes of
// their own (an ellipse cut into a mass reads as a hole, not as the gap between two ribs): an opening is what
// is left of the gap between two neighbouring ribs inside the frame. Its long sides are the straight edges of
// the two ribs, its ends follow the frame (`capRim` below the cap - the cap plates are drawn lower in the
// projection, with less the gap ran in under them -, `rim` from the open air, `base` above the ground), and
// the corners get fillets of radius ~`round` (a smooth minimum), so every rib flares into the cap and the rim
// like a column. The ribs are `pitch` apart (each moved by at most `jitter` x pitch, no noise), `width` wide.
// A gap that runs on for more than `len` is tied by horizontal bands `bridge` high (n - 1 bands, evenly
// spaced, for n x len). Where the rock is too thin the frame stays closed, and so does an opening shorter
// than `minLen` x its width (there the fillets would round it into a cut-out oval). Visual only, like the
// strut frame. ribFrame(layout, { mask, cap?, nx, ny, g, y0, salt?, angle?, scale?, density?, amount?,
// pitch?, width?, len?,
//     bridge?, round?, rim?, capRim?, minLen?, minInner?, jitter?, through?, blind?, bend?, waist? })
//     -> { holes, air(x, y), count }   (the result as in struts)
//   angle = rib direction in degrees (y down; default the rib angle), scale = factor of the pitch, density =
//   hole density (0..1.5: shorter stretches between the bands), amount = the layout param struts (0 = no
//   frame, < 1 narrower gaps / wider ribs), pitch / width / len / bridge / round / rim / capRim / minLen /
//   minInner / jitter instead of the RIBS values (len Infinity: no bands - the pillars of a back wall),
//   through / blind as in struts, bend / waist: bent ribs that flare into the frame (see PILLARS; without
//   bands only)
Frame ribFrame(const layout::Layout& L, const FrameOptions& o) {
    const RibsTable& C = RIBS;
    const StrutsTable& S0 = STRUTS;
    const std::span<const std::uint8_t> mask = o.mask;
    const int nx = o.nx, ny = o.ny;
    const double g = o.g, y0 = o.y0, G = L.G;
    const layout::Params& P = L.P;
    const Frame none;
    const double amount = o.amount ? *o.amount : P.struts;
    if (amount <= 0.01 || !validGrid(o)) {
        return none;
    }
    const auto field = std::make_shared<RibField>();
    RibField& F = *field;
    F.G = G;
    const double sc = orElse(o.scale, 1), dens = clamp(o.density.value_or(0.45), 0, 1.5);
    const double pitch = orElse(o.pitch, C.pitch) * (truthy(o.pitch) ? 1 : sc);
    F.pitch = pitch;
    F.wR = o.width ? *o.width : C.width;
    const double len = o.len ? *o.len : C.len * (1.3 - 0.6 * dens), bridge = o.bridge.value_or(C.bridge);
    F.bridge = bridge;
    const double rim = o.rim.value_or(C.rim), capRim = o.capRim.value_or(C.capRim),
                 round = orElse(o.round, C.round);
    F.rim = rim;
    F.capRim = capRim;
    F.round = round;
    const double throughShare = o.through ? clamp(*o.through, 0, 1) : 1;
    const std::array<double, 2> blindD = o.blind ? *o.blind : S0.blind;
    F.wide = clamp(0.4 + 0.6 * amount, 0.4, 1.3); // gap width factor from the struts param
    F.measure(o);
    const std::vector<float>& D = F.D;
    // the ribs: u along them, v across (y down)
    const double ang =
        (o.angle ? *o.angle : clamp(orElse(P.flowAngle, 0) * STEEPEN, -75, 75)) * jsm::PI / 180;
    const double dx = jsm::cos(ang), dy = jsm::sin(ang);
    F.dx = dx;
    F.dy = dy;
    double u0 = INF, u1 = -INF, v0 = INF, v1 = -INF, bx0 = INF, by0 = INF, bx1 = -INF, by1 = -INF;
    int cand = 0;
    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            if (D[static_cast<std::size_t>(j) * nx + i] >= rim + 4) {
                const double x = i * g, y = y0 + j * g, u = x * dx + y * dy, v = -x * dy + y * dx;
                cand++;
                if (u < u0) {
                    u0 = u;
                }
                if (u > u1) {
                    u1 = u;
                }
                if (v < v0) {
                    v0 = v;
                }
                if (v > v1) {
                    v1 = v;
                }
                if (x < bx0) {
                    bx0 = x;
                }
                if (x > bx1) {
                    bx1 = x;
                }
                if (y < by0) {
                    by0 = y;
                }
                if (y > by1) {
                    by1 = y;
                }
            }
        }
    }
    if (!cand) {
        return none;
    }
    const double seed = jsm::toInt32(L.seed * 7919 + 23 + orElse(o.salt, 0));
    F.seed = seed;
    F.vOff = F.h01(1, 2) * pitch;
    F.jit = o.jitter.value_or(C.jitter);
    // the bands: in each gap, the stretches of its middle line inside the frame; one longer than len gets n -
    // 1 horizontal bands, evenly spaced
    const double STEP = 3;
    if (std::isfinite(len)) {
        const double k1 = F.gapK(v1) + 1;
        for (double k = F.gapK(v0) - 1; k <= k1; k++) {
            const Gap gp = F.gap(k);
            const double vc = gp.vc, hw = gp.hw;
            if (hw < 4) {
                continue;
            }
            std::vector<double> ys;
            bool open = false; // `s !== null`
            double s = 0, last = 0;
            for (double u = u0 - 2 * rim;; u += STEP) {
                const bool end = u > u1 + 2 * rim,
                           good = !end && F.clear(u * dx - vc * dy, u * dy + vc * dx) > 0;
                if (good) {
                    if (!open) {
                        s = u;
                        open = true;
                    }
                    last = u;
                }
                if ((!good || end) && open) {
                    const double R = last - s, n = std::max(1.0, jsm::round((R + bridge) / (len + bridge)));
                    for (double i = 1; i < n; i++) {
                        const double ut = s + i * R / n;
                        ys.push_back(ut * dy + vc * dx);
                    }
                    open = false;
                }
                if (end) {
                    break;
                }
            }
            if (!ys.empty()) {
                F.bands[k] = std::move(ys);
            }
        }
    }
    F.bend = o.bend;
    F.waist = o.waist;
    // the openings: on a grid of 2 x the body grid around the frame (edges refined on the exact potential);
    // connected parts of at least STRUTS.minArea and at least minInner deep
    const double q = 2 * g;
    const int mx = static_cast<int>(std::ceil((nx - 1) / 2.0)) + 1,
              my = static_cast<int>(std::ceil((ny - 1) / 2.0)) + 1;
    std::vector<std::uint8_t> m(static_cast<std::size_t>(mx) * my);
    std::vector<float> av(m.size());
    const int jy0 = static_cast<int>(std::max(1.0, std::floor((by0 - y0) / q) - 1));
    const int jy1 = static_cast<int>(std::min(my - 2.0, std::ceil((by1 - y0) / q) + 1));
    const int ix0 = static_cast<int>(std::max(1.0, std::floor(bx0 / q) - 1));
    const int ix1 = static_cast<int>(std::min(mx - 2.0, std::ceil(bx1 / q) + 1));
    for (int j = jy0; j <= jy1; j++) {
        for (int i = ix0; i <= ix1; i++) {
            const std::size_t k =
                static_cast<std::size_t>(std::min(ny - 1, 2 * j)) * nx + std::min(nx - 1, 2 * i);
            if (!mask[k] || D[k] <= 0) {
                continue;
            }
            const double a = F.air(i * q, y0 + j * q);
            if (a > 0) {
                m[static_cast<std::size_t>(j) * mx + i] = 1;
                av[static_cast<std::size_t>(j) * mx + i] = static_cast<float>(a);
            }
        }
    }
    std::vector<std::uint8_t> seen(m.size());
    std::vector<int> st;
    int count = 0;
    const int nodes = mx * my;
    for (int k0 = 0; k0 < nodes; k0++) {
        if (!m[static_cast<std::size_t>(k0)] || seen[static_cast<std::size_t>(k0)]) {
            continue;
        }
        std::vector<int> comp;
        st.push_back(k0);
        seen[static_cast<std::size_t>(k0)] = 1;
        double deep = 0, open = INF, cu0 = INF, cu1 = -INF, cv0 = INF, cv1 = -INF;
        while (!st.empty()) {
            const int k = st.back();
            st.pop_back();
            comp.push_back(k);
            deep = jsMax(deep, av[static_cast<std::size_t>(k)]);
            const int i = k % mx, j = k / mx;
            open = jsMin(open, F.airAt(static_cast<std::size_t>(std::min(ny - 1, 2 * j)) * nx +
                                       std::min(nx - 1, 2 * i)));
            const double x = i * q, y = y0 + j * q, cu = x * dx + y * dy, cv = -x * dy + y * dx;
            if (cu < cu0) {
                cu0 = cu;
            }
            if (cu > cu1) {
                cu1 = cu;
            }
            if (cv < cv0) {
                cv0 = cv;
            }
            if (cv > cv1) {
                cv1 = cv;
            }
            const std::array<std::array<int, 2>, 4> around{{{i - 1, j}, {i + 1, j}, {i, j - 1}, {i, j + 1}}};
            for (const std::array<int, 2>& ab : around) {
                const int a = ab[0], b = ab[1];
                if (a < 0 || b < 0 || a >= mx || b >= my) {
                    continue;
                }
                const std::size_t n = static_cast<std::size_t>(b) * mx + a;
                if (m[n] && !seen[n]) {
                    seen[n] = 1;
                    st.push_back(static_cast<int>(n));
                }
            }
        }
        // a gap opening is long along its ribs: a short one (the frame too thin there) would read as a
        // cut-out oval; one nowhere near enough to the open air stays closed (HOLES in layout.hpp)
        const int middle = comp[comp.size() >> 1];
        const bool farIn =
            open > layout::holeReach(L, (middle % mx) * q, y0 + (middle / mx) * q, layout::HOLES.frames);
        const bool isShort = cu1 - cu0 < o.minLen.value_or(C.minLen) * (cv1 - cv0 + q);
        if (static_cast<double>(comp.size()) * q * q < S0.minArea || deep < o.minInner.value_or(C.minInner) ||
            isShort || farIn) {
            for (const int k : comp) {
                m[static_cast<std::size_t>(k)] = 0;
            }
        } else {
            count++;
        }
    }
    if (!count) {
        return none;
    }
    const std::shared_ptr<const RibField> shared = field;
    const Rings rings = trace::gridContours(
        0, y0, mx, my, q, m, [&F](double x, double y) { return F.air(x, y) > 0; }, stepsOf(o),
        orElse(o.eps, 0.5));
    Frame frame;
    for (const Ring& r : rings) {
        const double A = core::ringArea(r);
        if (A <= S0.minArea * 0.5) {
            continue;
        }
        double cx = 0, cy = 0;
        for (std::size_t i = 0, n = r.size(); i < n; i += 2) {
            const std::size_t j = (i + 2) % n;
            const double w = r[i] * r[j + 1] - r[j] * r[i + 1];
            cx += (r[i] + r[j]) * w;
            cy += (r[i + 1] + r[j + 1]) * w;
        }
        cx /= 6 * A;
        cy /= 6 * A;
        const std::uint32_t id =
            ihash(F.gapK(F.vAt(cx, cy)), jsm::round(cy / 40), seed); // the gap and the height of the opening
        const bool through =
            throughShare >= 1 || A > S0.blindArea || unit1024(ihash(id, 7, seed)) < throughShare;
        Hole hole;
        hole.kind = HoleKind::Hole;
        hole.through = through;
        if (!through) {
            hole.depth = r2(blindD[0] + (blindD[1] - blindD[0]) * unit1024(ihash(id, 13, seed)));
        }
        hole.ring = holeRing(r);
        frame.holes.push_back(std::move(hole));
    }
    frame.count = static_cast<int>(frame.holes.size());
    frame.potential = [shared](double x, double y) { return shared->air(x, y); };
    return frame;
}
} // namespace prkos::terrain::ribs
