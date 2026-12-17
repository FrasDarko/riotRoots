// Port of src/strata.js (Rock.strata). Keep the order of floating-point operations: see DETERMINISM.md.
#include "prkos/procgen/terrain/strata.hpp"

#include "prkos/procgen/terrain/trace.hpp"

#include <cmath>
#include <unordered_map>

namespace prkos::terrain::strata {
namespace {
double h01(jsm::Int32 a, jsm::Int32 b, jsm::Int32 s) {
    return (core::ihash(a, b, s) & 0xffff) / 65535.0;
}
/// World units^2: smaller pieces of a hard bed are dropped.
constexpr double MIN_AREA = 40;
} // namespace

Model::Model(const layout::Layout& layout, const Options& opts)
    : L(&layout), P(opts), seed(layout.seed),
      // laminae rise to the right for a negative flow angle (`(flowAngle || 0) <= 0`: NaN counts as 0)
      sgn(std::isnan(layout.P.flowAngle) || layout.P.flowAngle <= 0 ? 1 : -1),
      cot(1 / jsm::tan(opts.dip * jsm::PI / 180)) {}

std::optional<Sample> Model::sample(double x, double /*y*/, double depth, double band0, double bdepth) const {
    if (!(depth >= band0)) {
        return std::nullopt;
    }
    const auto st = layout::setAt(*L, x, bdepth);
    if (!st) {
        return std::nullopt;
    }
    const int j = st->j;
    const double v = st->v, H = st->H, shelfV = st->shelfV;
    if (v < shelfV) {
        const double pr = P.shelfProtrude[0] + (P.shelfProtrude[1] - P.shelfProtrude[0]) * h01(j, 5, seed);
        return Sample{j, Kind::Shelf, -1, true, pr};
    }
    const double A = H * cot;
    double t = (x - sgn * A * (1 - std::sqrt(v))) / (2 * P.spacing); // in bed pairs
    t += P.warp * core::perlin(x / 110 + j * 7.1, v * 1.3 + j, seed + 409);
    const double b = std::floor(t), f = t - b;
    // a rib: centred in its bed pair, it narrows into the shelf above and swells / pinches along its length
    const double taper = 0.25 + 0.75 * std::min(1.0, (v - shelfV) / 0.35);
    const double width = P.ribWidth * (0.75 + 0.5 * h01(b, j * 31 + 3, seed)) * taper *
                         (1 + 0.3 * core::perlin(v * 3.1 + b * 1.37, j + 0.5, seed + 419));
    const bool hard = std::abs(f - 0.5) < width / 2 && h01(b, j * 31 + 7, seed) < P.hardShare;
    const double pr = hard ? P.protrude[0] + (P.protrude[1] - P.protrude[0]) * h01(b, j * 31 + 11, seed) : 0;
    return Sample{j, Kind::Foreset, b, hard, pr};
}

// the rings of a bed without holes whose outline was dropped (even-odd, such a hole would be filled:
// a floating sliver)
Rings nestedOnly(const Rings& rings) {
    std::vector<Rings> outer; // every outline as a ring set of its own, for pointInRings
    std::vector<bool> isOuter(rings.size());
    for (std::size_t i = 0; i < rings.size(); i++) {
        isOuter[i] = core::ringArea(rings[i]) > 0;
        if (isOuter[i]) {
            outer.push_back({rings[i]});
        }
    }
    Rings kept;
    for (std::size_t i = 0; i < rings.size(); i++) {
        const Ring& r = rings[i];
        bool keep = isOuter[i];
        for (std::size_t o = 0; !keep && o < outer.size(); o++) {
            keep = core::pointInRings(outer[o], r[0], r[1]);
        }
        if (keep) {
            kept.push_back(r);
        }
    }
    return kept;
}

// hard beds of the body as polygons (one entry per bed, its rings even-odd: outline + holes)
std::vector<Bed> beds(const layout::Layout& L, const Model& M, const BedsOptions& opts) {
    const double band = opts.band;
    const double grid = opts.grid == 0 || std::isnan(opts.grid) ? 2.5 : opts.grid;
    const int steps = opts.steps ? opts.steps : 4;
    const double eps = opts.eps == 0 || std::isnan(opts.eps) ? 0.5 : opts.eps;

    // body holes, bucketed by x
    struct HoleEntry {
        Rings r; // the one ring, as a ring set for pointInRings
        std::array<double, 4> b;
    };
    std::vector<HoleEntry> holes;
    holes.reserve(opts.holes.size());
    for (const Ring& r : opts.holes) {
        holes.push_back({{r}, core::ringBBox(r)});
    }
    constexpr double BK = 64;
    std::unordered_map<long long, std::vector<std::size_t>> buckets; // looked up only, never iterated
    for (std::size_t i = 0; i < holes.size(); i++) {
        for (double k = std::floor(holes[i].b[0] / BK); k <= std::floor(holes[i].b[2] / BK); k++) {
            buckets[static_cast<long long>(k)].push_back(i);
        }
    }
    const auto inHole = [&](double x, double y) {
        const double key = std::floor(x / BK);
        if (!(std::abs(key) < 9e18)) {
            return false;
        }
        const auto l = buckets.find(static_cast<long long>(key));
        if (l != buckets.end()) {
            for (const std::size_t i : l->second) {
                const HoleEntry& h = holes[i];
                if (x >= h.b[0] && x <= h.b[2] && y >= h.b[1] && y <= h.b[3] &&
                    core::pointInRings(h.r, x, y)) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto at = [&](double x, double y) -> std::optional<Sample> {
        double bd = std::numeric_limits<double>::quiet_NaN();
        const double d = layout::depthAt(L, x, y, &bd);
        return d >= band && !inHole(x, y) ? M.sample(x, y, d, band, bd) : std::nullopt;
    };

    // dense node mask per column (the layout evaluates a column at once)
    const double x0 = std::floor((L.x0 - 4) / grid) * grid, x1 = L.x1 + 4;
    const double y0 = std::floor((L.minTop - 4) / grid) * grid, y1 = L.G;
    const double nxD = std::ceil((x1 - x0) / grid) + 1, nyD = std::ceil((y1 - y0) / grid) + 1;
    if (!(nxD >= 1 && nyD >= 1 && nxD < 1e8 && nyD < 1e8)) {
        return {}; // a layout without surfaces has no extent (the reference fails on its array sizes)
    }
    const int nx = static_cast<int>(nxD), ny = static_cast<int>(nyD);
    const std::size_t count = static_cast<std::size_t>(nx) * ny;
    std::vector<double> ys(ny), depths(ny), bdepths(ny);
    std::vector<layout::Region> codes(ny);
    for (int j = 0; j < ny; j++) {
        ys[j] = y0 + j * grid;
    }
    std::vector<std::uint8_t> mask(count, 0), kindOf(count, 0); // kindOf: the kind of the hard bed at a node
    for (int i = 0; i < nx; i++) {
        const double x = x0 + i * grid;
        layout::regionColumn(L, x, ys, codes, depths, bdepths);
        for (int j = 0; j < ny; j++) {
            const double d = depths[j];
            if (!(d >= band) || inHole(x, ys[j])) {
                continue;
            }
            const auto s = M.sample(x, ys[j], d, band, bdepths[j]);
            if (s && s->hard) {
                const std::size_t k = static_cast<std::size_t>(j) * nx + i;
                mask[k] = 1;
                kindOf[k] = static_cast<std::uint8_t>(s->kind);
            }
        }
    }

    // one tracing pass per kind of neighbourhood is not possible (adjacent hard beds would merge): beds
    // are separated by soft beds by construction, shelves touch foresets -> trace shelves and foresets apart
    std::vector<Bed> out; // the Map of the reference: one entry per bed, in the order of insertion
    for (const Kind kind : {Kind::Shelf, Kind::Foreset}) {
        std::vector<std::uint8_t> m(count);
        for (std::size_t k = 0; k < count; k++) {
            m[k] = mask[k] && kindOf[k] == static_cast<std::uint8_t>(kind) ? 1 : 0;
        }
        const auto inside = [&](double x, double y) {
            const auto s = at(x, y);
            return s && s->hard && s->kind == kind;
        };
        const Rings rings = trace::gridContours(x0, y0, nx, ny, grid, m, inside, steps, eps);
        for (const Ring& r : rings) {
            const double a = core::ringArea(r);
            if (a > 0 && a < MIN_AREA) {
                continue; // a fragment (e.g. the tip of a bed clipped by the talus): it would float
            }
            // the bed of a ring: a point just inside its first usable edge (solid on the right)
            std::optional<Sample> s;
            for (std::size_t e = 0; e < r.size() && !s; e += 2) {
                const std::size_t f = (e + 2) % r.size();
                const double dx = r[f] - r[e], dy = r[f + 1] - r[e + 1], len = jsm::hypot(dx, dy);
                if (len < 0.5) {
                    continue;
                }
                const double px = (r[e] + r[f]) / 2 - dy / len * 0.6,
                             py = (r[e + 1] + r[f + 1]) / 2 + dx / len * 0.6;
                const auto c = at(px, py);
                if (c && c->hard && c->kind == kind) {
                    s = c;
                }
            }
            if (!s) {
                continue;
            }
            Bed* g = nullptr;
            for (Bed& candidate : out) {
                if (candidate.kind == s->kind && candidate.set == s->set && candidate.bed == s->bed) {
                    g = &candidate;
                    break;
                }
            }
            if (!g) {
                out.push_back({s->kind, s->set, s->bed, s->protrude, {}});
                g = &out.back();
            }
            g->rings.push_back(r);
        }
    }
    std::vector<Bed> res;
    for (Bed& g : out) {
        g.rings = nestedOnly(g.rings);
        if (!g.rings.empty()) {
            res.push_back(std::move(g));
        }
    }
    return res;
}
} // namespace prkos::terrain::strata
