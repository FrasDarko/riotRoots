// The openings of the body in the OchreV1 look (ribs::voronoiOchre). The candidate cells lie on a lattice
// anchored in the level's world, so a candidate has the same position, direction, shape, decision and class
// in every piece, at every resolution and in a preview. See ribs.hpp (OchreTable) and DETERMINISM.md.
#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/parallel.hpp"
#include "prkos/procgen/terrain/ribs.hpp"
#include "prkos/procgen/terrain/trace.hpp"
#include "ribsInternal.hpp"
#include "ribsShared.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace prkos::terrain::ribs {
namespace {
using namespace detail;
using core::clamp;
using core::r2;
using core::smoothstep;
namespace vis = visual;

/// A candidate cell: its centre, its metric and its decision.
struct Candidate {
    std::int32_t i{}, j{}; ///< Global lattice indices.
    double x{}, y{};       ///< Centre, units of the piece.
    double dx{1}, dy{};    ///< Direction of the cell's long axis (y down), a unit vector.
    double elong{1};       ///< Axis ratio, long over short.
    bool keep{};           ///< Whether it may hold an opening.
};

/// What a query at a point finds: the cell that owns it and the rib potential of that cell.
struct Cell {
    const Candidate* owner{};
    double c{INF};
};

/// Everything the opening potential needs.
struct OchreField : Distances {
    double G{}, rim{}, capRim{}, base{}, round{}, flare{};
    std::array<double, 2> wR{};
    double cellSize{}; ///< Spacing of the lattice, units.
    double rowH{};     ///< Distance between two rows, units.
    double cosG{}, sinG{};
    double warp{}; ///< Units.
    std::uint32_t seed{};
    vis::WorldFrame frame;
    // the dense array of candidates: index (i - i0, j - j0)
    std::int32_t i0{}, j0{}, ni{}, nj{};
    std::vector<Candidate> cands;

    const Candidate* at(std::int32_t i, std::int32_t j) const {
        if (i < i0 || j < j0 || i >= i0 + ni || j >= j0 + nj) {
            return nullptr;
        }
        return &cands[static_cast<std::size_t>(j - j0) * ni + (i - i0)];
    }

    /// The point of the level in units: the lattice works in them.
    double worldX(double x) const {
        return frame.xM(x) * vis::unitsPerMetre;
    }
    double worldY(double y) const {
        return frame.yM(y) * vis::unitsPerMetre;
    }

    // the rib width between two candidates: one number per pair
    double width(const Candidate& a, const Candidate& b) const {
        const Candidate& p = std::tie(a.j, a.i) < std::tie(b.j, b.i) ? a : b;
        const Candidate& q = &p == &a ? b : a;
        std::uint32_t h = vis::mix32(seed ^ 0x6a09e667u);
        h = vis::mix32(h ^ static_cast<std::uint32_t>(p.i));
        h = vis::mix32(h ^ static_cast<std::uint32_t>(p.j));
        h = vis::mix32(h ^ static_cast<std::uint32_t>(q.i));
        h = vis::mix32(h ^ static_cast<std::uint32_t>(q.j));
        h = vis::mix32(h ^ 38u);
        return wR[0] + (wR[1] - wR[0]) * (static_cast<double>(h >> 8) * (1.0 / 16777216.0));
    }

    /// The metric of a cell: the distance (d) from its centre, long axis shortened by `elong`.
    static double metric(const Candidate& k, double px, double py) {
        const double ex = px - k.x, ey = py - k.y;
        return jsm::hypot((ex * k.dx + ey * k.dy) / k.elong, -ex * k.dy + ey * k.dx);
    }
    /// The gradient of metric() with respect to the point.
    static std::array<double, 2> gradient(const Candidate& k, double px, double py, double m) {
        const double ex = px - k.x, ey = py - k.y;
        const double a = (ex * k.dx + ey * k.dy) / (k.elong * k.elong), b = -ex * k.dy + ey * k.dx;
        const double s = 1 / std::max(m, 1e-9);
        return {(a * k.dx - b * k.dy) * s, (a * k.dy + b * k.dx) * s};
    }

    /// The cell at (x, y): its owner and the potential of its ribs (> 0 inside the cell shrunk by half the
    /// rib width), 0 owner when the lattice does not reach.
    Cell cellAt(double x, double y) const {
        const double sx = (frame.xM(x) * vis::unitsPerMetre), sy = (frame.yM(y) * vis::unitsPerMetre);
        const double mx = frame.xM(x), my = frame.yM(y);
        // the warped sampling point (the warp is a smooth field of the level's metres)
        const double wx = sx + warp * (2 * vis::N(seed, mx / 7, my / 7, 31) - 1);
        const double wy = sy + warp * (2 * vis::N(seed, mx / 7, my / 7, 32) - 1);
        const double px = x + (wx - sx), py = y + (wy - sy); // units of the piece
        const double u = (wx * cosG + wy * sinG) / OCHRE.latticeElong, v = -wx * sinG + wy * cosG;
        const std::int32_t jc = vis::latticeIndex(v / rowH + 0.5);
        const std::int32_t ic = vis::latticeIndex(u / cellSize - 0.5 * (jc & 1) + 0.5);
        constexpr int maxRadius = 8;
        struct Entry {
            const Candidate* k;
            double m;
        };
        std::array<Entry, (2 * maxRadius + 1) * (2 * maxRadius + 1)> found;
        Cell cell;
        double d1 = INF, d2 = INF;
        const Candidate* best = nullptr;
        int n = 0;
        int done = -1; // the radius up to which every candidate has been measured
        for (int r = 2; r <= maxRadius; r++) {
            for (std::int32_t j = jc - r; j <= jc + r; j++) {
                for (std::int32_t i = ic - r; i <= ic + r; i++) {
                    if (std::max(std::abs(j - jc), std::abs(i - ic)) <= done) {
                        continue;
                    }
                    const Candidate* k = at(i, j);
                    if (!k) {
                        continue;
                    }
                    const double m = metric(*k, px, py);
                    found[static_cast<std::size_t>(n++)] = {k, m};
                    if (m < d1 || (m == d1 && std::tie(k->j, k->i) < std::tie(best->j, best->i))) {
                        d2 = d1;
                        d1 = m;
                        best = k;
                    } else if (m < d2) {
                        d2 = m;
                    }
                }
            }
            done = r;
            // no candidate beyond this window is nearer than `bound` in the plane, hence than bound / 3.2
            const double bound = std::max(0.0, (r - 1) * rowH - OCHRE.jitter * cellSize);
            if (bound / OCHRE.elong[1] > d2) {
                break;
            }
        }
        if (!best) {
            return cell;
        }
        cell.owner = best;
        const std::array<double, 2> gb = gradient(*best, px, py, d1);
        for (int e = 0; e < n; e++) {
            const Candidate* k = found[static_cast<std::size_t>(e)].k;
            if (k == best) {
                continue;
            }
            const double m = found[static_cast<std::size_t>(e)].m;
            if ((m - d1) > 3 * cellSize) {
                continue;
            }
            const std::array<double, 2> gk = gradient(*k, px, py, m);
            const double len = jsm::hypot(gk[0] - gb[0], gk[1] - gb[1]);
            const double t = (m - d1) / std::max(len, 1e-9) - width(*best, *k) / 2;
            cell.c = cell.c == INF ? t : smin(cell.c, t, round);
        }
        return cell;
    }

    // the opening potential
    double air(double x, double y) const {
        const double rA = Dair(x, y) - rim, rC = hasCap ? Dcap(x, y) - capRim : INF, gr = G - y - base;
        const double r = jsMin(rA, rC);
        if (Dat(x, y) <= 0 || r < -round || gr < -round) {
            return jsMin(jsMin(r, gr), Dat(x, y) - 1);
        }
        const Cell k = cellAt(x, y);
        if (!k.owner || !k.owner->keep) {
            return jsMin(jsMin(r, gr), -1.0);
        }
        const double s = smin(smin(k.c == INF ? 1e3 : k.c, rA, round), gr, round);
        return rC < INF ? smin(s, rC, flare) : s;
    }
};

/// Builds the candidates of the part: positions, directions, shapes and decisions.
void buildCandidates(OchreField& F, const layout::Layout& L, const OchreOptions& ochre, double bx0,
                     double by0, double bx1, double by1) {
    const VisualParamsV2& look = ochre.look;
    const double a = F.cellSize, rh = F.rowH;
    // the lattice indices that cover the box and the margin the query windows reach
    const std::array<std::array<double, 2>, 4> corners{{{bx0, by0}, {bx1, by0}, {bx0, by1}, {bx1, by1}}};
    double u0 = INF, u1 = -INF, v0 = INF, v1 = -INF;
    for (const auto& c : corners) {
        const double wx = F.worldX(c[0]), wy = F.worldY(c[1]);
        const double u = (wx * F.cosG + wy * F.sinG) / OCHRE.latticeElong, v = -wx * F.sinG + wy * F.cosG;
        u0 = std::min(u0, u);
        u1 = std::max(u1, u);
        v0 = std::min(v0, v);
        v1 = std::max(v1, v);
    }
    constexpr int margin = 10;
    F.i0 = vis::latticeIndex(u0 / a) - margin;
    F.j0 = vis::latticeIndex(v0 / rh) - margin;
    F.ni = vis::latticeIndex(u1 / a) + margin - F.i0 + 2;
    F.nj = vis::latticeIndex(v1 / rh) + margin - F.j0 + 2;
    F.cands.assign(static_cast<std::size_t>(F.ni) * F.nj, Candidate{});
    const double density = clamp(look.holeDensity / OCHRE.densityOne, 0, OCHRE.densityMax);
    const double global = clamp(orElse(L.P.flowAngle, 0) * STEEPEN, -75, 75);
    const double step = F.g;
    const auto inBox = [&](double x, double y) {
        return x >= 0 && y >= F.y0 && x <= (F.nx - 1) * step && y <= F.y0 + (F.ny - 1) * step;
    };
    parallelRanges(F.nj, 4, [&](int begin, int end) {
        for (int jj = begin; jj < end; jj++) {
            for (int ii = 0; ii < F.ni; ii++) {
                Candidate& k = F.cands[static_cast<std::size_t>(jj) * F.ni + ii];
                k.i = F.i0 + ii;
                k.j = F.j0 + jj;
                const double odd = k.j & 1;
                const double u =
                    (k.i + odd * 0.5 + (vis::U(F.seed, k.i, k.j, 36) - 0.5) * 2 * OCHRE.jitter) * a;
                const double v = k.j * rh + (vis::U(F.seed, k.i, k.j, 37) - 0.5) * 2 * OCHRE.jitter * a;
                const double wx = u * OCHRE.latticeElong * F.cosG - v * F.sinG;
                const double wy = u * OCHRE.latticeElong * F.sinG + v * F.cosG;
                // back to the units of the piece
                k.x = wx - (F.worldX(0));
                k.y = wy - (F.worldY(0));
                const double xm = F.frame.xM(k.x), ym = F.frame.yM(k.y);
                double theta = global + look.angleDeg * (2 * vis::N(F.seed, xm / 18, ym / 18, 33) - 1) +
                               OCHRE.fastDegrees * (2 * vis::N(F.seed, xm / 4, ym / 4, 34) - 1);
                theta *= jsm::PI / 180;
                double dx = jsm::cos(theta), dy = jsm::sin(theta);
                const bool inside = inBox(k.x, k.y);
                if (inside) {
                    // towards the tangent of the nearest open air
                    const double h = step;
                    const double gx = (F.Dair(k.x + h, k.y) - F.Dair(k.x - h, k.y)) / (2 * h);
                    const double gy = (F.Dair(k.x, k.y + h) - F.Dair(k.x, k.y - h)) / (2 * h);
                    const double gl = jsm::hypot(gx, gy);
                    if (gl > 1e-6) {
                        double tx = -gy / gl, ty = gx / gl;
                        if (tx * dx + ty * dy < 0) {
                            tx = -tx;
                            ty = -ty;
                        }
                        const double distM = F.Dair(k.x, k.y) / vis::unitsPerMetre;
                        const double w =
                            OCHRE.arch * (1 - smoothstep(OCHRE.archBand[0], OCHRE.archBand[1], distM));
                        const double mx = dx * (1 - w) + tx * w, my = dy * (1 - w) + ty * w;
                        const double ml = jsm::hypot(mx, my);
                        if (ml > 1e-9) {
                            dx = mx / ml;
                            dy = my / ml;
                        }
                    }
                }
                k.dx = dx;
                k.dy = dy;
                const double e = vis::N(F.seed, xm / 6, ym / 6, 35);
                k.elong = OCHRE.elong[0] + (OCHRE.elong[1] - OCHRE.elong[0]) * e;
                // the decision: one number per candidate against one probability
                double bed = 0.5, share = 1;
                if (inside) {
                    if (ochre.bedding && layout::regionAt(L, k.x, k.y) == layout::Region::Front) {
                        bed = ochre.bedding->at(k.x, k.y).bedHardness;
                    }
                    const int owner = layout::ownerAt(L, k.x, k.y);
                    if (owner >= 0 && L.surfs[static_cast<std::size_t>(owner)].own.holes) {
                        share = clamp(*L.surfs[static_cast<std::size_t>(owner)].own.holes, 0, 1);
                    }
                }
                const double C = vis::compactnessAt(look, F.seed, xm, ym, bed).C;
                const double open = 1 - smoothstep(OCHRE.openFrom, OCHRE.openTo, C);
                const double p =
                    clamp(ochre.gain * density * (OCHRE.openFloor + OCHRE.openSlope * open), 0, 1);
                k.keep = share > 0 && vis::random01(F.seed, k.i, k.j, 21) < p * share;
            }
        }
    });
}

/// The cavity class of the blind draw.
const CavityClassTable& classOf(double v) {
    for (const CavityClassTable& c : CAVITY_CLASSES) {
        if (v < c.upTo) {
            return c;
        }
    }
    return CAVITY_CLASSES.back();
}
} // namespace

Frame voronoiOchre(const layout::Layout& L, const FrameOptions& o, const OchreOptions& ochre) {
    const Frame none;
    if (!validGrid(o)) {
        return none;
    }
    const std::span<const std::uint8_t> mask = o.mask;
    const int nx = o.nx, ny = o.ny;
    const double g = o.g, y0 = o.y0, G = L.G;
    const auto field = std::make_shared<OchreField>();
    OchreField& F = *field;
    F.G = G;
    F.rim = OCHRE.rim;
    F.capRim = OCHRE.capRim;
    F.base = OCHRE.base;
    F.round = OCHRE.round;
    F.flare = OCHRE.flare;
    F.wR = OCHRE.width;
    F.seed = ochre.seed;
    F.frame = ochre.frame;
    F.warp = ochre.look.warpM * vis::unitsPerMetre;
    F.cellSize = OCHRE.cell * orElse(o.scale, 1);
    F.rowH = F.cellSize * 0.866;
    const double global = clamp(orElse(L.P.flowAngle, 0) * STEEPEN, -75, 75) * jsm::PI / 180;
    F.cosG = jsm::cos(global);
    F.sinG = jsm::sin(global);
    F.measure(o);
    const std::vector<float>& D = F.D;
    // the thick body: where an opening can be (bounding box of the candidate nodes)
    const double need = F.rim + 6;
    double bx0 = INF, by0 = INF, bx1 = -INF, by1 = -INF;
    int cand = 0;
    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            if (D[static_cast<std::size_t>(j) * nx + i] >= need) {
                cand++;
                const double x = i * g, y = y0 + j * g;
                bx0 = std::min(bx0, x);
                bx1 = std::max(bx1, x);
                by0 = std::min(by0, y);
                by1 = std::max(by1, y);
            }
        }
    }
    if (!cand) {
        return none;
    }
    buildCandidates(F, L, ochre, bx0, by0, bx1, by1);

    // openings: on a grid of 2 x the body grid, only around the thick body; connected parts of at least
    // minArea
    const double q = 2 * g;
    const int mx = static_cast<int>(std::ceil((nx - 1) / 2.0)) + 1,
              my = static_cast<int>(std::ceil((ny - 1) / 2.0)) + 1;
    std::vector<std::uint8_t> m(static_cast<std::size_t>(mx) * my);
    const int jy0 = static_cast<int>(std::max(1.0, std::floor((by0 - y0) / q) - 1));
    const int jy1 = static_cast<int>(std::min(my - 2.0, std::ceil((by1 - y0) / q) + 1));
    const int ix0 = static_cast<int>(std::max(1.0, std::floor(bx0 / q) - 1));
    const int ix1 = static_cast<int>(std::min(mx - 2.0, std::ceil(bx1 / q) + 1));
    const auto bodyNode = [nx, ny](int i, int j) {
        return static_cast<std::size_t>(std::min(ny - 1, 2 * j)) * nx + std::min(nx - 1, 2 * i);
    };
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
    // A grid coarser than a full build's (a preview) measures an opening less exactly: counted in nodes of
    // q x q a small opening comes out up to twice its size, and its depth comes out deeper from the coarser
    // distances. Such a grid keeps an opening only with a margin - its boundary nodes counted at half their
    // area beyond what a full build's node covers, its depth `coarseInner` per unit of extra grid deeper - so
    // that it shows the openings the full build has and not those the full build closes as too small. At
    // the full build's grid both margins are 0.
    const double coarse = std::max(0.0, g - OCHRE.fullGrid), fullQ = 2 * OCHRE.fullGrid;
    const double boundaryShare = coarse > 0 ? (q * q - fullQ * fullQ) / 2 : 0;
    const double minInner = OCHRE.minInner + OCHRE.coarseInner * coarse;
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
        // the deepest node: how far from the edge the opening gets, where its ceiling is measured; and the
        // nodes on its boundary (a neighbour outside it)
        double inner = 0, best = -INF, band = 0;
        int kb = comp[0], boundary = 0;
        for (const int k : comp) {
            const double a = airM[static_cast<std::size_t>(k)];
            inner = jsMax(inner, a);
            if (a > best) {
                best = a;
                kb = k;
            }
            band = jsMax(band, D[bodyNode(k % mx, k / mx)]);
            const int i = k % mx, j = k / mx;
            const bool edge = i == 0 || j == 0 || i == mx - 1 || j == my - 1 ||
                              !m[static_cast<std::size_t>(k - 1)] || !m[static_cast<std::size_t>(k + 1)] ||
                              !m[static_cast<std::size_t>(k - mx)] || !m[static_cast<std::size_t>(k + mx)];
            boundary += edge ? 1 : 0;
        }
        const double area = static_cast<double>(comp.size()) * q * q - boundary * boundaryShare;
        // minThick: a gallery ceiling thinner than that keeps no opening (see struts)
        double thick = INF;
        {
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
        const bool bandFails = truthy(o.minBand) && band < OCHRE.ribBand;
        if (area < OCHRE.minArea || inner < minInner || bandFails || thick < OCHRE.minThick) {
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
    const std::shared_ptr<const OchreField> shared = field;
    const Rings rings = trace::gridContours(
        0, y0, mx, my, q, m, [&F](double x, double y) { return F.air(x, y) > 0; }, stepsOf(o),
        orElse(o.eps, 0.5));

    // the openings with their cell and centroid; the order is that of the centroids in the level's metres
    struct Found {
        Ring ring;
        const Candidate* owner{};
        double xm{}, ym{};
    };
    std::vector<Found> found;
    for (const Ring& r0 : rings) {
        const double A = core::ringArea(r0);
        if (A <= OCHRE.minArea * 0.5) {
            continue;
        }
        Ring r = ovalRing(r0, OCHRE.oval);
        double cx = 0, cy = 0;
        for (std::size_t i = 0, n = r.size(); i < n; i += 2) {
            const std::size_t j = (i + 2) % n;
            const double w = r[i] * r[j + 1] - r[j] * r[i + 1];
            cx += (r[i] + r[j]) * w;
            cy += (r[i + 1] + r[j + 1]) * w;
        }
        cx /= 6 * A;
        cy /= 6 * A;
        const Cell k = F.cellAt(cx, cy);
        if (!k.owner) {
            continue;
        }
        found.push_back({std::move(r), k.owner, ochre.frame.xM(cx), ochre.frame.yM(cy)});
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const Found& a, const Found& b) { return a.xm != b.xm ? a.xm < b.xm : a.ym < b.ym; });
    Frame frame;
    for (std::size_t n = 0; n < found.size(); n++) {
        const Candidate& c = *found[n].owner;
        // the ring's index among the rings of its cell
        std::uint32_t ring = 0;
        for (std::size_t p = 0; p < n; p++) {
            ring += found[p].owner == found[n].owner ? 1 : 0;
        }
        const std::uint32_t off = 64 * ring;
        const double through = vis::random01(F.seed, c.i, c.j, 22 + off);
        Hole hole;
        hole.kind = HoleKind::Hole;
        Cavity cav{CavityKind::Through, c.i, c.j, ring};
        if (through < ochre.look.throughRatio) {
            hole.through = true;
        } else {
            const CavityClassTable& cls = classOf(vis::random01(F.seed, c.i, c.j, 23 + off));
            const double draw = vis::random01(F.seed, c.i, c.j, 24 + off);
            hole.through = false;
            hole.depth = r2(std::min(cls.lo + (cls.hi - cls.lo) * draw, std::max(0.0, ochre.partDepth - 1)));
            cav.kind = cls.kind;
        }
        hole.cavity = cav;
        hole.ring = holeRing(found[n].ring);
        frame.holes.push_back(std::move(hole));
    }
    frame.count = static_cast<int>(frame.holes.size());
    frame.potential = [shared](double x, double y) { return shared->air(x, y); };
    return frame;
}
} // namespace prkos::terrain::ribs
