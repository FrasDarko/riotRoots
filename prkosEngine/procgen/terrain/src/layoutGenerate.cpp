// Port of src/layout.js (Rock.layout), part 2: generate(), steps 0 to 10. Step 11 (the differential
// erosion) is in layoutErosion.cpp, the point classification in layout.cpp.
//
// The reference's generate() is one function with nested closures. Here it is the class Generator: the
// variables the closures share are its members and every numbered step is one member function, in the
// reference's order. Inside a step the statements, and above all the calls of rnd(), keep their order.
// Keep the order of floating-point operations: see DETERMINISM.md.
#include "layoutInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace prkos::terrain::layout {
namespace {
using namespace detail;
using core::blur1D;
using core::chamferDT;
using core::clamp;
using core::ihash;
using core::lerp;
using core::perlin;
using core::smoothstep;

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr float NaNf = std::numeric_limits<float>::quiet_NaN();
constexpr double Infinity = std::numeric_limits<double>::infinity();

// Math.round / floor / ceil of a value used as an index or a count
int iround(double v) {
    return static_cast<int>(jsm::round(v));
}
int ifloor(double v) {
    return static_cast<int>(std::floor(v));
}
int iceil(double v) {
    return static_cast<int>(std::ceil(v));
}
// clamp of integers (std::clamp requires lo <= hi, the reference's clamp does not)
int iclamp(int v, int a, int b) {
    return v < a ? a : v > b ? b : v;
}
size_t at(int i) {
    return static_cast<size_t>(i);
}

// input: the points of every curve that are finite numbers
std::vector<std::vector<Point>> normCurves(const std::vector<Curve>& inp) {
    std::vector<std::vector<Point>> list;
    list.reserve(inp.size());
    for (const Curve& c : inp) {
        std::vector<Point> pts;
        pts.reserve(c.size());
        for (const Point& p : c) {
            if (std::isfinite(p.x) && std::isfinite(p.y)) {
                pts.push_back(p);
            }
        }
        list.push_back(std::move(pts));
    }
    return list;
}

// ================================================================ GENERATION
class Generator {
public:
    explicit Generator(const Params& params);
    Layout run(const std::vector<Curve>& curvesIn, std::span<const CurveParams> own);

private:
    bool inputCurves(const std::vector<Curve>& curvesIn); // 0
    void tiers(std::span<const CurveParams> own);         // 0b
    Surface buildSurface(const std::vector<Point>& pts, int si);
    void surfaces(); // 1.-2.
    void beddingDatum();
    void envelope();
    void flowDirection();
    void neighbours();
    void galleries(); // 3
    void backWalls(); // 3b
    void backWall(int gi);
    void surfaceEnds(); // 4
    void undercuts();   // 5
    void coves(const Surface& S, double amount, bool keep);
    void cavityGrid(std::span<const Void> coves); // 6
    void arches();                                // 7
    bool arch(double size, double xa, double xb, int si);
    void legs(); // 7b
    bool legOK(const Void& e, double capD);
    void legPass(double want, double xa, double xb, int si);
    void ownOpenings(); // 7c
    void addOpening(const Void& e, double margin);
    void tafoni();         // 8
    void talus();          // 9
    void spatialIndices(); // 10

    // a separate RNG stream per phase -> changing one parameter does not move other features
    core::Mulberry32 streamOf(int k) const {
        return core::Mulberry32(seed * 7919 + 13 + k * 1013);
    }
    void stream(int k) {
        rnd = streamOf(k);
    }
    // the stream of feature k (0 coves, 1 arches, 2 legs) of a curve with values of its own (CurveParams);
    // k 3: the tiers of every curve (TIERS)
    void ownStream(int si, int k) {
        stream(1000 + 4 * si + k);
    }
    // the curve sets a value of its coves, arches or legs: they are its own (CurveParams)
    bool hasOwn(int si) const {
        return si >= 0 && L.surfs[at(si)].own.openings();
    }
    static bool covers(const Surface& S, int i) {
        return i >= S.xi0 && i <= S.xi1;
    }
    double flowAt(double x) const {
        const size_t i = at(iclamp(toInt(x), 0, NX - 1));
        return jsm::atan2(static_cast<double>(L.flowSin[i]), static_cast<double>(L.flowCos[i]));
    }
    int gAt(double x, double y) const;
    bool occScan(const Void& e, double m, bool mark);
    bool archOK(const Void& e, double capD);
    int addBlock(double xl, double xr, double yb, double h, double tilt, double layer);

    Layout L;
    const Params P;
    const double W, H, G;
    const double seed;
    core::Mulberry32 rnd;
    const double flow;
    int NX = 0;
    bool valid = false;
    std::vector<std::vector<Point>> raw; ///< the input curves, clamped, sorted and joined
    double minDrop = 0;
    int plateCount = 0; ///< `L.plates.length` while the surfaces are built
    int ux0 = 0, ux1 = 0;
    size_t underCount = 0; ///< `unders`: the undercuts are the first voids
    // 6. grid for placing cavities
    static constexpr int gs = 3;
    int GW = 0, GY0 = 0, GH = 0;
    std::vector<std::uint8_t> gSolid, gOcc;
    std::vector<float> gDepth, gDist, gDist2;
    std::vector<int> archList;      ///< arches and legs: indices into L.voids
    std::vector<double> archMargin; ///< per archList entry: its margin in the occupancy grid
    /// The shared coves left out under curves with values of their own (see ownOpenings).
    std::vector<Void> sharedCoves;
    size_t sharedCount = 0;        ///< the shared coves that stay: the first voids
    std::vector<int> sharedArches; ///< per surface: the shared arches left out under it
    std::vector<int> rawIn;        ///< per raw curve: its index in the input curves
    /// A riser of a staircase (TIERS): x of its face and how far the cove under its cap may reach behind
    /// it (TIERS.cove x the bench above it; at the top edge the bench below it).
    struct TierFace {
        double x, coveReach;
    };
    std::vector<std::vector<TierFace>> tierFaces; ///< per raw curve
    Probe q;
};

Generator::Generator(const Params& params)
    : P(params), W(P.width), H(P.height), G(P.ground), seed(static_cast<double>(jsm::toUint32(P.seed))),
      rnd(seed * 7919 + 13), flow(P.flowAngle * jsm::PI / 180) {
    L.W = W;
    L.H = H;
    L.G = G;
    L.P = P;
    L.seed = seed;
    L.minTop = G;
    // Not in the reference, which would fail on such a world: no columns, an empty layout.
    valid = std::isfinite(W) && std::isfinite(H) && std::isfinite(G) && W >= 0 && H >= 0;
    if (!valid) {
        return;
    }
    NX = iceil(W) + 2;
    L.NX = NX;
    L.flowCos.assign(at(NX), 0.0f);
    L.flowSin.assign(at(NX), 0.0f);
    L.warpA = 5;
    L.BK = 32;
    L.NB = iceil(W / L.BK) + 1;
    L.voidBk.resize(at(L.NB));
    L.blockBk.resize(at(L.NB));
    L.openBk.resize(at(L.NB));
    L.colList.resize(at(NX));
    L.topC.assign(at(NX), static_cast<float>(G)); // highest surface (envelope) per column
    L.lowTop.assign(at(NX),
                    static_cast<float>(G)); // lowest surface per column (the mass that reaches the ground)
    L.blockMinY = Infinity;
}

Layout Generator::run(const std::vector<Curve>& curvesIn, std::span<const CurveParams> own) {
    if (!valid || !inputCurves(curvesIn)) {
        return std::move(L);
    }
    tiers(own);
    surfaces();
    sharedArches.assign(L.surfs.size(), 0);
    for (Surface& S : L.surfs) {
        const int in = rawIn[at(S.si)];
        S.inputIndex = in;
        if (at(in) < own.size()) {
            S.own = own[at(in)];
        }
    }
    beddingDatum();
    envelope();
    flowDirection();
    neighbours();
    galleries();
    backWalls();
    surfaceEnds();
    undercuts();
    // the shared arches and legs are placed as if no curve had values of its own (see ownOpenings)
    std::vector<Void> shared(L.voids.begin(), L.voids.begin() + std::ptrdiff_t(sharedCount));
    shared.insert(shared.end(), sharedCoves.begin(), sharedCoves.end());
    cavityGrid(shared);
    arches();
    legs();
    ownOpenings();
    tafoni();
    talus();
    spatialIndices();
    // The reference pushes the slab objects of every surface into L.plates as the surface is built and
    // both lists share them. Here Surface::plates owns the slabs; L.plates gets copies now that the
    // galleries (step 3) have made the last change to them.
    L.plates.reserve(at(plateCount));
    for (const Surface& S : L.surfs) {
        L.plates.insert(L.plates.end(), S.plates.begin(), S.plates.end());
    }
    differentialErosion(L, underCount);
    return std::move(L);
}

// ---- 0. input curves
bool Generator::inputCurves(const std::vector<Curve>& curvesIn) {
    int in = -1;
    for (std::vector<Point>& pts : normCurves(curvesIn)) {
        in++;
        for (Point& p : pts) {
            p.x = clamp(p.x, 0, W);
            p.y = clamp(p.y, 0, G);
        }
        std::stable_sort(pts.begin(), pts.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
        for (size_t i = 1; i < pts.size(); i++) {
            if (pts[i].x < pts[i - 1].x + 0.5) {
                pts[i].x = pts[i - 1].x + 0.5;
            }
        }
        // Not in the reference: several points clamped to the right edge of the world are spaced 0.5
        // apart and can end beyond the last column, where the reference reads outside its arrays.
        while (!pts.empty() && pts.back().x >= NX - 1) {
            pts.pop_back();
        }
        if (pts.size() >= 2 && pts.back().x - pts.front().x >= 8) {
            raw.push_back(std::move(pts));
            rawIn.push_back(in);
        }
    }
    if (raw.empty()) {
        return false;
    }
    // an end that (almost) touches another curve is joined to it -> transition / ramp between levels
    std::vector<Join>& joins = L.joins;
    if (raw.size() > 1) {
        std::vector<core::MonotoneSampler> samp;
        samp.reserve(raw.size());
        for (const std::vector<Point>& pts : raw) {
            samp.emplace_back(pts);
        }
        for (size_t a = 0; a < raw.size(); a++) {
            std::vector<Point>& pts = raw[a];
            for (const size_t e : {size_t{0}, pts.size() - 1}) {
                Point& p = pts[e];
                double best = JOIN, by = NaN;
                int bi = -1;
                for (size_t b = 0; b < raw.size(); b++) {
                    const std::vector<Point>& other = raw[b];
                    if (b == a || p.x < other.front().x || p.x > other.back().x) {
                        continue;
                    }
                    const double y = samp[b](p.x), d = std::abs(y - p.y);
                    if (d < best) {
                        best = d;
                        by = y;
                        bi = static_cast<int>(b);
                    }
                }
                if (bi >= 0) {
                    p.y = clamp(by, 0, G);
                    joins.push_back({static_cast<int>(a), bi, p.x, e == 0 ? 1 : -1});
                }
            }
            samp[a] = core::MonotoneSampler(pts);
        }
    }
    L.curves.reserve(raw.size());
    for (const std::vector<Point>& c : raw) {
        Curve rounded;
        rounded.reserve(c.size());
        for (const Point& p : c) {
            rounded.push_back({jsm::round(p.x * 100) / 100, jsm::round(p.y * 100) / 100});
        }
        L.curves.push_back(std::move(rounded));
    }
    return true;
}

// ---- 0b. TIERS: a wall higher than TIERS.minDrop becomes a staircase of cliffs and walkable benches.
// The raw curve is redrawn there: from the top edge a riser 0.5 units wide, a flat bench, the next riser,
// down to the level below (an inner wall) or to the last bench, from which the free end drops to the
// ground. The steep parts are found as buildSurface finds its cliffs, which are then the risers.
void Generator::tiers(std::span<const CurveParams> own) {
    const TiersTable& T = TIERS;
    struct Wall {
        double xf, yTop; ///< the top edge: the face of the highest cliff
        int dir;         ///< +1: the staircase goes down to the right, -1 to the left
        double room;     ///< how far the benches may reach from the face
        /// The foot of the wall: of the steep part of an inner wall (flattened to yFoot beyond the stairs),
        /// the ground below a free end.
        double xFoot, yFoot;
        bool end; ///< a free end: the last bench ends the curve, the ground is the last tier
    };
    // whether a curve other than c covers a column of [xa, xb]
    const auto covered = [&](size_t c, double xa, double xb) {
        for (size_t o = 0; o < raw.size(); o++) {
            if (o != c && raw[o].front().x <= xb && raw[o].back().x >= xa) {
                return true;
            }
        }
        return false;
    };
    tierFaces.assign(raw.size(), {});
    const auto joined = [&](size_t c, int side) {
        return std::ranges::any_of(
            L.joins, [&](const Join& j) { return j.a == static_cast<int>(c) && j.dir == side; });
    };
    for (size_t c = 0; c < raw.size(); c++) {
        const size_t in = at(rawIn[c]);
        const double share = clamp(in < own.size() ? own[in].tiers.value_or(1) : 1, 0, 2);
        std::vector<Point>& pts = raw[c];
        if (!(share > 0)) {
            continue;
        }
        const core::MonotoneSampler curve(pts);
        const double x0 = pts.front().x, x1 = pts.back().x;
        const int xi0 = iceil(x0), xi1 = ifloor(x1);
        const auto topAt = [&](double x) { return std::min(G, curve(x)); };
        std::vector<double> top(at(NX), G), slope(at(NX), 0.0);
        for (int i = xi0; i <= xi1; i++) {
            top[at(i)] = topAt(i);
        }
        for (int i = xi0; i <= xi1; i++) {
            const int a = std::max(xi0, i - 2), b = std::min(xi1, i + 2);
            slope[at(i)] = b > a ? (top[at(b)] - top[at(a)]) / (b - a) : 0;
        }
        // the steep parts, as buildSurface finds its cliffs
        struct Run {
            int a, b;
        };
        std::vector<Run> runs;
        for (int i = xi0; i <= xi1;) {
            if (std::abs(slope[at(i)]) <= 1.25) {
                i++;
                continue;
            }
            const double sg = jsm::sign(slope[at(i)]);
            int a = i, b = i;
            while (b + 1 <= xi1 && slope[at(b + 1)] * sg > 0.9) {
                b++;
            }
            while (a - 1 >= xi0 && slope[at(a - 1)] * sg > 0.9) {
                a--;
            }
            runs.push_back({a, b});
            i = b + 1;
        }
        std::vector<Wall> walls;
        for (size_t r = 0; r < runs.size(); r++) {
            const auto [a, b] = runs[r];
            const double drop = top[at(b)] - top[at(a)];
            if (std::abs(drop) < T.minDrop) {
                continue;
            }
            // the room: the steep part and TIERS.room of the level below, up to the next steep part (or
            // the end of the curve, 1 unit short of its end point, which a join may hold)
            const int dir = drop > 0 ? 1 : -1, face = dir > 0 ? a : b, foot = dir > 0 ? b : a;
            const double below = dir > 0 ? (r + 1 < runs.size() ? runs[r + 1].a : x1 - 1) - b
                                         : a - (r > 0 ? runs[r - 1].b : x0 + 1);
            const double toEnd = dir > 0 ? x1 - 1 - a : b - (x0 + 1);
            const double room = std::min((b - a) + T.room * std::max(0.0, below), toEnd);
            if (!covered(c, std::min<double>(face, face + dir * room),
                         std::max<double>(face, face + dir * room))) {
                walls.push_back({double(face), top[at(face)], dir, room, double(foot), top[at(foot)], false});
            }
        }
        // a free end high above the ground: the benches reach out over the free ground in front of it
        for (const int dir : {-1, 1}) {
            const double xe = dir > 0 ? x1 : x0, yE = top[at(dir > 0 ? xi1 : xi0)];
            if (joined(c, dir > 0 ? -1 : 1) || G - yE < T.minDrop || covered(c, xe - 1, xe + 1)) {
                continue;
            }
            double room = dir > 0 ? W - T.edge - xe : xe - T.edge;
            for (size_t o = 0; o < raw.size(); o++) {
                const double gap = dir > 0 ? raw[o].front().x - xe : xe - raw[o].back().x;
                if (o != c && gap > 0) {
                    room = std::min(room, T.room * gap);
                }
            }
            walls.push_back({xe, yE, dir, room, xe, G, true});
        }
        if (walls.empty()) {
            continue;
        }
        // the staircases, from a stream of the curve's own
        core::Mulberry32 tr = streamOf(1000 + 4 * static_cast<int>(c) + 3);
        std::vector<Point> stairs;
        std::vector<std::pair<double, double>> spans; ///< the x ranges the staircases redraw
        for (const Wall& w : walls) {
            const double hT = lerp(T.h[0], T.h[1], tr());
            const int want = std::max(2, iround((w.yFoot - w.yTop) / hT));
            const int k = std::min(want - 1, ifloor(w.room / T.minDepth)); // benches
            if (k < 1) {
                continue;
            }
            std::vector<double> depth(at(k));
            double sum = 0;
            for (double& d : depth) {
                d = std::max(T.minDepth, lerp(T.depth[0], T.depth[1], tr()) * share);
                sum += d;
            }
            if (sum > w.room) { // narrower benches, none narrower than minDepth
                const double f = (w.room - k * T.minDepth) / (sum - k * T.minDepth);
                sum = 0;
                for (double& d : depth) {
                    d = T.minDepth + (d - T.minDepth) * f;
                    sum += d;
                }
            }
            // an inner wall drops to the level below where the stairs end (or at the foot of the steep
            // part); a free end's last tier is the cliff from the last bench to the ground
            const double xEnd = w.xf + w.dir * sum;
            const bool past = w.end || (xEnd - w.xFoot) * w.dir >= 0;
            const double yEnd = w.end || !past ? w.yFoot : topAt(xEnd + w.dir * 0.5);
            std::vector<double> weight(at(k + 1));
            double wsum = 0;
            for (double& v : weight) {
                v = 0.75 + 0.5 * tr();
                wsum += v;
            }
            double x = w.xf, y = w.yTop;
            stairs.push_back({x, y});
            for (int j = 0; j <= k; j++) {
                // the riser at x (a free end's last one is the end of the curve, dropping to the ground)
                tierFaces[c].push_back({x, T.cove * depth[at(j > 0 ? j - 1 : 0)]});
                if (j == k && w.end) {
                    break;
                }
                y += (yEnd - w.yTop) * weight[at(j)] / wsum;
                stairs.push_back({x + w.dir * 0.5, y});
                if (j < k) {
                    x += w.dir * depth[at(j)];
                    stairs.push_back({x, y});
                }
            }
            if (!past) {
                stairs.push_back({w.xFoot, yEnd});
            }
            const double far = past ? x + w.dir * 0.5 : w.xFoot;
            spans.emplace_back(std::min(w.xf, far), std::max(w.xf, far));
        }
        if (spans.empty()) {
            continue;
        }
        // the curve's points outside the staircases (its end points always), then the staircases
        std::vector<Point> out;
        for (size_t i = 0; i < pts.size(); i++) {
            const double px = pts[i].x;
            const bool inside = std::ranges::any_of(
                spans, [&](const auto& s) { return px > s.first - 0.5 && px < s.second + 0.5; });
            if (!inside || i == 0 || i + 1 == pts.size()) {
                out.push_back(pts[i]);
            }
        }
        for (const Point& p : stairs) {
            const bool taken =
                std::ranges::any_of(out, [&](const Point& o) { return std::abs(o.x - p.x) < 0.5; });
            if (!taken) {
                out.push_back(p);
            }
        }
        std::ranges::stable_sort(out, [](const Point& a, const Point& b) { return a.x < b.x; });
        pts = std::move(out);
    }
}

// ---- 1.-2. every surface: cliffs and cap slabs
Surface Generator::buildSurface(const std::vector<Point>& pts, int si) {
    const core::MonotoneSampler curve(pts);
    const double x0 = pts.front().x, x1 = pts.back().x;
    const int xi0 = iceil(x0), xi1 = ifloor(x1);
    Surface S;
    S.si = si;
    S.x0 = x0;
    S.x1 = x1;
    S.xi0 = xi0;
    S.xi1 = xi1;
    S.seed = seed;
    S.plateIdx.assign(at(NX), 0);
    S.plateBase = plateCount;
    S.topC.assign(at(NX), 0.0f);
    const F32 topC(S.topC);
    for (int i = 0; i < NX; i++) {
        topC.set(i, (i < x0 || i > x1) ? G : std::min(G, curve(i)));
    }

    // cliff detection (steep parts of the curve) and the "flattened" curve
    std::vector<float> slopeData(at(NX), 0.0f);
    const F32 slope(slopeData);
    for (int i = xi0; i <= xi1; i++) {
        const int a = std::max(xi0, i - 2), b = std::min(xi1, i + 2);
        slope.set(i, b > a ? (topC[b] - topC[a]) / (b - a) : 0);
    }
    S.topF = S.topC;
    const F32 topF(S.topF);
    std::vector<Cliff>& cliffs = S.cliffs;
    const double CS = 1.25;
    for (int i = xi0; i <= xi1;) {
        if (std::abs(slope[i]) <= CS) {
            i++;
            continue;
        }
        const double sg = jsm::sign(slope[i]);
        int a = i, b = i;
        while (b + 1 <= xi1 && slope[b + 1] * sg > 0.9) {
            b++;
        }
        while (a - 1 >= xi0 && slope[a - 1] * sg > 0.9) {
            a--;
        }
        const double drop = topC[b] - topC[a];
        if (std::abs(drop) >= minDrop) {
            // the cliff face is at the higher end of the steep part; the rest drops to the lower level
            // -> rock always stays below the curve
            // xFoot: the lower end of the steep part
            const bool highLeft = drop > 0;
            const int xm = highLeft ? a : b, xFoot = highLeft ? b : a;
            const double yHigh = std::min(topC[a], topC[b]), yLow = std::max(topC[a], topC[b]);
            Cliff c;
            c.xm = xm;
            c.xFoot = xFoot;
            c.yHigh = yHigh;
            c.yLow = yLow;
            c.highLeft = highLeft;
            c.end = false;
            cliffs.push_back(c);
            for (int k = a; k <= b; k++) {
                if (k != xm) {
                    topF.set(k, yLow);
                }
            }
        }
        i = b + 1;
    }

    // cap slabs: gently tilted segments lying below the curve; with `terrace` nearly flat terraces centred
    // on the curve (the walk line deviates from the drawn curve by at most half a step)
    std::vector<double> forced;
    forced.reserve(cliffs.size());
    for (const Cliff& c : cliffs) {
        forced.push_back(c.xm);
    }
    std::stable_sort(forced.begin(), forced.end());
    std::vector<Plate>& plates = S.plates;
    size_t fi = 0;
    double xa = x0;
    bool prevCliff = false;
    // minTerrace: on a steep slope the slabs tilt more (up to 0.35) so that a terrace stays at least this
    // long - with nearly flat slabs a steep slope became a staircase of short separate bricks
    const double stepMax = 13, minTerrace = 50;
    const ShinglesTable& SH = SHINGLES;
    const double tr = clamp(P.terrace, 0, 1), JOINT_SLOPE = 0.08;
    while (xa < x1 - 0.01) {
        while (fi < forced.size() && forced[fi] <= xa + 1) {
            fi++;
        }
        const double L0 = std::min(40.0, x1 - xa);
        const int ia = iclamp(iround(xa), xi0, xi1), ib = iclamp(iround(xa + L0), xi0, xi1);
        const double s = ib > ia ? (topF[ib] - topF[ia]) / (ib - ia) : 0;
        // terrace = 0 (SHINGLES, the default): the slabs lie along the slope (tilt SH.share x the slope) and
        // overlap like shingles with small steps (SH.step; larger on steep slopes, where a slab tilted at
        // most SH.maxTilt would otherwise get short); terrace = 1: terraces with an irregular rhythm - the
        // tilt follows the slope by a varying share, and the step height varies (a broad terrace, then a
        // few narrow ones), always <= stepMax
        const double steep = smoothstep(SH.steep[0], SH.steep[1], std::abs(s));
        // (the draws of rnd() in the reference's order: one named local per draw)
        const double shareShingle = lerp(SH.share[0], SH.share[1], rnd());
        const double shareA = rnd();
        const double shareB = rnd();
        const double share = lerp(shareShingle, 0.08 + 0.3 * shareA * shareB, tr);
        const double stepShingle = lerp(SH.step[0], SH.step[1], rnd());
        const double stepPick = rnd();
        const double stepTerrace = stepMax * (stepPick < 0.3 ? 0.35 + 0.3 * rnd() : 0.75 + 0.25 * rnd());
        const double stepH = std::min(stepMax, lerp(lerp(stepShingle, stepMax, steep), stepTerrace, tr));
        const double maxTilt = lerp(SH.maxTilt, 0.35, tr);
        const double tilt =
            clamp(jsm::sign(s) * std::max(std::abs(s) * share, std::abs(s) - stepH / minTerrace), -maxTilt,
                  maxTilt);
        const double exc = std::abs(s - tilt);
        double len = P.slabLen * (0.55 + 0.9 * rnd());
        len = std::min(len, std::max(14.0, stepH / std::max(exc, 1e-3)));
        double xb = xa + len;
        if (fi < forced.size() && forced[fi] < xb + 10) {
            xb = forced[fi];
        }
        if (x1 - xb < 12) {
            xb = x1;
        }
        // a slab lies below the curve (at its lowest point); on a convex shoulder dropping to the
        // right it is shortened so that its start does not sink deep below the drawn line
        double off = -Infinity;
        for (int it = 0; it < 8; it++) {
            double v1 = NaN;
            off = -Infinity;
            const int ka = iceil(xa), kb = iceil(xb) - 1;
            for (int k = ka; k <= kb; k++) {
                const double v = topF[iclamp(k, xi0, xi1)] - tilt * (k - xa);
                if (v > off) {
                    off = v;
                }
                if (k == std::min(ka + 1, kb)) {
                    v1 = v; // first column after a possible cliff face
                }
            }
            if (!(off - v1 > stepMax * 1.0) || xb - xa <= 16) {
                break;
            }
            xb = xa + std::max(16.0, (xb - xa) * 0.7);
        }
        if (off == -Infinity) {
            off = topF[iclamp(iround(xa), xi0, xi1)];
        }
        double half = 0;
        { // centre the slab on the curve: raise it by half its deviation. Not counting the face of a cliff
          // it starts at: the face column keeps the upper level, which raised the slab at the foot of the
          // cliff by half its height (hidden only where a cove cut all rock between the face and the foot)
            double hi = Infinity;
            for (int k = iceil(xa) + (prevCliff ? 1 : 0), kb = iceil(xb) - 1; k <= kb; k++) {
                hi = std::min(hi, topF[iclamp(k, xi0, xi1)] - tilt * (k - xa));
            }
            if (hi < off) {
                half = (off - hi) / 2;
                off -= half;
            }
        }
        const double dropPick = rnd();
        double drop =
            dropPick < 0.16 ? 3 + rnd() * 7 : rnd() * 1.5; // occasionally a top layer has broken off
        // a broken-off layer never makes the step from the previous slab unwalkable (over stepMax, or larger
        // than the step without it): on a steep terraced slope it could add up to a step the player cannot
        // climb. It only shortens the drop, it never lifts a slab above its place
        Plate* prev = plates.empty() ? nullptr : &plates.back();
        if (prev) {
            const double base = off - prev->yb, lim = std::max(stepMax, std::abs(base));
            drop = clamp(base + drop, -lim, lim) - base;
        }
        // ...and on a slope a joint never steps against it (JOINT_SLOPE): going uphill the next slab starts
        // at or above the end of the previous one, going downhill at or below it. A reversed step left the
        // end of the lower slab sticking out above the next one as a spike. Rising: the drop is cut to the
        // step; falling: to the half deviation, so the end stays at or below the curve and the next slab
        // (which starts there or lower) is not above it. Not at a cliff joint (the step there is the cliff)
        const double prevT = prev ? (prev->yb - prev->ya) / std::max(1e-6, prev->xb - prev->xa) : tilt;
        const double sj = (prevT + tilt) / 2;
        const bool joint = prev && !prevCliff;
        if (joint && sj < -JOINT_SLOPE) {
            drop = std::min(drop, std::max(0.0, prev->yb - off));
        }
        if (tilt > JOINT_SLOPE) {
            drop = std::min(drop, half);
        }
        const double ya = off + drop;
        // what is left (a curved slope: the slope of the next slab differs from the previous one) closes the
        // joint flush by moving the end of the previous slab, as long as it is a small step
        if (joint && std::abs(sj) > JOINT_SLOPE && (sj < 0 ? ya > prev->yb : ya < prev->yb) &&
            std::abs(ya - prev->yb) < stepMax) {
            prev->yb = ya;
        }
        Plate p;
        p.xa = xa;
        p.xb = xb;
        p.ya = ya;
        p.yb = off + tilt * (xb - xa) + drop;
        p.face = 5 + rnd() * 6;
        p.slab = 7 + rnd() * 7;
        p.crack = 8 + rnd() * 26;
        p.chL = 0;
        p.chR = 0;
        p.si = si;
        p.li = static_cast<int>(plates.size());
        plates.push_back(p);
        prevCliff = fi < forced.size() && xb == forced[fi];
        xa = xb;
    }
    const int count = static_cast<int>(plates.size());
    for (int i = 0; i < count; i++) {
        Plate& p = plates[at(i)];
        const Plate* pl = i > 0 ? &plates[at(i - 1)] : nullptr;
        const Plate* pr = i + 1 < count ? &plates[at(i + 1)] : nullptr;
        if (!pl || p.ya < pl->yb - 0.5) {
            p.chL = 3 + rnd() * 6;
        }
        if (!pr || p.yb < pr->ya - 0.5) {
            p.chR = 3 + rnd() * 6;
        }
        L.minTop = std::min({L.minTop, p.ya - 4, p.yb - 4});
        for (int k = std::max(0, ifloor(p.xa)); k < std::min(NX, iceil(p.xb)); k++) {
            S.plateIdx[at(k)] = i;
        }
    }
    // columns at the very right end (x = x1) belong to the last slab
    for (int k = std::max(0, ifloor(x1)); k < NX; k++) {
        if (k >= std::ceil(plates.back().xb)) {
            S.plateIdx[at(k)] = count - 1;
        }
    }
    plateCount += count;
    return S;
}
void Generator::surfaces() {
    minDrop = std::max(16.0, P.capThick * 0.7);
    L.surfs.reserve(raw.size());
    for (size_t si = 0; si < raw.size(); si++) {
        if (si > 0) {
            stream(60 + static_cast<int>(si));
        }
        L.surfs.push_back(buildSurface(raw[si], static_cast<int>(si)));
    }
}

// bedding datum of every surface: offset of the smoothed slab top from the slab top per column (see
// BEDDING). Smoothed only within runs without cliffs (a drop of more than `cliff` units over 8 columns;
// terrace steps are smaller): at a cliff the beds end at the cliff face instead of bending steeply down
// it (steep beds would be eroded into thin vertical fins); in the cliff zone the datum is the slab top
// itself.
void Generator::beddingDatum() {
    std::vector<float> topData, sm;
    std::vector<std::uint8_t> cliff;
    for (Surface& S : L.surfs) {
        const int i0 = std::max(0, ifloor(S.x0)), i1 = std::min(NX - 1, iceil(S.x1)), n = i1 - i0 + 1;
        topData.assign(at(std::max(1, n)), 0.0f);
        cliff.assign(at(std::max(1, n)), 0);
        const F32 top(topData);
        for (int i = 0; i < n; i++) {
            int tPlate = 0;
            const double t = topSurf(S, clamp(i0 + i, S.x0, S.x1), tPlate);
            top.set(i, t == Infinity ? (i ? top[i - 1] : G) : t);
        }
        for (int i = 0; i < n; i++) {
            if (std::abs(top[std::min(n - 1, i + 4)] - top[std::max(0, i - 4)]) > BEDDING.cliff) {
                cliff[at(i)] = 1;
            }
        }
        S.bedOff.assign(at(NX), 0.0f);
        const F32 bedOff(S.bedOff);
        const int r = iround(BEDDING.smooth / 2);
        for (int a = 0; a < n;) {
            if (cliff[at(a)]) {
                a++;
                continue;
            }
            int b = a;
            while (b + 1 < n && !cliff[at(b + 1)]) {
                b++;
            }
            sm.assign(topData.begin() + a, topData.begin() + b + 1); // run = top.slice(a, b + 1)
            blur1D(sm, r);
            blur1D(sm, r);
            for (int i = 0; i <= b - a; i++) {
                bedOff.set(i0 + a + i,
                           clamp(static_cast<double>(sm[at(i)]) - top[a + i], -BEDDING.dev, BEDDING.dev));
            }
            a = b + 1;
        }
    }
}

// extent of all surfaces, the surfaces per column, the envelope and the lowest surface
void Generator::envelope() {
    for (const Surface& S : L.surfs) {
        L.x0 = std::min(L.x0, S.x0);
        L.x1 = std::max(L.x1, S.x1);
    }
    ux0 = iceil(L.x0);
    ux1 = ifloor(L.x1);
    const F32 topC(L.topC), lowTop(L.lowTop);
    for (int i = 0; i < NX; i++) {
        double top = G, low = -Infinity;
        for (const Surface& S : L.surfs) {
            if (S.x0 < i + 1 && S.x1 >= i) {
                L.colList[at(i)].push_back(S.si);
            }
            if (covers(S, i)) {
                const double t = static_cast<double>(S.topC[at(i)]);
                top = std::min(top, t);
                low = std::max(low, t);
            }
        }
        topC.set(i, top);
        if (low > -Infinity) {
            lowTop.set(i, low);
        }
    }
}

// ---- flow direction per column (follows the general slope of the envelope)
// (only used to orient holes; smooth slope = mean slope in a +-120 window)
void Generator::flowDirection() {
    const CF32 topC(L.topC);
    std::vector<double> pre(at(NX + 1), 0.0);
    for (int i = 0; i < NX; i++) {
        pre[at(i + 1)] = pre[at(i)] + topC[i];
    }
    for (int i = 0; i < NX; i++) {
        const int a = iclamp(i - 120, ux0, ux1), b = iclamp(i + 120, ux0, ux1), m = iclamp(i, ux0, ux1);
        const double la = std::max(1, m - a + 1), lb = std::max(1, b - m + 1);
        const double ml = (pre[at(m + 1)] - pre[at(a)]) / la, mr = (pre[at(b + 1)] - pre[at(m)]) / lb;
        const double sl = b > a ? (mr - ml) / ((b - a) * 0.5) : 0;
        const double f = flow + 0.45 * jsm::atan(sl) + 0.22 * perlin(i / 380.0, 0.3, seed + 31);
        L.flowCos[at(i)] = static_cast<float>(jsm::cos(f));
        L.flowSin[at(i)] = static_cast<float>(jsm::sin(f));
    }
}

void Generator::neighbours() {
    std::vector<Surface>& surfs = L.surfs;
    // nearest surface above S in every column (actual flattened face; gap larger than JOIN)
    for (Surface& S : surfs) {
        S.above.assign(at(NX), NaNf);
        S.aboveId.assign(at(NX), -1);
        S.ramp.assign(at(NX), 0);
        S.galId.assign(at(NX + 1), -1);
        if (surfs.size() < 2) {
            continue;
        }
        const CF32 sTop(S.topF);
        for (int i = S.xi0; i <= S.xi1; i++) {
            double best = -Infinity;
            int id = -1;
            bool buried = false;
            for (const Surface& T : surfs) {
                if (&T == &S || !covers(T, i)) {
                    continue;
                }
                const double t = static_cast<double>(T.topF[at(i)]);
                if (t < sTop[i] - JOIN) {
                    if (t > best) {
                        best = t;
                        id = T.si;
                    }
                } else if (t < sTop[i] - 0.5) {
                    buried = true; // T lies just above S (merged) -> the gallery belongs to T
                }
            }
            if (id >= 0 && !buried) {
                S.above[at(i)] = static_cast<float>(best);
                S.aboveId[at(i)] = static_cast<std::int16_t>(id);
            }
        }
    }
    // nearest surface below S (its top) in every column
    for (Surface& S : surfs) {
        S.belowTop.assign(at(NX), NaNf);
        S.belowId.assign(at(NX), -1);
        if (surfs.size() < 2) {
            continue;
        }
        const CF32 sTop(S.topF);
        for (int i = S.xi0; i <= S.xi1; i++) {
            double best = Infinity;
            int id = -1;
            for (const Surface& T : surfs) {
                const double t = static_cast<double>(T.topF[at(i)]);
                if (&T != &S && covers(T, i) && t > sTop[i] + JOIN && t < best) {
                    best = t;
                    id = T.si;
                }
            }
            if (id >= 0) {
                S.belowTop[at(i)] = static_cast<float>(best);
                S.belowId[at(i)] = static_cast<std::int16_t>(id);
            }
        }
    }
}

// ---- 3. galleries: in the front plane the upper level is only a slab; below it is a passage
//         and the only link to the terrain below is the recessed back wall. The only front-plane
//         link is a ramp - from the point where the curves join until there is room for a passage.
void Generator::galleries() {
    std::vector<Surface>& surfs = L.surfs;
    stream(9);
    const double slabMin = P.capThick * 1.3 + 6, slabHard = P.capThick * 0.8 + 4, minGap = slabHard + 12;
    // the passage of a gallery: the clearance and hang of its floor curve (CurveParams) or the terrain's
    struct Passage {
        double clr, hang, hard, need;
    };
    const auto passage = [&](const CurveParams& own) {
        const double clr = std::max(30.0, own.clearance.value_or(P.clearance));
        const double clrHard = std::min(clr, std::max(50.0, clr * 0.55));
        return Passage{clr, clamp(own.hang.value_or(P.hang), 0, 1), slabHard + clrHard, slabMin + clr};
    };
    const Passage terrainPassage = passage({});
    const double rampGap = (terrainPassage.hard + terrainPassage.need) / 2;
    // maximum slab thickness of a short level (a short slab must not hang like a wedge)
    const auto thickMax = [&](const Surface& U) { return std::max(slabMin, 0.45 * (U.xi1 - U.xi0 + 1)); };
    for (const Join& j : L.joins) {
        Surface& A = surfs[at(j.a)];
        Surface& B = surfs[at(j.b)];
        const CF32 aTop(A.topF), bTop(B.topF);
        for (int i = j.dir > 0 ? iceil(j.x) : ifloor(j.x); i >= 0 && i < NX && covers(A, i) && covers(B, i);
             i += j.dir) {
            if (std::abs(aTop[i] - bTop[i]) >= rampGap) {
                break;
            }
            (aTop[i] >= bTop[i] ? A : B).ramp[at(i)] = 1;
        }
    }
    struct Run {
        int a, b, id; // first and last column, the upper level
    };
    std::vector<float> cData, seg;
    std::vector<Run> runs;
    const auto buildGallery = [&](Surface& S, int ga, int gb, const F32& cLo, const F32& cHi) {
        const int len = gb - ga + 1, gi = static_cast<int>(L.galleries.size());
        cData.assign(at(len), 0.0f);
        const F32 c(cData);
        const CF32 above(S.above), topF(S.topF);
        // runs of columns with the same upper level
        runs.clear();
        for (int i = ga; i <= gb;) {
            int j = i;
            while (j + 1 <= gb && S.aboveId[at(j + 1)] == S.aboveId[at(i)]) {
                j++;
            }
            runs.push_back({i, j, S.aboveId[at(i)]});
            i = j + 1;
        }
        // the underside of the slab: smooth, parallel to its floor (`hang` of the room between its thinnest
        // and its lowest ceiling); the back wall's pillars flare into it. Was a chain of raised cosines
        // 120-290 long hanging up to 34 down between them (user: the bumps on the gallery ceiling looked
        // random - they had nothing to do with the pillars)
        const double hang = passage(S.own).hang;
        for (const Run& run : runs) {
            for (int i = run.a; i <= run.b; i++) {
                c.set(i - ga, cLo[i] - (cLo[i] - cHi[i]) * (1 - hang));
            }
        }
        const auto lim = [&](int k, double v) {
            const int i = ga + k;
            return clamp(v, above[i] + slabHard * 0.8,
                         std::min(topF[i] - 8, above[i] + thickMax(surfs[at(S.aboveId[at(i)])])));
        };
        for (int k = 0; k < len; k++) {
            const int i = ga + k;
            const double v =
                c[k] + 2.5 * perlin(i / 31.0, 7.7, seed + 141) + 1.2 * perlin(i / 9.0, 3.3, seed + 142);
            c.set(k, clamp(v, cHi[i], cLo[i]));
        }
        for (const Run& run :
             runs) { // smoothing within a run (not across the border between two upper levels)
            seg.assign(cData.begin() + (run.a - ga), cData.begin() + (run.b - ga + 1));
            blur1D(seg, 6);
            blur1D(seg, 6);
            for (int i = run.a; i <= run.b; i++) {
                c.set(i - ga, lim(i - ga, static_cast<double>(seg[at(i - run.a)])));
            }
        }
        // the gallery ends but the upper level does not: rounded cave end (ramp / levels merge)
        const auto close = [&](int ra, int rb, int side) {
            const int n = rb - ra + 1;
            const int k0 = (side < 0 ? std::min(rb, ra + 20) : std::max(ra, rb - 20)) - ga;
            const double Rc = std::min({n * 0.45, 120.0, std::max(24.0, (topF[ga + k0] - c[k0]) * 0.85)});
            for (int d = 0; d < Rc && d < n; d++) {
                const int i = side < 0 ? ra + d : rb - d, k = i - ga;
                const double f = topF[i] + 16, u = 1 - d / Rc;
                c.set(k, std::max(c[k], f - (f - c[k]) * std::sqrt(std::max(0.0, 1 - u * u))));
            }
        };
        bool openL = false, openR = false;
        for (const Run& run : runs) {
            const int ra = run.a, rb = run.b;
            const Surface& U = surfs[at(run.id)];
            const CF32 uTop(U.topF);
            for (const int side : {-1, 1}) {
                const int e = side < 0 ? ra : rb, out = e + side;
                const bool isEnd = side < 0 ? ra == ga : rb == gb;
                // slab end: U ends here or a cliff of U drops to floor level (no longer above S);
                // the overhang is shaped later (separate pass per upper level), here it is only recorded
                const bool uEnd = !covers(U, out) || (covers(S, out) && uTop[out] > topF[out] - JOIN);
                if (uEnd) {
                    if (isEnd) {
                        if (side < 0) {
                            openL = true;
                        } else {
                            openR = true;
                        }
                    }
                } else if (isEnd) {
                    // close only if directly below U is still S (not enough room - ramp) or nothing (U
                    // reaches the ground); if another surface lies below U, U's slab ceiling continues in
                    // that gallery -> passage
                    const int bid = out >= 0 && out < NX ? U.belowId[at(out)] : -1;
                    if (bid == S.si || bid < 0) {
                        close(ra, rb, side);
                    }
                }
            }
        }
        if (S.ceil.empty()) {
            S.ceil.assign(at(NX + 1), NaNf);
        }
        S.hasGal = true;
        for (int k = 0; k < len; k++) {
            S.ceil[at(ga + k)] = cData[at(k)];
            S.galId[at(ga + k)] = static_cast<std::int16_t>(gi);
        }
        // extension for sub-pixel interpolation (at a closed end the ceiling is below the floor -> no effect)
        for (int d = 1; d <= 2; d++) {
            if (ga - d >= 0 && std::isnan(S.ceil[at(ga - d)])) {
                S.ceil[at(ga - d)] = cData[0];
                S.galId[at(ga - d)] = static_cast<std::int16_t>(gi);
            }
            if (gb + d <= NX && std::isnan(S.ceil[at(gb + d)])) {
                S.ceil[at(gb + d)] = cData[at(len - 1)];
                S.galId[at(gb + d)] = static_cast<std::int16_t>(gi);
            }
        }
        Gallery g;
        g.si = S.si;
        g.ga = ga;
        g.gb = gb;
        g.leftOpen = openL;
        g.rightOpen = openR;
        g.Rl = 0;
        g.Rr = 0;
        g.runs = static_cast<int>(runs.size());
        g.runL = runs.front().b - runs.front().a + 1;
        g.runR = runs.back().b - runs.back().a + 1;
        L.galleries.push_back(g);
    };
    if (surfs.size() > 1) {
        const int Wf = 24;
        std::vector<std::uint8_t> ok;
        std::vector<float> cLoData, cHiData, lo, hi;
        for (Surface& S : surfs) {
            ok.assign(at(NX), 0);
            cLoData.assign(at(NX), 0.0f);
            cHiData.assign(at(NX), 0.0f);
            const F32 cLo(cLoData), cHi(cHiData);
            const CF32 topF(S.topF), above(S.above);
            const auto [clr, hang, hard, need] = passage(S.own);
            bool any = false;
            for (int i = S.xi0; i <= S.xi1; i++) {
                const int id = S.aboveId[at(i)];
                if (id < 0) {
                    continue;
                }
                if (topF[i] - above[i] < (S.ramp[at(i)] ? rampGap : minGap)) {
                    continue;
                }
                // window: top only over columns with the SAME upper level (otherwise the mass of one level
                // would grow into another); floor = highest floor below that upper level, whichever
                // surface it is on
                const Surface& U = surfs[at(id)];
                const CF32 belowTop(U.belowTop);
                double fMin = Infinity, uMax = -Infinity;
                for (int k = std::max(S.xi0, i - Wf); k <= std::min(S.xi1, i + Wf); k++) {
                    if (topF[k] < fMin) {
                        fMin = topF[k];
                    }
                    if (S.aboveId[at(k)] == id && above[k] > uMax) {
                        uMax = above[k];
                    }
                }
                for (int k = std::max(U.xi0, i - Wf); k <= std::min(U.xi1, i + Wf); k++) {
                    const double bt = belowTop[k];
                    if (bt < fMin) {
                        fMin = bt;
                    }
                }
                const double gw = fMin - uMax;
                if (gw >= need) {
                    cHi.set(i, uMax + slabMin);
                    cLo.set(i, fMin - clr);
                } else if (gw >= hard) {
                    const double v = uMax + lerp(slabHard, slabMin, (gw - hard) / std::max(1.0, need - hard));
                    cLo.set(i, v);
                    cHi.set(i, v);
                } else { // low slit: the levels stay separate
                    const double v = std::min(uMax + slabHard, topF[i] - 10);
                    cLo.set(i, v);
                    cHi.set(i, v);
                }
                const double loLimit = above[i] + slabHard * 0.8;
                const double hiLimit = std::min(topF[i] - 8, above[i] + thickMax(U));
                if (hiLimit < loLimit) {
                    continue;
                }
                cHi.set(i, clamp(cHi[i], loLimit, hiLimit));
                cLo.set(i, clamp(cLo[i], cHi[i], hiLimit));
                ok[at(i)] = 1;
                any = true;
            }
            if (!any) {
                continue;
            }
            // smooth transitions of the ceiling limits (no jumps at the window edge)
            for (int i = S.xi0; i <= S.xi1;) {
                if (!ok[at(i)]) {
                    i++;
                    continue;
                }
                int j = i;
                while (j + 1 <= S.xi1 && ok[at(j + 1)]) {
                    j++;
                }
                // wide window -> the slab underside follows the terrain below as a rounded "belly", no
                // sudden jumps
                lo.assign(cLoData.begin() + i, cLoData.begin() + j + 1);
                blur1D(lo, 22);
                blur1D(lo, 22);
                hi.assign(cHiData.begin() + i, cHiData.begin() + j + 1);
                blur1D(hi, 22);
                blur1D(hi, 22);
                for (int k = i; k <= j; k++) {
                    const double lim =
                        std::min(topF[k] - 8, above[k] + thickMax(surfs[at(S.aboveId[at(k)])]));
                    cHi.set(k, std::min(static_cast<double>(hi[at(k - i)]), lim));
                    cLo.set(k, clamp(static_cast<double>(lo[at(k - i)]), cHi[k], lim));
                }
                i = j + 1;
            }
            for (int i = S.xi0; i <= S.xi1;) {
                if (!ok[at(i)]) {
                    i++;
                    continue;
                }
                int j = i;
                while (j + 1 <= S.xi1 && ok[at(j + 1)]) {
                    j++;
                }
                if (j - i + 1 >= 3) {
                    buildGallery(S, i, j, cLo, cHi);
                }
                i = j + 1;
            }
        }
        // same upper level above two different floors: even out the ceiling across the seam (no step)
        for (const Surface& U : surfs) {
            Surface* prev = nullptr;
            const CF32 uTop(U.topF);
            for (int i = U.xi0; i <= U.xi1; i++) {
                Surface* cur = nullptr;
                for (Surface& S : surfs) {
                    if (S.hasGal && S.aboveId[at(i)] == U.si && S.galId[at(i)] >= 0 && covers(S, i)) {
                        cur = &S;
                        break;
                    }
                }
                if (cur && prev && cur != prev && i - U.xi0 > 40 && U.xi1 - i > 40) {
                    const F32 prevCeil(prev->ceil), curCeil(cur->ceil);
                    const CF32 prevTop(prev->topF), curTop(cur->topF);
                    const double tgt = (prevCeil[i - 1] + curCeil[i]) / 2;
                    for (int d = 0; d < 24; d++) {
                        const double w = 1 - d / 24.0;
                        const int il = i - 1 - d, ir = i + d;
                        if (il >= 0 && prev->aboveId[at(il)] == U.si && prev->galId[at(il)] >= 0) {
                            prevCeil.set(il, clamp(lerp(prevCeil[il], tgt, w), uTop[il] + slabHard * 0.8,
                                                   prevTop[il] - 8));
                        }
                        if (ir < NX && cur->aboveId[at(ir)] == U.si && cur->galId[at(ir)] >= 0) {
                            curCeil.set(ir, clamp(lerp(curCeil[ir], tgt, w), uTop[ir] + slabHard * 0.8,
                                                  curTop[ir] - 8));
                        }
                    }
                }
                prev = cur;
            }
        }
        // SCALE: a passage at most GALLERY.maxH high, the mass of the upper level hanging down to it. High
        // above the highest floor under the same upper level nearby, falling off at 45 degrees from it: at a
        // drop between two floors the lower passage rises to the upper one as a shaft (from its own floor
        // a wall closed the upper passage over the drop).
        std::vector<std::vector<float>> highest(surfs.size()); // per upper level, per column
        for (const Surface& S : surfs) {
            for (int i = S.xi0; i <= S.xi1 && !S.ceil.empty(); i++) {
                if (const int id = S.aboveId[at(i)]; id >= 0 && !std::isnan(S.ceil[at(i)])) {
                    std::vector<float>& h = highest[at(id)];
                    h.resize(at(NX), std::numeric_limits<float>::infinity());
                    h[at(i)] = std::min(h[at(i)], S.topF[at(i)]);
                }
            }
        }
        for (std::vector<float>& h : highest) {
            for (size_t i = 1; i < h.size(); i++) {
                h[i] = std::min(h[i], h[i - 1] + 1.0f);
            }
            for (size_t i = h.size(); i-- > 1;) {
                h[i - 1] = std::min(h[i - 1], h[i] + 1.0f);
            }
        }
        for (Surface& S : surfs) {
            if (S.ceil.empty()) {
                continue;
            }
            const CF32 topF(S.topF);
            for (int i = S.xi0; i <= S.xi1; i++) {
                if (!std::isnan(S.ceil[at(i)])) {
                    const int id = S.aboveId[at(i)];
                    const double floor = id >= 0 && !highest[at(id)].empty()
                                             ? std::min(topF[i], static_cast<double>(highest[at(id)][at(i)]))
                                             : topF[i];
                    S.ceil[at(i)] = std::max(S.ceil[at(i)], static_cast<float>(floor - GALLERY.maxH));
                }
            }
        }
        // overhangs: where a slab of an upper level ends above a gallery (real end or a cliff down to the
        // floor), the ceiling rises towards the cap and ends with a rounded nose. Works across all
        // galleries below the same slab, after the seams are smoothed, so nothing undoes it.
        const auto floorAt = [&](const Surface& U, int i) -> Surface* {
            if (i < 0 || i >= NX) {
                return nullptr;
            }
            for (Surface& S : surfs) {
                if (S.hasGal && covers(S, i) && S.aboveId[at(i)] == U.si && S.galId[at(i)] >= 0) {
                    return &S;
                }
            }
            return nullptr;
        };
        std::vector<Surface*> fl;
        for (Surface& U : surfs) {
            U.ends.clear();
            const CF32 uTop(U.topF);
            for (int i = U.xi0; i <= U.xi1;) {
                if (!floorAt(U, i)) {
                    i++;
                    continue;
                }
                int j = i;
                while (j + 1 <= U.xi1 && floorAt(U, j + 1)) {
                    j++;
                }
                const int n = j - i + 1;
                fl.clear();
                for (int k = i; k <= j; k++) {
                    fl.push_back(floorAt(U, k));
                }
                for (const int side : {-1, 1}) {
                    const int e = side < 0 ? i : j, out = e + side;
                    const Surface& S = *fl[at(e - i)];
                    const bool uEnd =
                        !covers(U, out) || (covers(S, out) && uTop[out] > CF32(S.topF)[out] - JOIN);
                    if (!uEnd) {
                        continue;
                    }
                    const double ct = P.capThick * (1.0 + 0.3 * rnd()) + 3;
                    const int k0 = side < 0 ? std::min(j, i + 30) : std::max(i, j - 30);
                    const double c0 = CF32(fl[at(k0 - i)]->ceil)[k0];
                    const double R =
                        P.undercut > 0.01
                            ? std::max(0.0, std::min({n * 0.6, 80.0,
                                                      ((c0 - (uTop[e] + ct)) * 0.9 + 22) * P.undercut}))
                            : 0;
                    const double rn = std::max(4.0, std::min(ct * 0.8, n * 0.4));
                    for (int d = 0; d < n && (d < R || d < rn); d++) {
                        const int k = side < 0 ? i + d : j - d;
                        const F32 ceil(fl[at(k - i)]->ceil);
                        const double top = uTop[k];
                        double v = ceil[k];
                        if (d < R && v > top + ct) {
                            v = top + ct + (v - top - ct) * smoothstep(0, 1, d / R); // soft transition
                        }
                        if (d < rn) { // rounded nose, blends into the current ceiling
                            const double u = 1 - d / rn;
                            v = std::min(v, top + 3 + (v - top - 3) * std::sqrt(std::max(0.0, 1 - u * u)));
                        }
                        ceil.set(k, v);
                    }
                    U.ends.push_back({e, side, R});
                    // rounded top edge at a real end of the slab
                    if (!covers(U, out)) {
                        const double ch = std::min(18.0, ct * 0.55);
                        if (!U.plates.empty()) {
                            if (side < 0) {
                                U.plates.front().chL = std::max(U.plates.front().chL, ch);
                            } else {
                                U.plates.back().chR = std::max(U.plates.back().chR, ch);
                            }
                        }
                    }
                }
                i = j + 1;
            }
        }
        for (Gallery& g : L.galleries) { // overhang length for the end openings of the back wall
            const Surface& S = surfs[at(g.si)];
            const auto find = [&](int x, int side) {
                const int id = S.aboveId[at(x)];
                if (id >= 0) {
                    for (const SlabEnd& e : surfs[at(id)].ends) {
                        if (e.x == x && e.side == side) {
                            return e.R;
                        }
                    }
                }
                return 0.0;
            };
            if (g.leftOpen) {
                g.Rl = find(g.ga, -1);
            }
            if (g.rightOpen) {
                g.Rr = find(g.gb, 1);
            }
        }
    }
    // gallery floor: a thicker lit top face -> clearly reads as a path
    for (Surface& S : surfs) {
        if (!S.hasGal) {
            continue;
        }
        for (Plate& p : S.plates) {
            const double m = clamp(jsm::round((p.xa + p.xb) / 2), 0, NX - 1);
            if (!std::isnan(S.ceil[static_cast<size_t>(m)])) {
                p.face = std::max(p.face, 11 + 4 * (static_cast<double>(ihash(m, p.li, seed) & 255u) / 255));
            }
        }
    }
}

// ---- 3b. gallery back wall: pillars, arches and windows (background visible).
//          Openings only apply within their own gallery and a pillar always remains below every level.
void Generator::backWalls() {
    // a gallery whose floor curve sets a value of its cave (CurveParams) takes the openings of its back
    // wall from a stream of its own, the others from the shared one in their order
    core::Mulberry32 shared = streamOf(10);
    for (size_t index = 0; index < L.galleries.size(); index++) {
        const Gallery& g = L.galleries[index];
        const bool own = L.surfs[at(g.si)].own.cave();
        rnd = own ? streamOf(5000 + g.si) : shared;
        backWall(static_cast<int>(index));
        if (!own) {
            shared = rnd;
        }
    }
    rnd = shared;
}
// The openings of the back wall of gallery gi.
void Generator::backWall(int gi) {
    const Gallery g = L.galleries[at(gi)];
    const Surface& S = L.surfs[at(g.si)];
    const CF32 topF(S.topF), ceil(S.ceil);
    const auto fl = [&](double i) { return topF[iclamp(iround(i), S.xi0, S.xi1)]; };
    const auto ce = [&](double i) { return ceil[iclamp(iround(i), g.ga, g.gb)]; };
    const auto ext = [&](double a, double b, const auto& fn, bool mx) {
        double v = mx ? -Infinity : Infinity;
        for (int i = ifloor(a); i <= iceil(b); i++) {
            const double u = fn(i);
            v = mx ? std::max(v, u) : std::min(v, u);
        }
        return v;
    };
    const auto add = [&](Void e) {
        e.gi = gi;
        L.openings.push_back(e);
    };
    const double op = clamp(S.own.backOpen.value_or(P.backOpen), 0, 1);
    const int len = g.gb - g.ga + 1;
    const int nOpen = (g.leftOpen ? 1 : 0) + (g.rightOpen ? 1 : 0);
    // single run: a pillar always remains in the middle; several runs: an opening does not cross into
    // the part below another level
    // the pillar is mandatory only if this is the main support of the upper level (otherwise it has
    // one elsewhere)
    const Surface& U0 = L.surfs[at(S.aboveId[at(g.ga)])];
    const bool main = len >= 0.5 * (U0.xi1 - U0.xi0 + 1);
    const double pillar = main ? std::max(16.0, len * 0.3) : -20;
    const auto rxMaxFor = [&](int n) {
        return g.runs == 1 ? (len - pillar) / (0.7 * nOpen) : (n - 12) / 0.7;
    };
    double xa = g.ga, xb = g.gb;
    // end openings: the back wall recedes below the cantilever -> the overhang reads as an overhang,
    // and the pillar edge is concave (no straight vertical edges)
    const auto endOpen = [&](int xe, int dir, double R, int n) -> double {
        const double yT = ce(xe) + 3, yB = fl(xe);
        const double rx = std::min(rxMaxFor(n), std::max(R, 20.0) * (0.7 + 0.3 * rnd()) + 12 + 26 * op);
        const double ry = (yB - yT) * 0.5 * (1.04 + 0.12 * rnd());
        const double cy = (yT + yB) / 2 + (rnd() - 0.5) * 6;
        if (rx < 6 || ry < 8) {
            return 0;
        }
        add(makeVoid(VoidKind::Open, xe - dir * rx * 0.3, cy, rx, ry, 0, 0.06, rnd));
        return rx * 0.7;
    };
    if (g.leftOpen) {
        xa += endOpen(g.ga, 1, g.Rl, g.runL);
    }
    if (g.rightOpen) {
        xb -= endOpen(g.gb, -1, g.Rr, g.runR);
    }
    // (with rib gaps the openings of the back wall are the gaps between its pillars, see the ribs
    // PILLARS: no round arches or windows, which read as circles cut out of the wall)
    if (op < 0.04 || P.ribGaps >= 0.5) {
        return;
    }
    double pos = xa;
    for (int guard = 0; guard < 60; guard++) {
        const double pw = (28 + 46 * rnd()) * (1.35 - 0.75 * op);
        const double ow = (70 + 140 * rnd()) * (0.4 + 0.9 * op);
        if (pos + pw + ow + 26 > xb) {
            break;
        }
        const double a = pos + pw, b = a + ow, cx = (a + b) / 2;
        const double fMax = ext(a, b, fl, true), cMax = ext(a, b, ce, true), fMin = ext(a, b, fl, false);
        const double Hh = fMin - cMax, lintel = 9 + 0.13 * Hh;
        if (rnd() < 0.78 && Hh > 55) {
            // arch down to the floor
            const double ry = fMax + 3 - (cMax + lintel);
            if (ry > 26) {
                const double rot = (rnd() - 0.5) * 0.08;
                add(makeVoid(VoidKind::Open, cx, fMax + 3, ow / 2, ry, rot, 0.05, rnd));
            }
        } else {
            // window
            const double r = std::min(ow * 0.32, (Hh - lintel) * 0.3);
            if (r > 9) {
                const double el = 1 + 0.5 * rnd();
                const double cy = cMax + lintel + r + std::max(0.0, Hh - lintel - 2 * r - 14) * rnd() * 0.7;
                add(makeVoid(VoidKind::Open, cx, cy, r * std::sqrt(el), r / std::sqrt(el), flowAt(cx) * 0.5,
                             0.1, rnd));
            }
        }
        // small through hole in a pillar
        if (pw > 30 && rnd() < 0.4) {
            const double r = 5 + 8 * rnd();
            const double px = pos + pw * (0.35 + 0.3 * rnd());
            const double c0 = ce(px), f0 = fl(px);
            if (f0 - c0 > 70 + 2 * r) {
                const double yy = lerp(c0 + 22 + r, f0 - 24 - r, rnd());
                add(makeVoid(VoidKind::Open, px, yy, r * 1.3, r * 0.8, flowAt(px), 0.12, rnd));
            }
        }
        pos = b;
    }
}

// ---- 4. surface ends (free ends -> cliff) and undercut bottoms
void Generator::surfaceEnds() {
    std::vector<Surface>& surfs = L.surfs;
    // surface whose gallery lies directly below S in column i
    const auto galBelowT = [&](const Surface& S, int i) -> const Surface* {
        if (i < 0 || i >= NX) {
            return nullptr;
        }
        for (const Surface& T : surfs) {
            if (&T == &S || !T.hasGal || !covers(T, i)) {
                continue;
            }
            const double c = static_cast<double>(T.ceil[at(i)]);
            if (c == c &&
                std::abs(static_cast<double>(T.above[at(i)]) - static_cast<double>(S.topF[at(i)])) < 1) {
                return &T;
            }
        }
        return nullptr;
    };
    for (Surface& S : surfs) {
        for (Cliff& c : S.cliffs) {
            // interior cliff: the undercut must not enter the gallery below; if the cliff drops
            // to the gallery floor, it is the end of the slab -> the overhang shapes the gallery ceiling
            const int ih = iclamp(iround(c.xm) + (c.highLeft ? -6 : 6), 0, NX - 1);
            c.yBot = c.yLow - 3;
            const Surface* T = galBelowT(S, ih);
            if (T) {
                if (c.yLow >= CF32(T->topF)[ih] - JOIN) {
                    c.galEnd = true;
                } else {
                    c.yBot = std::min(c.yBot, CF32(T->ceil)[ih]);
                }
            }
        }
        struct End {
            double xe;
            int ie, out;
            bool highLeft;
        };
        const End ends[2] = {{S.x0, S.xi0, S.xi0 - 1, false}, {S.x1, S.xi1, S.xi1 + 1, true}};
        for (const End& end : ends) {
            const double xe = end.xe;
            const int ie = end.ie, out = end.out;
            const double yE = static_cast<double>(S.topC[at(ie)]);
            bool free = true;
            double yOut = G;
            if (out >= 0 && out < NX) {
                for (const Surface& T : surfs) {
                    if (&T == &S || !covers(T, out)) {
                        continue;
                    }
                    const double t = static_cast<double>(T.topF[at(out)]);
                    if (t < yE + 2) {
                        free = false;
                        break;
                    }
                    yOut = std::min(yOut, t);
                }
            }
            if (!free || yOut - yE <= minDrop + P.capThick * 0.5) {
                continue;
            }
            Cliff cl;
            cl.xm = xe;
            cl.xFoot = xe;
            cl.yHigh = yE;
            cl.yLow = yOut;
            cl.highLeft = end.highLeft;
            cl.end = true;
            cl.yBot = yOut < G ? yOut - 3 : G;
            cl.galEnd = false;
            const Surface* T = galBelowT(S, ie);
            if (T) {
                if (yOut >= CF32(T->topF)[ie] - 2) {
                    cl.galEnd = true; // the overhang above the gallery already shapes the ceiling
                } else {
                    cl.yBot = std::min(cl.yBot, CF32(T->ceil)[ie]);
                }
            }
            S.cliffs.push_back(cl);
        }
        for (const Cliff& c : S.cliffs) {
            L.cliffs.push_back(c);
        }
    }
}

// ---- 5. undercut below the cap at cliffs: a cove (cantilevers, anvils, mushrooms)
void Generator::undercuts() {
    stream(3);
    if (P.undercut > 0.01) {
        for (const Surface& S : L.surfs) {
            // a curve with values of its own takes the same draws here and gets its coves below
            coves(S, P.undercut, !hasOwn(S.si));
        }
    }
    sharedCount = L.voids.size();
    // the coves of the curves with values of their own (CurveParams), each from a stream of its own
    for (const Surface& S : L.surfs) {
        if (const double amount = S.own.undercut.value_or(P.undercut); hasOwn(S.si) && amount > 0.01) {
            ownStream(S.si, 0);
            coves(S, amount, true);
        }
    }
    underCount = L.voids.size();
}
// The coves at the cliffs of S, `amount` x their reach (Params::undercut). keep = one of the layout's;
// otherwise a shared cove under a curve with values of its own, kept aside for the grid of the shared
// arches and legs (sharedCoves).
void Generator::coves(const Surface& S, double amount, bool keep) {
    const CF32 topF(S.topF);
    const int xi0 = S.xi0, xi1 = S.xi1;
    for (const Cliff& c : S.cliffs) {
        const double capD = P.capThick * (0.85 + 0.35 * rnd());
        if (c.galEnd) {
            continue;
        }
        if (!c.end && S.hasGal) { // a step in a gallery floor stays vertical
            const int ci = iclamp(iround(c.xm), 0, NX - 1);
            if (!std::isnan(S.ceil[at(ci)])) {
                continue;
            }
        }
        const double yTop = c.yHigh + capD;
        const double yBot = std::min(c.yBot, yTop + COVE.maxH); // under a tall cliff: a notch
        const double ext = yBot - yTop;
        if (ext < 16) {
            continue;
        }
        // the cavity is a COVE under the cap (see inCove): the cap juts out as a cantilever over a
        // stem that is narrowest just below it and flares out to its foot. It reaches COVE.reach x
        // its height behind the face (shorter at a free end of a surface), but the stem keeps
        // COVE.stem of the formation's width behind the face (a cove on its other side takes as much)
        const int dir = c.highLeft ? -1 : 1; // towards the higher side
        int w = 0;
        const double yLevel = yTop + ext * 0.3;
        for (int k = iround(c.xm); k >= xi0 && k <= xi1; k += dir) {
            if (topF[k] > yLevel) {
                break;
            }
            w++;
        }
        const double maxCarve = std::max(0.0, (w - std::max(COVE.minStem, COVE.stem * w)) / 2);
        double reach = std::min(maxCarve, (ext * lerp(COVE.reach[0], COVE.reach[1], rnd()) + COVE.add) *
                                              amount * (c.end ? COVE.end : 1));
        // a riser of a staircase (TIERS): the cove stays in front of the riser above, the wall widens
        // towards its foot
        for (const TierFace& f : tierFaces[at(S.si)]) {
            if (std::abs(f.x - c.xm) <= 3) {
                reach = std::min(reach, f.coveReach);
            }
        }
        if (reach < 8) {
            continue;
        }
        const double foot = std::abs(c.xFoot - c.xm);
        Void u = makeVoid(VoidKind::Under, c.xm + dir * (reach - foot - UNDER_SIDE) / 2, (yTop + yBot) / 2,
                          (reach + foot + UNDER_SIDE) / 2, ext / 2, 0, 0, rnd);
        u.R += 4;
        u.xm = c.xm;
        u.yBot = yBot;
        u.ext = ext;
        u.reach = reach;
        u.tw = lerp(COVE.waist[0], COVE.waist[1], rnd());
        u.U0 = reach * lerp(COVE.base[0], COVE.base[1], rnd());
        u.flare = lerp(COVE.flare[0], COVE.flare[1], rnd());
        u.yClip = yBot;
        // and clipped at the foot of the cliff: in front of it the cove would lie in the open space
        // below the drop, where another level (or this surface after its next rise) can stand - it
        // was cut away there, its walk line included. Behind the face it never cuts into the cap
        // (capD below the top of the surface that owns the rock): where the walk line descends away
        // from the cliff it would reach it. Between the face and the foot it cuts all rock of this
        // surface (a cap clip there left a sloped sliver along the steep part)
        u.xClip = c.xm;
        u.xDir = dir;
        u.foot = foot;
        u.cap = capD;
        u.si = S.si;
        if (keep) {
            L.voids.push_back(u);
            L.stats.undercuts++;
        } else {
            sharedCoves.push_back(u);
        }
    }
}

// ---- 6. grid for placing cavities
// the grid only covers the band where rock can exist (rows from just above the highest plate down
// to the bottom of the world) -> memory does not grow with empty sky in tall worlds
void Generator::cavityGrid(std::span<const Void> coves) {
    GW = iceil(W / gs) + 1;
    GY0 = std::max(0, ifloor((L.minTop - 12) / gs));
    GH = std::max(1, iceil(H / gs) + 1 - GY0);
    const size_t cells = at(GW) * at(GH);
    gSolid.assign(cells, 0);
    gDepth.assign(cells, 0.0f);
    gOcc.assign(cells, 0);
    for (int gx = 0; gx < GW; gx++) {
        const double x = gx * gs;
        const bool inSpan = x >= L.x0 && x <= L.x1;
        stackAt(q, L, x);
        for (int gy = 0; gy < GH; gy++) {
            const double y = (gy + GY0) * gs;
            const size_t i = at(gy) * at(GW) + at(gx);
            if (y > G) { // 2 = below ground (not "air" for the DT)
                gSolid[i] = inSpan ? 2 : 0;
                continue;
            }
            const int r = resolveY(q, y);
            if (r < 0) { // air or gallery
                continue;
            }
            bool inU = false;
            const double dep = y - q.stkT[r];
            for (const Void& e : coves) {
                if (std::abs(x - e.cx) < e.R && std::abs(y - e.cy) < e.R &&
                    !underClipped(e, x, y, dep, q.stkS[r]) && inCove(e, x, y)) {
                    inU = true;
                    break;
                }
            }
            if (inU) {
                continue;
            }
            gSolid[i] = 1;
            gDepth[i] = static_cast<float>(y - q.stkT[r]);
        }
    }
    gDist = chamferDT(gSolid, GW, GH, gs);
}
// index of the grid node nearest to (x, y), -1 outside the grid
int Generator::gAt(double x, double y) const {
    const double gx = jsm::round(x / gs), gy = jsm::round(y / gs) - GY0;
    return (gx >= 0 && gy >= 0 && gx < GW && gy < GH) ? static_cast<int>(gy) * GW + static_cast<int>(gx) : -1;
}
bool Generator::occScan(const Void& e, double m, bool mark) {
    const double R = e.R + m;
    const int ga = std::max(0, ifloor((e.cx - R) / gs)), gb = std::min(GW - 1, iceil((e.cx + R) / gs));
    const int ha = std::max(0, ifloor((e.cy - R) / gs) - GY0),
              hb = std::min(GH - 1, iceil((e.cy + R) / gs) - GY0);
    const double lim = (1 + e.amp) * (1 + e.amp);
    for (int gy = ha; gy <= hb; gy++) {
        for (int gx = ga; gx <= gb; gx++) {
            const double dx = gx * gs - e.cx, dy = (gy + GY0) * gs - e.cy;
            const double lx = (dx * e.ca + dy * e.sa) / (e.rx + m),
                         ly = (-dx * e.sa + dy * e.ca) / (e.ry + m);
            if (lx * lx + ly * ly > lim) {
                continue;
            }
            const size_t i = at(gy) * at(GW) + at(gx);
            if (mark) {
                gOcc[i] = 1;
            } else if (gOcc[i]) {
                return false;
            }
        }
    }
    return true;
}

// ---- 7. large arches (in the lowest mass, reaching the ground)
// an arch keeps this much rock from the other cavities (the occupancy grid)
constexpr double ARCH_MARGIN = 14;
bool Generator::archOK(const Void& e, double capD) {
    for (int k = 0; k < 44; k++) {
        const Point p = ellPoint(e, k / 44.0 * jsm::PI * 2);
        if (p.y > G - 4) {
            continue;
        }
        const int i = gAt(p.x, p.y);
        if (i < 0 || gSolid[at(i)] != 1) {
            return false;
        }
        if (static_cast<double>(gDist[at(i)]) < 16) {
            return false;
        }
        if (p.y < e.cy && static_cast<double>(gDepth[at(i)]) < capD * 0.85) {
            return false;
        }
    }
    return occScan(e, ARCH_MARGIN, false);
}
void Generator::arches() {
    stream(5);
    for (int a = 0; a < P.arches; a++) {
        if (!arch(P.archSize, L.x0, L.x1, -1)) {
            break;
        }
    }
}
// One large arch at x in xa..xb, `size` x the usual width (Params::archSize): the best of 70 tries.
// si >= 0: one of that curve's own, where it owns the rock (CurveParams); -1: a shared one, left out
// under a curve with arches of its own after all its draws (so the later ones stay as they were).
// @return false when no try fits.
bool Generator::arch(double size, double xa, double xb, int si) {
    std::optional<Void> best;
    double bestScore = 0;
    int bestOwner = -1;
    for (int t = 0; t < 70; t++) {
        const double x = lerp(xa, xb, 0.06 + 0.88 * rnd());
        if (!stackAt(q, L, x)) {
            continue;
        }
        const int owner = q.stkS[q.stkN - 1];
        if (si >= 0 && owner != si) {
            continue;
        }
        const double T = G - q.stkT[q.stkN - 1];
        const double capD = std::max(P.capThick * 1.1, T * 0.2);
        double h = std::min(ARCH.maxH, (T - capD) * (0.75 + 0.22 * rnd()));
        const double aspect =
            (1.15 + 0.5 * rnd()) * size; // wide, flat arches (reference: width / height ~ 2.3)
        const double rot = flow * 0.1 + (rnd() - 0.5) * 0.1;
        for (int k = 0; k < 7 && h >= 40; k++, h *= 0.86) {
            const double ry = h * 0.62, rx = h * aspect * 0.8;
            const Void e = makeVoid(VoidKind::Arch, x, G - h + ry, rx, ry, rot, 0.035, rnd);
            if (!archOK(e, capD)) {
                continue;
            }
            const double score = rx * h * (0.8 + 0.4 * rnd());
            if (score > bestScore) {
                bestScore = score;
                best = e;
                bestOwner = owner;
            }
            break;
        }
    }
    if (!best) {
        return false;
    }
    best->through = true;
    best->s = 0.9;
    setBackOffset(*best, (rnd() - 0.5) * 0.06, 0.05);
    occScan(*best, ARCH_MARGIN, true);
    if (si < 0 && hasOwn(bestOwner)) {
        sharedArches[at(bestOwner)]++;
    } else {
        addOpening(*best, ARCH_MARGIN);
        L.stats.arches++;
    }
    return true;
}
void Generator::addOpening(const Void& e, double margin) {
    archList.push_back(static_cast<int>(L.voids.size()));
    archMargin.push_back(margin);
    L.voids.push_back(e);
}

// ---- 7b. LEGS: smaller openings reaching the ground under the formations. The references stand on legs:
// besides the large arch a formation has 1-3 oval openings at its base with struts of rock between them.
// Arches as well (air in the classification: the collision and the walkable lines follow them), but
// rounder and lower, kept LEGS.leg from each other and LEGS.side from other open space (so a leg never
// gets thin or cut off).
void Generator::legs() {
    stream(15);
    if (P.legs > 0.01) {
        const CF32 lowTop(L.lowTop);
        int span = 0;
        for (int k = ux0; k <= ux1; k++) {
            if (G - lowTop[k] >= LEGS.minT) {
                span++;
            }
        }
        legPass(jsm::round(P.legs * span / LEGS.every), L.x0, L.x1, -1);
    }
}
bool Generator::legOK(const Void& e, double capD) {
    const CF32 lowTop(L.lowTop);
    for (int k = 0; k < 44; k++) {
        const Point p = ellPoint(e, k / 44.0 * jsm::PI * 2);
        if (p.y > G - 4) {
            continue;
        }
        const int i = gAt(p.x, p.y);
        if (i < 0 || gSolid[at(i)] != 1 || static_cast<double>(gDist[at(i)]) < LEGS.side) {
            return false;
        }
        if (G - lowTop[iclamp(iround(p.x), 0, NX - 1)] < LEGS.minT) {
            return false;
        }
        if (p.y < e.cy && static_cast<double>(gDepth[at(i)]) < capD) {
            return false;
        }
    }
    return occScan(e, LEGS.leg / 2, false);
}
// `want` legs at x in xa..xb. si >= 0: legs of that curve's own, where it owns the rock (CurveParams);
// -1: shared ones, left out under a curve with legs of its own after all their draws.
void Generator::legPass(double want, double xa, double xb, int si) {
    const double half = LEGS.leg / 2;
    int n = 0;
    for (int t = 0; t < want * 40 && n < want; t++) {
        const double x = lerp(xa, xb, 0.03 + 0.94 * rnd());
        if (!stackAt(q, L, x)) {
            continue;
        }
        const int owner = q.stkS[q.stkN - 1];
        if (si >= 0 && owner != si) {
            continue;
        }
        const double T = G - q.stkT[q.stkN - 1];
        if (T < LEGS.minT) {
            continue;
        }
        const double capD = std::max(P.capThick * 1.2, T * 0.25);
        const double round = lerp(LEGS.round[0], LEGS.round[1], rnd());
        const double rot = flow * 0.15 + (rnd() - 0.5) * 0.16;
        for (double h = std::min(LEGS.maxH, (T - capD) * lerp(LEGS.h[0], LEGS.h[1], rnd())); h >= LEGS.minH;
             h *= 0.86) {
            const double ry = h * 0.62;
            Void e = makeVoid(VoidKind::Arch, x, G - h + ry, ry * round, ry, rot, 0.05, rnd);
            if (!legOK(e, capD)) {
                continue;
            }
            e.through = true;
            e.s = 0.9;
            setBackOffset(e, (rnd() - 0.5) * 0.06, 0.05);
            occScan(e, half, true);
            if (si < 0 && hasOwn(owner)) {
                // left out
            } else {
                addOpening(e, half);
                L.stats.legs++;
            }
            n++;
            break;
        }
    }
}

// ---- 7c. the arches and legs of the curves with values of their own (CurveParams). The shared ones
// above were placed as if there were no such curves: on the grid of the shared coves, keeping clear of
// the openings they left out under them. Now the grid gets the layout's coves and marks only the
// openings that stay; then every such curve gets its own, arches before legs as above, each from a
// stream of its own.
void Generator::ownOpenings() {
    if (std::ranges::none_of(L.surfs, [](const Surface& S) { return S.own.openings(); })) {
        return;
    }
    cavityGrid({L.voids.data(), underCount});
    for (size_t k = 0; k < archList.size(); k++) {
        occScan(L.voids[at(archList[k])], archMargin[k], true);
    }
    for (const Surface& S : L.surfs) {
        if (!hasOwn(S.si)) {
            continue;
        }
        ownStream(S.si, 1);
        const double count = S.own.arches.value_or(sharedArches[at(S.si)]),
                     size = S.own.archSize.value_or(P.archSize);
        for (int a = 0; a < count; a++) {
            if (!arch(size, S.x0, S.x1, S.si)) {
                break;
            }
        }
    }
    const CF32 lowTop(L.lowTop);
    for (const Surface& S : L.surfs) {
        const double amount = S.own.legs.value_or(P.legs);
        if (!hasOwn(S.si) || !(amount > 0.01)) {
            continue;
        }
        ownStream(S.si, 2);
        int span = 0;
        for (int k = std::max(ux0, S.xi0); k <= std::min(ux1, S.xi1); k++) {
            if (G - lowTop[k] >= LEGS.minT && stackAt(q, L, k) && q.stkS[q.stkN - 1] == S.si) {
                span++;
            }
        }
        legPass(jsm::round(amount * span / LEGS.every), S.x0, S.x1, S.si);
    }
}

// ---- 8. tafoni: packing holes from larger to smaller
void Generator::tafoni() {
    stream(6);
    // arches become "air" for the distance -> holes cluster along arches, undercuts, galleries and edges
    for (const int index : archList) {
        const Void& a = L.voids[at(index)];
        const int ga = std::max(0, ifloor((a.cx - a.R) / gs)),
                  gb = std::min(GW - 1, iceil((a.cx + a.R) / gs));
        const int ha = std::max(0, ifloor((a.cy - a.R) / gs) - GY0);
        const int hb = std::min(GH - 1, iceil((a.cy + a.R) / gs) - GY0);
        for (int gy = ha; gy <= hb; gy++) {
            for (int gx = ga; gx <= gb; gx++) {
                const size_t i = at(gy) * at(GW) + at(gx);
                if (gSolid[i] == 1 && ellFront(q, a, gx * gs, (gy + GY0) * gs) <= 1) {
                    gSolid[i] = 0;
                }
            }
        }
    }
    if (!archList.empty()) {
        gDist2 = chamferDT(gSolid, GW, GH, gs);
    }
    const std::vector<float>& dist2 = archList.empty() ? gDist : gDist2;
    const CF32 topC(L.topC);
    double rockArea = 0;
    for (int k = ux0; k <= ux1; k++) {
        rockArea += std::max(0.0, G - topC[k]);
        for (const Surface& S : L.surfs) {
            if (!S.hasGal || !covers(S, k)) {
                continue;
            }
            const double c = static_cast<double>(S.ceil[at(k)]);
            if (c == c) {
                rockArea -= std::max(0.0, static_cast<double>(S.topF[at(k)]) - c);
            }
        }
    }
    const double levels[] = {1.0, 0.74, 0.55, 0.41, 0.3, 0.22};
    const double rMax = 44 * P.holeSize;
    for (const double lv : levels) {
        const double r = rMax * lv;
        const double tries = jsm::round(P.holeDensity * rockArea / (jsm::PI * r * r) * 1.6);
        const double wall = std::max(4.5, r * 0.32);
        // below the cap band: the cap is made of plates, never holed
        const double capMin = P.capThick * 1.2 + 6 + 4 * lv;
        const double baseKeep = 24 + r * 0.25;
        for (int t = 0; t < tries; t++) {
            const double x = lerp(L.x0, L.x1, rnd());
            const double ts = stackAt(q, L, x) ? q.stkT[0] : Infinity;
            const double yMin = ts + capMin + r * 0.6, yMax = G - baseKeep - r * 0.6;
            if (yMax <= yMin) {
                continue;
            }
            const double y = lerp(yMin, yMax, rnd());
            const int ic0 = gAt(x, y);
            if (ic0 < 0 || gSolid[at(ic0)] != 1) {
                continue;
            }
            const double cl = perlin(x / 230, y / 230, seed + 21); // clustering into swarms
            const double prox =
                jsm::exp(-static_cast<double>(dist2[at(ic0)]) / 70); // proximity to an arch / edge
            if (rnd() > (0.1 + 0.9 * smoothstep(-0.2, 0.4, cl)) * (0.3 + 0.7 * prox)) {
                continue;
            }
            // elongation along the flow (the windows of the references are round to oval)
            const double el = 1.05 + 0.75 * rnd();
            const double rx = r * std::sqrt(el), ry = r / std::sqrt(el);
            const double rot = flowAt(x) + (rnd() - 0.5) * 0.6;
            Void e = makeVoid(VoidKind::Hole, x, y, rx, ry, rot, 0.15, rnd);
            // check: wall towards outside air, cap above, ground below, no overlap
            bool ok = true;
            for (int k = 0; k < 20 && ok; k++) {
                const Point p = ellPoint(e, k / 20.0 * jsm::PI * 2);
                if (p.y > G - baseKeep) {
                    ok = false;
                    break;
                }
                const int i = gAt(p.x, p.y);
                if (i < 0 || gSolid[at(i)] != 1 || static_cast<double>(dist2[at(i)]) < wall ||
                    static_cast<double>(gDepth[at(i)]) < capMin) {
                    ok = false;
                }
            }
            // (HOLES is tested here, after the draws a rejected hole always made: the holes of rock no
            // taller than the tuned one, which all lie close enough, stay as they were)
            if (!ok || static_cast<double>(dist2[at(ic0)]) > holeReach(L, x, y, HOLES.tafoni) ||
                !occScan(e, wall * 0.5, false)) {
                continue;
            }
            const bool thr = rnd() < clamp(P.throughRatio * (0.45 + 0.75 * lv), 0, 1);
            e.through = thr;
            e.s = thr ? 0.6 + 0.2 * rnd() : 0.5 + 0.25 * rnd();
            const double backX = (rnd() - 0.5) * 0.25;
            const double backY = -(0.12 + 0.14 * rnd());
            setBackOffset(e, backX, backY); // the tunnel floor is visible
            L.voids.push_back(e);
            occScan(e, wall * 0.5, true);
            L.stats.holes++;
            if (thr) {
                L.stats.through++;
            } else {
                L.stats.blind++;
            }
        }
    }
}

// ---- 9. talus blocks at the base and inside arches - always below the lowest surface
// a block: a convex hexagon (chamfered top corners, slightly inset bottom corners); `layer` in [0, 1] =
// how far in front of the others it lies (plates: smaller blocks in front of larger ones). Returns the
// index of the block in L.blocks or -1 (the block or null in the reference)
int Generator::addBlock(double xl, double xr, double yb, double h, double tilt, double layer) {
    const CF32 lowTop(L.lowTop);
    xl = std::max(xl, L.x0 - 2);
    xr = std::min(xr, L.x1 + 2);
    const double w = xr - xl;
    if (w < 6) {
        return -1;
    }
    double minTop = Infinity;
    for (int k = std::max(ux0, ifloor(xl)); k <= std::min(ux1, iceil(xr)); k++) {
        minTop = std::min(minTop, lowTop[k]);
    }
    h = std::min(h, yb - minTop - 2);
    if (h < 3) {
        return -1;
    }
    const double yc = yb - h;
    double yTL = yc - tilt * w * 0.5, yTR = yc + tilt * w * 0.5;
    yTL = clamp(yTL, minTop + 1, yb - 2.5);
    yTR = clamp(yTR, minTop + 1, yb - 2.5);
    const double hL = yb - yTL, hR = yb - yTR;
    const double ch1 = std::min(hL * 0.4, 2 + rnd() * 5);
    const double ch2 = std::min(hR * 0.4, 2 + rnd() * 5);
    const double sl = rnd() * std::min(5.0, w * 0.1);
    const double sr = rnd() * std::min(5.0, w * 0.1);
    const double poly[6][2] = {{xl + sl, yb},   {xl, yTL + ch1}, {xl + ch1, yTL},
                               {xr - ch2, yTR}, {xr, yTR + ch2}, {xr - sr, yb}};
    Block b;
    for (size_t k = 0; k < 6; k++) {
        const double* a = poly[k];
        const double* next = poly[(k + 1) % 6];
        b.edges[4 * k] = next[0] - a[0];
        b.edges[4 * k + 1] = next[1] - a[1];
        b.edges[4 * k + 2] = a[0];
        b.edges[4 * k + 3] = a[1];
    }
    b.xl = xl;
    b.xr = xr;
    b.yb = yb;
    b.yTL = yTL;
    b.yTR = yTR;
    b.minx = xl;
    b.maxx = xr;
    b.miny = std::min(yTL, yTR);
    b.maxy = yb;
    b.face = 2.5 + rnd() * 4;
    b.nx = (rnd() - 0.5) * 0.55;
    b.ny = (rnd() - 0.5) * 0.3;
    b.tilt = (yTR - yTL) / w;
    b.alb = 0.9 + 0.2 * rnd();
    b.layer = clamp(layer, 0, 1);
    L.blocks.push_back(b);
    return static_cast<int>(L.blocks.size()) - 1;
}
void Generator::talus() {
    stream(7);
    const CF32 lowTop(L.lowTop);
    const auto lr = [&](const std::array<double, 2>& r) { return r[0] + (r[1] - r[0]) * rnd(); };
    if (P.rubble > 0.01) {
        const TalusTable& TB = TALUS;
        const double amt = 0.6 + 0.4 * P.rubble;
        const bool strip = TB.strip != 0;
        // inside an opening reaching the ground (arch, leg) at most 0.3 x the height of the opening there, so
        // the talus does not hide a leg opening
        const auto openCap = [&](double xc) {
            double c = Infinity;
            for (const int index : archList) {
                const Void& a = L.voids[at(index)];
                const double u = (xc - a.cx) / a.rx;
                if (std::abs(u) < 1) {
                    c = std::min(c, std::max(6.0, 0.3 * (G - (a.cy - a.ry * std::sqrt(1 - u * u)))));
                }
            }
            return c;
        };
        const auto tAt = [&](double x) { return G - lowTop[iclamp(iround(x), ux0, ux1)]; };
        // the edges of the rock on the ground (the sides of the openings at the ground, the ends of the
        // formations) and the heaps at some of them (see TALUS): in random order, each at least heapGap
        // from the others
        const auto openAt = [&](double x) { // the opening (its index in L.voids) or -1
            for (const int index : archList) {
                const Void& a = L.voids[at(index)];
                if (std::abs(x - a.cx) < 0.8 * a.rx) {
                    return index;
                }
            }
            return -1;
        };
        struct Heap {
            double x, h, s, p;
        };
        std::vector<Heap> cand;
        struct Edge {
            bool on;
            int k, oa;
        };
        std::optional<Edge> prev;
        for (int k = ux0; k <= ux1; k += 2) {
            const int oa = openAt(k);
            const bool on = G - lowTop[k] >= TB.footT && oa < 0;
            if (prev && on != prev->on) {
                const int op = on ? prev->oa : oa; // the opening beside the edge (if any)
                double hp = std::min(tAt(on ? k : prev->k) * lr(TB.heapH), TB.heapMax);
                if (op >= 0) {
                    const Void& o = L.voids[at(op)];
                    hp = std::min(hp, TB.heapOpen * (G - (o.cy - o.ry)));
                }
                const double slope = lr(TB.heapSlope);
                const double chance = rnd();
                cand.push_back({static_cast<double>(k - 1 - (on ? 1 : -1) * 8), hp * amt, slope, chance});
            }
            prev = Edge{on, k, oa};
        }
        for (int i = static_cast<int>(cand.size()) - 1; i > 0; i--) {
            const int j = ifloor(rnd() * (i + 1));
            std::swap(cand[at(i)], cand[at(j)]);
        }
        std::vector<Heap> heaps;
        for (const Heap& e : cand) {
            if (e.p < TB.heapP && e.h >= 12 &&
                std::all_of(
                    heaps.begin(), heaps.end(),
                    [&](const Heap& other) { return std::abs(other.x - e.x) >= TB.heapGap; })) {
                heaps.push_back(e);
            }
        }
        const auto heapAt = [&](double x) {
            double hh = 0;
            for (const Heap& e : heaps) {
                hh = std::max(hh, e.h - e.s * std::abs(x - e.x));
            }
            return hh;
        };
        // base: the heaps and long low slabs between them; first the sizes, then the lean (it needs both
        // neighbours)
        struct Base {
            double x, w, h;
            bool hasSlope; // `slope != null`
            double slope;
        };
        std::vector<Base> base;
        double x = L.x0 - 6;
        while (x < L.x1) {
            const double f = lr({0.85, 1.1});
            const bool inHeap = heapAt(x + 30) > 10;
            const bool boulder = !inHeap && rnd() < TB.boulderP;
            const double own = (boulder ? lr(TB.boulder) : lr(TB.slab)) * amt;
            const double ratio = boulder ? lr(TB.bw) : lr(TB.sw);
            double w = inHeap ? lr(TB.heapW) : clamp(own * ratio, TB.minW, TB.maxW) * (0.8 + 0.2 * P.rubble);
            const double xc = x + w / 2, T = tAt(xc);
            const double h =
                std::min({std::max(heapAt(xc) * f, own), T * (inHeap || boulder ? 0.45 : 0.36), openCap(xc)});
            if (!inHeap && !boulder) {
                w = clamp(h * ratio, TB.minW, TB.maxW) * (0.8 + 0.2 * P.rubble);
            }
            if (strip && !inHeap && !boulder) { // (the ground strip: no slabs between)
                x += w * (1 - lr(TB.overlap));
                continue;
            }
            // on a heap: the top follows its slope (tilt > 0: the left end higher), at most 0.8 x the height
            // between the ends
            const double dh = inHeap ? heapAt(x) - heapAt(x + w) : 0;
            const bool hasSlope = std::abs(dh) > 4;
            base.push_back({x, w, h, hasSlope, hasSlope ? clamp(dh * f, -0.8 * h, 0.8 * h) / w : 0});
            x += w * (1 - lr(TB.overlap));
        }
        for (size_t i = 0; i < base.size(); i++) {
            const Base b = base[i];
            const double hp = i > 0 ? base[i - 1].h : 0, hn = i + 1 < base.size() ? base[i + 1].h : 0;
            // tilt > 0: the left end higher. A block lower than a neighbour leans on it (the end next to it
            // raised)
            const bool taller = std::max(hp, hn) > b.h * 1.2;
            const double tilt =
                b.hasSlope ? b.slope
                           : (taller ? (hp > hn ? 1 : -1) * lr(TB.lean) : (rnd() - 0.5) * 0.4) * b.h / b.w;
            const double layer = 1 - b.h / 40 + 0.3 * (rnd() - 0.5);
            const int index = addBlock(b.x, b.x + b.w, G + 1, b.h, tilt, layer);
            if (index < 0) {
                continue;
            }
            const Block B = L.blocks[at(index)]; // a copy: the second layer below is added to L.blocks
            if (b.w < TB.stackMin || B.yb - std::max(B.yTL, B.yTR) < 8 ||
                rnd() >= TB.stack * std::min(1.0, P.rubble)) {
                continue;
            }
            // a second layer on its top, towards its higher end, following its tilt; never narrower than
            // stackW x its height
            const double xc = (B.xl + B.xr) / 2, h1 = B.yb - (B.yTL + B.yTR) / 2;
            const double h2Random = 6 + rnd() * 12;
            const double h2 = std::min({tAt(xc) * 0.2, h2Random, std::max(0.0, openCap(xc) - h1 + 2)});
            const double w2 = std::min(b.w * 0.75, std::max(TB.stackW * h2, b.w * (0.35 + 0.3 * rnd())));
            const double xs = B.tilt < 0 ? B.xr - w2 - (b.w - w2) * (0.15 + 0.35 * rnd())
                                         : B.xl + (b.w - w2) * (0.15 + 0.35 * rnd());
            const auto yTop = [&](double xx) { return B.yTL + B.tilt * (xx - B.xl); };
            const double tilt2 = -B.tilt + (rnd() - 0.5) * 0.05;
            addBlock(xs, xs + w2, yTop(xs + w2 / 2) + 2, h2, tilt2, B.layer);
        }
        // the floor of an arch: a continuous strip of long, flat, slightly tilted slabs (the ground strip of
        // the reference runs under the arch too), here and there a second layer on top
        if (!strip) {
            for (const int index : archList) {
                const Void a = L.voids[at(index)];
                const double span = a.rx * 0.82; // half width of the opening at the ground
                double xf = a.cx - span;
                while (xf < a.cx + span - 10) {
                    const double w = (55 + rnd() * 110) * (0.8 + 0.2 * P.rubble);
                    const double h1 =
                        (5 + rnd() * 6) * std::min(1.5, 0.6 + 0.4 * P.rubble); // thin: the opening stays open
                    const double tilt = (rnd() - 0.5) * 0.1;
                    const double layer = 0.6 + 0.3 * rnd();
                    addBlock(xf, std::min(xf + w, a.cx + span + 12), G + 1, h1, tilt, layer);
                    if (rnd() < 0.3 * std::min(1.0, P.rubble)) {
                        const double h2 = 4 + rnd() * 4;
                        const double w2 =
                            std::min(w * 0.8, std::max(TB.stackW * h2, w * (0.35 + 0.4 * rnd())));
                        const double xs = xf + rnd() * (w - w2);
                        const double tilt2 = (rnd() - 0.5) * 0.08;
                        addBlock(xs, xs + w2, G + 2 - h1, h2, tilt2, 0.6);
                    }
                    xf += w - (4 + rnd() * 14); // overlapping, like the base slabs
                }
            }
        }
        // in front: a few low wide slabs lying on the ground
        const TalusTable::Front& F = TB.front;
        x = L.x0 + rnd() * F.gap[1];
        while (x < L.x1) {
            const double w = lr(F.w);
            if (rnd() < F.p * std::min(1.5, P.rubble) && !strip) {
                const double h = lr(F.h) * (0.7 + 0.3 * P.rubble);
                const double tilt = (rnd() - 0.5) * 0.06;
                addBlock(x, x + w, G + 2.5, h, tilt, 1);
            }
            x += w + lr(F.gap);
        }
    }
    L.stats.blocks = static_cast<int>(L.blocks.size());
}

// ---- 10. spatial indices
void Generator::spatialIndices() {
    const auto bucket = [&](const std::vector<Void>& list, std::vector<std::vector<int>>& bk, double pad) {
        for (size_t i = 0; i < list.size(); i++) {
            const Void& e = list[i];
            const int a = static_cast<int>(clamp(std::floor((e.cx - e.R - pad) / L.BK), 0, L.NB - 1));
            const int b = static_cast<int>(clamp(std::floor((e.cx + e.R + pad) / L.BK), 0, L.NB - 1));
            for (int k = a; k <= b; k++) {
                bk[at(k)].push_back(static_cast<int>(i));
            }
        }
    };
    bucket(L.voids, L.voidBk, L.warpA);
    bucket(L.openings, L.openBk, L.warpA);
    for (size_t i = 0; i < L.blocks.size(); i++) {
        const Block& bl = L.blocks[i];
        const int a = static_cast<int>(clamp(std::floor(bl.minx / L.BK), 0, L.NB - 1));
        const int b = static_cast<int>(clamp(std::floor(bl.maxx / L.BK), 0, L.NB - 1));
        for (int k = a; k <= b; k++) {
            L.blockBk[at(k)].push_back(static_cast<int>(i));
        }
        L.blockMinY = std::min(L.blockMinY, bl.miny);
        L.minTop = std::min(L.minTop, bl.miny - 2);
    }
    L.stats.levels = static_cast<int>(L.surfs.size());
    L.stats.galleries = static_cast<int>(L.galleries.size());
    L.stats.openings = static_cast<int>(L.openings.size());
}
} // namespace

Layout generate(const std::vector<Curve>& curves, const Params& params, std::span<const CurveParams> own) {
    return Generator(params).run(curves, own);
}
} // namespace prkos::terrain::layout
