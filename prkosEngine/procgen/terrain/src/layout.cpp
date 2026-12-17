// Port of src/layout.js (Rock.layout), part 1: cavities, the surface stack of a column, the bedding,
// the erosion test and the classification of a world point into a region. The generator proper
// (generate) is in layoutGenerate.cpp and layoutErosion.cpp.
// Keep the order of floating-point operations: see DETERMINISM.md.
#include "layoutInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::terrain::layout {
namespace detail {
namespace {
using core::clamp;
using core::ihash;
using core::perlin;
using core::smoothstep;

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr double Infinity = std::numeric_limits<double>::infinity();

double h01(jsm::Int32 a, jsm::Int32 b, jsm::Int32 s) {
    return static_cast<double>(ihash(a, b, s) & 0xffffu) / 65535;
}
} // namespace

// ---------------------------------------------------------------- ellipses (cavities)
Void makeVoid(VoidKind kind, double cx, double cy, double rx, double ry, double rot, double noiseAmp,
              core::Mulberry32& rnd) {
    Void e;
    e.kind = kind;
    e.cx = cx;
    e.cy = cy;
    e.rx = rx;
    e.ry = ry;
    e.rot = rot;
    e.ca = jsm::cos(rot);
    e.sa = jsm::sin(rot);
    e.through = true;
    e.s = 0.8;
    e.ox = 0;
    e.oy = 0;
    double amps[6];
    double sum = 0;
    for (int k = 2; k <= 4; k++) {
        const double a = noiseAmp * (0.4 + 0.8 * rnd()) / (k - 1);
        const double ph = rnd() * jsm::PI * 2;
        amps[2 * (k - 2)] = a * jsm::cos(ph);
        amps[2 * (k - 2) + 1] = a * jsm::sin(ph);
        sum += a;
    }
    e.A2 = amps[0];
    e.B2 = amps[1];
    e.A3 = amps[2];
    e.B3 = amps[3];
    e.A4 = amps[4];
    e.B4 = amps[5];
    e.amp = sum;
    e.R = std::max(rx, ry) * (1 + sum) + 2;
    return e;
}
} // namespace detail

// radius of an ellipse with harmonic distortion; (c, s) = cos / sin of the angle in local normalised
// coordinates
double harmR(const Void& e, double c, double s) {
    const double c2 = c * c - s * s, s2 = 2 * c * s;
    const double c3 = c * c2 - s * s2, s3 = s * c2 + c * s2;
    const double c4 = c2 * c2 - s2 * s2, s4 = 2 * s2 * c2;
    return 1 + s2 * e.A2 + c2 * e.B2 + s3 * e.A3 + c3 * e.B3 + s4 * e.A4 + c4 * e.B4;
}

double tierReach(double drop, double share) {
    const TiersTable& T = TIERS;
    share = std::clamp(share, 0.0, 2.0);
    if (!(drop >= T.minDrop) || !(share > 0)) {
        return 0;
    }
    // as many benches as the lowest tiers give, each as deep as one can be (see Generator::tiers)
    const double benches = std::max(2.0, jsm::round(drop / T.h[0])) - 1;
    return benches * std::max(T.minDepth, T.depth[1] * share);
}

double holeReach(const Layout& L, double x, double y, double near) {
    const double swarm = core::perlin(x / HOLES.period, y / HOLES.period, L.seed + 131);
    const double reach = near + HOLES.swarm * core::smoothstep(HOLES.edge[0], HOLES.edge[1], swarm);
    if (std::ranges::none_of(L.surfs, [](const Surface& S) { return S.own.holes.has_value(); })) {
        return reach;
    }
    const int si = ownerAt(L, x, y);
    if (si < 0 || !L.surfs[static_cast<size_t>(si)].own.holes) {
        return reach;
    }
    const double share = *L.surfs[static_cast<size_t>(si)].own.holes;
    return share > 0 ? reach * share : -1;
}

int ownerAt(const Layout& L, double x, double y) {
    detail::Probe q;
    if (!detail::stackAt(q, L, x)) {
        return -1;
    }
    const int r = detail::resolveY(q, y);
    return r >= 0 ? q.stkS[r] : r == -2 ? q.stkS[q.rFloor - 1] : q.stkS[0];
}
int galleryFloorAt(const Layout& L, double x, double y) {
    detail::Probe q;
    return detail::stackAt(q, L, x) && detail::resolveY(q, y) == -2 ? q.stkS[q.rFloor] : -1;
}

namespace detail {
double ellFront(Probe& q, const Void& e, double x, double y) { // < 1 inside
    const double dx = x - e.cx, dy = y - e.cy;
    const double lx = (dx * e.ca + dy * e.sa) / e.rx, ly = (-dx * e.sa + dy * e.ca) / e.ry;
    q.eLx = lx;
    q.eLy = ly;
    const double r = std::sqrt(lx * lx + ly * ly);
    if (r < 1e-9) {
        return 0;
    }
    return r / harmR(e, lx / r, ly / r);
}
double ellBack(const Probe& q, const Void& e) { // uses eLx / eLy of the last ellFront call
    const double bx = (q.eLx - e.ox) / e.s, by = (q.eLy - e.oy) / e.s;
    const double r = std::sqrt(bx * bx + by * by);
    if (r < 1e-9) {
        return 0;
    }
    return r / harmR(e, bx / r, by / r);
}
Point ellPoint(const Void& e, double th) {
    const double c = jsm::cos(th), s = jsm::sin(th);
    const double R = harmR(e, c, s);
    const double X = c * R * e.rx, Y = s * R * e.ry;
    return {e.cx + X * e.ca - Y * e.sa, e.cy + X * e.sa + Y * e.ca};
}
// offset of the tunnel's back opening (in units of the mean radius, world direction)
void setBackOffset(Void& e, double ux, double uy) {
    const double rm = std::sqrt(e.rx * e.ry);
    const double wx = ux * rm, wy = uy * rm;
    double lx = (wx * e.ca + wy * e.sa) / e.rx, ly = (-wx * e.sa + wy * e.ca) / e.ry;
    const double lim = std::max(0.0, (1 - e.amp) - e.s * (1 + e.amp) - 0.03);
    const double len = jsm::hypot(lx, ly);
    if (len > lim) {
        const double k = lim / (len != 0 ? len : 1); // len || 1
        lx *= k;
        ly *= k;
    }
    e.ox = lx;
    e.oy = ly;
}

bool underClipped(const Void& e, double x, double y, double depth, int si) {
    if (y >= e.yClip) { // false while yClip is NaN (no clip)
        return true;
    }
    if (e.xDir == 0) { // no clip at the face
        return false;
    }
    const double side = (x - e.xClip) * e.xDir; // > 0: high side of the face, < 0: towards the foot
    if (side < -(e.foot + UNDER_SIDE)) {
        return true;
    }
    return depth < e.cap && (side >= 0 || si != e.si);
}
// the COVE of an undercut (see step 5 and COVE): u = distance behind the cliff face (under the
// cantilever), v = height above the cove floor. The cove reaches `reach` behind the face at its waist
// (tw x its height, just below the cap), rounds into the cap's underside above it and narrows down to
// `U0` at its floor: the stem is narrowest under the cap and flares out to its foot, as the stems of the
// references (an anvil / mushroom), not a cave whose back wall stands vertical on its floor. In front
// of the face (u <= 0) everything up to the cap is cut (clipped at the foot)
bool inCove(const Void& e, double x, double y) {
    const double v = e.yBot - y;
    if (v < 0 || v > e.ext) {
        return false;
    }
    const double u = (x - e.xm) * e.xDir;
    if (u <= 0) {
        return true;
    }
    const double vw = e.tw * e.ext;
    double U;
    if (v <= vw) {
        U = e.U0 + (e.reach - e.U0) * (1 - jsm::pow(1 - v / vw, e.flare));
    } else {
        const double r = e.ext - vw, dz = v - vw;
        U = e.reach - r + std::sqrt(std::max(0.0, r * r - dz * dz));
    }
    return u < U;
}

// ---------------------------------------------------------------- top face (slabs) of one surface
double topSurf(const Surface& S, double x, int& tPlate) {
    const std::vector<Plate>& pls = S.plates;
    if (pls.empty() || x < S.x0 || x > S.x1) {
        return Infinity;
    }
    int i = S.plateIdx[static_cast<size_t>(toInt(x))];
    const int count = static_cast<int>(pls.size());
    if (x >= pls[static_cast<size_t>(i)].xb && i + 1 < count) {
        ++i;
    } else if (x < pls[static_cast<size_t>(i)].xa && i > 0) {
        --i;
    }
    const Plate& p = pls[static_cast<size_t>(i)];
    tPlate = i;
    double y = p.ya + (p.yb - p.ya) * (x - p.xa) / (p.xb - p.xa);
    const double eL = x - p.xa, eR = p.xb - x;
    if (eL < p.chL) {
        const double u = 1 - eL / p.chL;
        y += u * u * p.chL * 0.55;
    }
    if (eR < p.chR) {
        const double u = 1 - eR / p.chR;
        y += u * u * p.chR * 0.55;
    }
    return y + 0.9 * perlin(x * 0.11, 0.5, S.seed + 3) + 0.5 * perlin(x * 0.33, 2.5, S.seed + 4);
}
namespace {
// ceiling of the gallery below surface S (NaN = no gallery)
// up = surface directly above S in this column: at a border below two different upper levels
// the ceiling is not interpolated (that would leave a thin thread of front rock); the column
// belonging to the same upper level is used instead
double ceilAt(const Surface& S, double x, int up) {
    const int i = toInt(x);
    const size_t at = static_cast<size_t>(i);
    const double a = static_cast<double>(S.ceil[at]), b = static_cast<double>(S.ceil[at + 1]);
    if (!(a == a)) {
        return b;
    }
    if (!(b == b)) {
        return a;
    }
    const int ia = S.aboveId[at], ib = S.aboveId[at + 1];
    if (ia == ib) {
        return a + (b - a) * (x - i);
    }
    if (ia == up) {
        return a;
    }
    if (ib == up) {
        return b;
    }
    return x - i < 0.5 ? a : b;
}
} // namespace

// ---------------------------------------------------------------- surface stack in column x
// stk*: surfaces covering x, sorted top to bottom; stkC = ceiling of the gallery above each one
int stackAt(Probe& q, const Layout& L, double x) {
    int n = 0;
    if (x >= L.x0 && x <= L.x1) {
        const std::vector<int>& col = L.colList[static_cast<size_t>(toInt(x))];
        for (size_t k = 0; k < col.size() && n < Probe::stackMax; k++) {
            const Surface& S = L.surfs[static_cast<size_t>(col[k])];
            if (x < S.x0 || x > S.x1) {
                continue;
            }
            int tPlate = 0;
            const double ts = topSurf(S, x, tPlate);
            const int pl = S.plateBase + tPlate;
            int j = n++;
            while (j > 0 && q.stkT[j - 1] > ts) {
                q.stkT[j] = q.stkT[j - 1];
                q.stkS[j] = q.stkS[j - 1];
                q.stkP[j] = q.stkP[j - 1];
                j--;
            }
            q.stkT[j] = ts;
            q.stkS[j] = col[k];
            q.stkP[j] = pl;
        }
        // gallery ceiling above each surface (relative to the surface directly above it)
        for (int j = 0; j < n; j++) {
            const Surface& S = L.surfs[static_cast<size_t>(q.stkS[j])];
            double c = NaN;
            if (j > 0 && S.hasGal) {
                c = ceilAt(S, x, q.stkS[j - 1]);
                if (!(c < q.stkT[j])) {
                    c = NaN;
                }
            }
            q.stkC[j] = c;
        }
    }
    q.stkN = n;
    return n;
}
// -1 = air, -2 = gallery (rFloor = stack index of the floor), >= 0 = stack index of the surface owning
// the mass
int resolveY(Probe& q, double y) {
    const int n = q.stkN;
    if (n == 0 || y < q.stkT[0]) {
        return -1;
    }
    int m = 0;
    while (m + 1 < n && q.stkT[m + 1] <= y) {
        m++;
    }
    if (m + 1 < n) {
        const double c = q.stkC[m + 1];
        if (c == c && y > c) {
            q.rFloor = m + 1;
            return -2;
        }
    }
    // a surface without a gallery above it is buried -> the mass belongs to the surface above
    int k = m;
    while (k > 0 && !(q.stkC[k] == q.stkC[k])) {
        k--;
    }
    return k;
}

namespace {
// ---------------------------------------------------------------- blocks (convex polygons)
bool inBlock(const Block& b, double x, double y) {
    const auto& E = b.edges;
    for (size_t k = 0; k < E.size(); k += 4) {
        if (E[k] * (y - E[k + 3]) - E[k + 1] * (x - E[k + 2]) < 0) {
            return false;
        }
    }
    return true;
}
} // namespace
} // namespace detail

// ---------------------------------------------------------------- bedding: the set at a depth below
// the owning surface
std::optional<BedSet> setAt(const Layout& L, double x, double depth) {
    using namespace detail;
    if (!(depth == depth)) {
        return std::nullopt;
    }
    // rock above the first set (the datum lies below the slab top) = its top shelf
    depth = std::max(depth, CAP_BAND);
    const double seed = L.seed;
    const auto setH = [&](int j) {
        return STRATA.setHeight * (1 + STRATA.setVar * (h01(j, 17, seed) * 2 - 1)) *
               (1 + 0.18 * perlin(x / 260, j * 3.7, seed + 401));
    };
    double d0 = CAP_BAND;
    int j = 0;
    double H = setH(0);
    while (depth >= d0 + H && j < 64) {
        d0 += H;
        j++;
        H = setH(j);
    }
    return BedSet{j, (depth - d0) / H, H, STRATA.shelf / H};
}

namespace detail {
// worn back? (x, y) = a FRONT point at `depth` below its surface, `bdepth` below its bedding datum
bool eroded(const Layout& L, const Erode* erode, double x, double y, double depth, double bdepth) {
    if (!erode || !(depth >= CAP_BAND)) {
        return false;
    }
    const Erode& E = *erode;
    for (const ErodeWindow& c : E.fills) { // closed air pockets: filled back (step 11)
        const double ri = jsm::round(x - c.x0), rj = jsm::round(y - c.y0);
        if (ri >= 0 && rj >= 0 && ri < c.w && rj < c.h &&
            c.mask[static_cast<size_t>(rj) * static_cast<size_t>(c.w) + static_cast<size_t>(ri)]) {
            return false;
        }
    }
    { // kept to hold rock that would otherwise float
        const double pi = jsm::round((x - E.x0) / E.g), pj = jsm::round((y - E.y0) / E.g);
        if (pi >= 0 && pj >= 0 && pi < E.nx && pj < E.ny &&
            E.protect[static_cast<size_t>(pj) * static_cast<size_t>(E.nx) + static_cast<size_t>(pi)]) {
            return false;
        }
    }
    const std::optional<BedSet> set = setAt(L, x, bdepth);
    if (!set) { // bdepth is a number whenever depth is (the reference relies on it)
        return false;
    }
    const BedSet& s = *set;
    if (s.v < s.shelfV) { // hard shelf
        return false;
    }
    const double u = (s.v - s.shelfV) / (1 - s.shelfV); // 0 under the shelf .. 1 at the next shelf
    // the recess of a soft bed is ONE smooth concave sweep: deepest ERODE.waist below the shelf (rounding
    // into the shelf's underside), flaring out to the face at the next shelf, tangent to the face at both
    // ends (a flat profile over most of the bed cut rectangular notches: steps of vertical walls and flat
    // ledges)
    const double w = ERODE.waist, prof = u < w ? smoothstep(0, w, u) : 1 - smoothstep(w, 1, u);
    if (prof <= 0) {
        return false;
    }
    // lateral distances (bilinear)
    const double fx = (x - E.x0) / E.g, fy = (y - E.y0) / E.g;
    const double fi = clamp(std::floor(fx), 0, E.nx - 2), fj = clamp(std::floor(fy), 0, E.ny - 2);
    const double tx = clamp(fx - fi, 0, 1), ty = clamp(fy - fj, 0, 1);
    const size_t n = static_cast<size_t>(E.nx), k = static_cast<size_t>(fj) * n + static_cast<size_t>(fi);
    const auto bl = [&](const std::vector<float>& a) {
        return (static_cast<double>(a[k]) * (1 - tx) + static_cast<double>(a[k + 1]) * tx) * (1 - ty) +
               (static_cast<double>(a[k + n]) * (1 - tx) + static_cast<double>(a[k + n + 1]) * tx) * ty;
    };
    const double dl = bl(E.dL), dr = bl(E.dR);
    // width of the rock run of this row: from the solid corner nodes only (an open node has dL = dR = 0;
    // interpolating it in would make every point next to an opening look like a narrow stem and leave thin
    // slivers along its edge)
    const CF32 dL(E.dL), dR(E.dR);
    const double wid = std::max(
        {dL[k] + dR[k], dL[k + 1] + dR[k + 1], dL[k + n] + dR[k + n], dL[k + n + 1] + dR[k + n + 1]});
    const double e = ERODE.depth * E.amount * (0.75 + 0.5 * h01(s.j, 23, L.seed)) *
                     (0.85 + 0.3 * perlin(x / 140, s.j * 2.3, L.seed + 431)) * prof;
    const double stem = ERODE.minStem + 0.3 * depth; // a stem under more rock stays thicker
    // sideways only: soft beds are worn back from cliff faces, not from the ceilings of galleries below;
    // from the nearer face, faded out where little rock lies above open space below on the way from it
    // (ERODE.floor) (the least over the solid corner nodes: an open node carries no value; interpolating
    // would let it in)
    const CF32 fA(dl <= dr ? E.fL : E.fR);
    const double fv = std::min({fA[k], fA[k + 1], fA[k + n], fA[k + n + 1]});
    const double floor = smoothstep(ERODE.floor[0], ERODE.floor[1], fv);
    return std::min(dl, dr) < std::min(e * floor, std::max(0.0, (wid - stem) / 2));
}

// ================================================================ PIXEL CLASSIFICATION
// The reference also records values for a renderer that nothing reads any more (C_FF, C_FB, the normal
// C_NX / C_NY, C_TW); they are not computed here.
void classifyAt(Probe& q, const Layout& L, const Erode* E, double x, double y, bool needStack) {
    q.cId = -1;
    q.cGal = false;
    q.cDepth = NaN;
    q.cBed = NaN;
    if (E) { // small pieces the erosion cut off: fallen
        const double fi = jsm::round((x - E->x0) / E->g), fj = jsm::round((y - E->y0) / E->g);
        if (fi >= 0 && fj >= 0 && fi < E->nx && fj < E->ny &&
            E->fallen[static_cast<size_t>(fj) * static_cast<size_t>(E->nx) + static_cast<size_t>(fi)]) {
            q.cT = AIR;
            return;
        }
        for (const ErodeWindow& c : E->crumbs) { // crumbs the erosion cut off from the ground
            const double ri = jsm::round(x - c.x0), rj = jsm::round(y - c.y0);
            if (ri >= 0 && rj >= 0 && ri < c.w && rj < c.h &&
                c.mask[static_cast<size_t>(rj) * static_cast<size_t>(c.w) + static_cast<size_t>(ri)]) {
                q.cT = AIR;
                return;
            }
        }
    }
    const size_t bk = static_cast<size_t>(clamp(toInt(x / L.BK), 0, L.NB - 1));
    if (y >= L.blockMinY) {
        const std::vector<int>& lst = L.blockBk[bk];
        for (size_t k = lst.size(); k-- > 0;) {
            const Block& b = L.blocks[static_cast<size_t>(lst[k])];
            if (x < b.minx || x > b.maxx || y < b.miny || y > b.maxy) {
                continue;
            }
            if (inBlock(b, x, y)) {
                q.cT = BLOCK;
                q.cId = lst[k];
                return;
            }
        }
    }
    if (y > L.G || x < L.x0 || x > L.x1) {
        q.cT = AIR;
        return;
    }
    if (needStack) {
        stackAt(q, L, x);
    }
    const int r = resolveY(q, y);
    if (r == -1) {
        q.cT = AIR;
        return;
    }
    const double wa = L.warpA;
    const double wx = x + wa * perlin(x * 0.013, y * 0.013, L.seed + 11);
    const double wy = y + wa * perlin(x * 0.013 + 17.3, y * 0.013 + 5.1, L.seed + 12);
    if (r == -2) {
        // gallery: ceiling (slab underside), back wall, openings in it
        q.cGal = true;
        q.cId = q.stkS[q.rFloor];
        const double c = q.stkC[q.rFloor], f = q.stkT[q.rFloor];
        const double band = clamp(7 + 0.035 * (f - c), 7, 13);
        if (y < c + band) {
            q.cT = CEIL;
            return;
        }
        const std::vector<int>& lst = L.openBk[bk];
        const int gi = L.surfs[static_cast<size_t>(q.cId)].galId[static_cast<size_t>(toInt(x))];
        for (size_t k = 0; k < lst.size(); k++) {
            const Void& e = L.openings[static_cast<size_t>(lst[k])];
            if (e.gi != gi || std::abs(wx - e.cx) > e.R || std::abs(wy - e.cy) > e.R) {
                continue;
            }
            if (ellFront(q, e, wx, wy) <= 1) {
                q.cT = AIR;
                return;
            }
        }
        q.cT = DEEP;
        return;
    }
    const int plate = q.stkP[r];
    q.cDepth = y - q.stkT[r]; // depth below the top of the owning surface
    const std::vector<float>& bo = L.surfs[static_cast<size_t>(q.stkS[r])].bedOff;
    // depth below the bedding datum
    q.cBed =
        q.cDepth -
        (bo.empty()
             ? 0.0
             : static_cast<double>(
                   bo[static_cast<size_t>(clamp(jsm::round(x), 0, static_cast<double>(bo.size()) - 1))]));
    if (E && eroded(L, E, x, y, q.cDepth, q.cBed)) {
        q.cT = AIR;
        q.cDepth = q.cBed = NaN;
        return;
    }
    const std::vector<int>& lst = L.voidBk[bk];
    for (size_t k = 0; k < lst.size(); k++) {
        const Void& e = L.voids[static_cast<size_t>(lst[k])];
        if (std::abs(wx - e.cx) > e.R || std::abs(wy - e.cy) > e.R) {
            continue;
        }
        if (e.kind == VoidKind::Under) { // clipped undercut: below its floor, in front of its cliff, in a cap
            if (!underClipped(e, x, wy, q.cDepth, q.stkS[r]) && inCove(e, wx, wy)) {
                q.cT = AIR;
                return;
            }
            continue;
        }
        const double ff = ellFront(q, e, wx, wy);
        if (ff > 1) {
            continue;
        }
        q.cId = lst[k];
        const double fb = ellBack(q, e);
        q.cT = fb <= 1 ? (e.through ? AIR : BACK) : WALL;
        return;
    }
    q.cT = ROCK;
    q.cId = plate;
}

// ================================================================ REGIONS (used by the geometry layer)
// Air   = air: background, openings, undercuts and the opening of an arch
// Front = front rock (tafoni are part of it; the geometry layer cuts them out separately)
// Back  = recessed gallery rock (back wall and ceiling band of a gallery)
// Block = talus block
// Arch  = inner surface of an arch (between its front and back opening)
Region regionCode(const Probe& q, const Layout& L) {
    if (q.cT == BLOCK) {
        return Region::Block;
    }
    if (q.cGal) {
        return q.cT == AIR ? Region::Air : Region::Back;
    }
    if (q.cT == ROCK) {
        return Region::Front;
    }
    if (q.cId >= 0 && (q.cT == WALL || q.cT == BACK || q.cT == AIR)) {
        const VoidKind k = L.voids[static_cast<size_t>(q.cId)].kind;
        if (k == VoidKind::Hole) {
            return Region::Front;
        }
        if (k == VoidKind::Arch) {
            return q.cT == AIR ? Region::Air : Region::Arch;
        }
    }
    return Region::Air;
}
Region regionAt(Probe& q, const Layout& L, const Erode* E, double x, double y) {
    classifyAt(q, L, E, x, y, true);
    return regionCode(q, L);
}
// region codes (and optionally depths) for many points of one column (the surface stack is evaluated once)
void regionColumn(Probe& q, const Layout& L, const Erode* E, double x, std::span<const double> ys,
                  std::span<Region> out, std::span<double> depths, std::span<double> bdepths) {
    stackAt(q, L, x);
    for (size_t k = 0; k < ys.size(); k++) {
        classifyAt(q, L, E, x, ys[k], false);
        const Region c = regionCode(q, L);
        out[k] = c;
        if (!depths.empty()) {
            depths[k] = c == Region::Front ? q.cDepth : NaN;
        }
        if (!bdepths.empty()) {
            bdepths[k] = c == Region::Front ? q.cBed : NaN;
        }
    }
}
} // namespace detail

namespace {
const Erode* erosionOf(const Layout& L) {
    return L.erode ? &*L.erode : nullptr;
}
} // namespace

Region regionAt(const Layout& L, double x, double y) {
    detail::Probe q;
    return detail::regionAt(q, L, erosionOf(L), x, y);
}
// depth below the top of the owning surface at (x, y) for FRONT points, NaN otherwise
double depthAt(const Layout& L, double x, double y, double* out) {
    detail::Probe q;
    detail::classifyAt(q, L, erosionOf(L), x, y, true);
    const bool front = detail::regionCode(q, L) == Region::Front;
    if (out) {
        *out = front ? q.cBed : detail::NaN;
    }
    return front ? q.cDepth : detail::NaN;
}
void regionColumn(const Layout& L, double x, std::span<const double> ys, std::span<Region> out,
                  std::span<double> depths, std::span<double> bdepths) {
    detail::Probe q;
    detail::regionColumn(q, L, erosionOf(L), x, ys, out, depths, bdepths);
}
} // namespace prkos::terrain::layout
