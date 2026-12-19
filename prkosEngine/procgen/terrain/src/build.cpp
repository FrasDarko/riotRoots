// Port of Rock.terrain.build and walkLines (src/terrain.js). Keep the order of floating-point
// operations and of the random draws: see DETERMINISM.md.
//
// Left out on purpose: the legacy sections `layers` and `sprites` of the reference (back / front
// outlines with their contact strings, sprite instances). They draw from no random stream and feed
// nothing else, so the rest of the description is unaffected.
#include "prkos/procgen/terrain/build.hpp"

#include "prkos/procgen/terrain/ribs.hpp"
#include "prkos/procgen/terrain/trace.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <utility>

namespace prkos::terrain {
namespace {
using layout::Region;

/// `a || b` of the reference for an option: zero and NaN select the default.
double orDefault(double value, double fallback) {
    return value == 0 || std::isnan(value) ? fallback : value;
}
/// `clampI(v, a, b)` of the reference on a value that is then used as an index.
int clampIndex(double v, int a, int b) {
    return v < a ? a : v > b ? b : static_cast<int>(v);
}
/// `Math.min` of the reference where an operand can be NaN: the result is then NaN, too.
double jsMin(double a, double b) {
    return std::isnan(a) || std::isnan(b) ? std::numeric_limits<double>::quiet_NaN() : std::min(a, b);
}
/// The outline a hole shows on the front face: the outermost rim step, or the ring itself.
const Ring& outline(const Hole& h) {
    return h.rim && !h.rim->empty() ? h.rim->front().ring : h.ring;
}
} // namespace

// ---------------------------------------------------------------- walkable lines (vector)
// Up-facing edges of the collision outline with enough free space above them. Short risers
// (stair steps up to maxStep) between walkable pieces are bridged, so a staircase is one line.
std::vector<Polyline> walkLines(const Rings& rings, const std::function<bool(double, double)>& solid,
                                double headroom, double maxStep) {
    std::vector<Polyline> lines;
    for (const Ring& r : rings) {
        std::vector<double> P; // subdivide into pieces of at most 8 units
        const std::size_t n = r.size() / 2;
        for (std::size_t i = 0; i < n; i++) {
            const std::size_t j = (i + 1) % n;
            const double x0 = r[2 * i], y0 = r[2 * i + 1], x1 = r[2 * j], y1 = r[2 * j + 1];
            const double k = std::max(1.0, std::ceil(jsm::hypot(x1 - x0, y1 - y0) / 8));
            for (double t = 0; t < k; t++) {
                P.push_back(x0 + (x1 - x0) * t / k);
                P.push_back(y0 + (y1 - y0) * t / k);
            }
        }
        const std::size_t m = P.size() / 2;
        std::vector<std::uint8_t> ok(m, 0);
        for (std::size_t i = 0; i < m; i++) {
            const std::size_t j = (i + 1) % m;
            const double x0 = P[2 * i], y0 = P[2 * i + 1], dx = P[2 * j] - x0, dy = P[2 * j + 1] - y0;
            const double len = jsm::hypot(dx, dy);
            if (len < 1e-6 || dx / len < 0.34) {
                continue; // top edges run left -> right (solid on the right)
            }
            const double mx = x0 + dx / 2, my = y0 + dy / 2;
            bool free = true;
            for (double h = 3; h <= headroom && free; h += 4) {
                if (solid(mx, my - h)) {
                    free = false;
                }
            }
            ok[i] = free ? 1 : 0;
        }
        const auto firstGap =
            std::find(ok.begin(), ok.end(), 0); // bridge short risers between walkable pieces
        if (firstGap == ok.end()) {
            continue;
        }
        const std::size_t start = static_cast<std::size_t>(firstGap - ok.begin());
        for (std::size_t s = 0; s < m;) {
            const std::size_t i = (start + s) % m;
            if (ok[i]) {
                s++;
                continue;
            }
            std::size_t e = s;
            double rise = 0, len = 0;
            while (e < m && !ok[(start + e) % m]) {
                const std::size_t k = (start + e) % m, k2 = (k + 1) % m;
                rise += std::abs(P[2 * k2 + 1] - P[2 * k + 1]);
                len += jsm::hypot(P[2 * k2] - P[2 * k], P[2 * k2 + 1] - P[2 * k + 1]);
                e++;
            }
            const bool before = ok[(start + s - 1 + m) % m] != 0, after = ok[(start + e) % m] != 0;
            if (before && after && e - s < m && rise <= maxStep && len <= maxStep * 1.6) {
                for (std::size_t t = s; t < e; t++) {
                    ok[(start + t) % m] = 2;
                }
            }
            s = e;
        }
        Polyline cur; // collect runs
        for (std::size_t s = 0; s <= m; s++) {
            const std::size_t i = (start + s) % m;
            if (s < m && ok[i]) {
                if (cur.empty()) {
                    cur = {core::r2(P[2 * i]), core::r2(P[2 * i + 1])};
                }
                const std::size_t j = (i + 1) % m;
                cur.push_back(core::r2(P[2 * j]));
                cur.push_back(core::r2(P[2 * j + 1]));
            } else if (!cur.empty()) {
                if (cur.size() >= 6) {
                    lines.push_back(std::move(cur));
                }
                cur.clear();
            }
        }
    }
    return lines;
}

bool visualV2Active(const layout::Params& params, const VisualParamsV2& visual) {
    // the rib style as build reads it: only with rib gaps, rounded, between 0 and 2
    const bool ribGaps = params.ribGaps >= 0.5;
    const double ribStyle = ribGaps ? jsm::round(core::clamp(params.ribStyle, 0, 2)) : 0;
    return visual.visualVersion == ochreVisualVersion && ribGaps && ribStyle == 2;
}

BuildOptions previewOptions() {
    BuildOptions o;
    o.grid = 6;
    o.coarse = 12;
    o.refine = 3;
    o.eps = 0.8;
    o.walk = false;
    return o;
}

// ---------------------------------------------------------------- building the terrain description
Description build(const layout::Layout& L, const BuildOptions& opts, BuildStats* stats) {
    const int steps = opts.refine;
    const double eps = opts.eps, band = opts.capBand, dTop = opts.dTop;
    const double W = L.W, H = L.H, G = L.G;
    const trace::Field F = trace::sampleField(
        L, {.grid = orDefault(opts.grid, 2), .coarse = orDefault(opts.coarse, 6), .capBand = band});
    const std::vector<std::uint8_t>& val = F.val;
    const int nx = F.nx, q = F.q;
    const double g = F.g;
    const std::size_t count = val.size();
    const auto code = [&](std::size_t k) { return static_cast<Region>(val[k] & trace::CODE_MASK); };
    const auto inWorld = [&](double x, double y) { return x >= 0 && x <= W && y >= 0 && y <= H; };
    // the OchreV1 look (visual.hpp): its noise seed and the persistent identity of every surface, in the
    // order of L.surfs (a curve dropped as too short leaves a gap in the input)
    const bool ochreLook = visualV2Active(L.P, opts.visual);
    const std::uint32_t noiseSeed = visual::noiseSeed(jsm::toUint32(L.seed));
    std::vector<std::uint64_t> surfaceIds;
    for (const layout::Surface& S : L.surfs) {
        const std::size_t in = static_cast<std::size_t>(S.inputIndex);
        surfaceIds.push_back(in < opts.surfaceIds.size() ? opts.surfaceIds[in] : 0);
    }
    const visual::Bedding bedding =
        ochreLook ? visual::Bedding(L.curves, surfaceIds, noiseSeed) : visual::Bedding();
    const visual::WorldFrame frame{opts.worldOriginM[0], opts.worldOriginM[1]};

    // recessed layers are dilated 2 nodes under the front rock -> no gap along the shared edge
    const auto dilate = [&](const std::function<bool(Region)>& isBack) {
        std::vector<std::uint8_t> m(count);
        for (std::size_t k = 0; k < count; k++) {
            m[k] = isBack(code(k)) ? 1 : 0;
        }
        for (int J = 0; J < F.nCy; J++) {
            for (int I = 0; I < F.nCx; I++) {
                if (!F.act[static_cast<std::size_t>(J) * F.nCx + I]) {
                    continue;
                }
                for (int j = J * q; j <= J * q + q; j++) {
                    for (int i = I * q; i <= I * q + q; i++) {
                        const std::size_t k = static_cast<std::size_t>(j) * nx + i;
                        if (m[k] || code(k) != Region::Front) {
                            continue;
                        }
                        bool near = false;
                        for (int dj = -2; dj <= 2 && !near; dj++) {
                            for (int di = -2; di <= 2; di++) {
                                if (std::abs(di) + std::abs(dj) > 2) {
                                    continue;
                                }
                                const int a = i + di, b = j + dj;
                                if (a >= 0 && b >= 0 && a < nx && b < F.ny &&
                                    isBack(code(static_cast<std::size_t>(b) * nx + a))) {
                                    near = true;
                                    break;
                                }
                            }
                        }
                        if (near) {
                            m[k] = 2;
                        }
                    }
                }
            }
        }
        return m;
    };
    const auto node = [&](double x, double y) {
        return static_cast<std::size_t>(clampIndex(jsm::round((y - F.y0) / g), 0, F.ny - 1)) * nx +
               clampIndex(jsm::round(x / g), 0, nx - 1);
    };
    const std::vector<std::uint8_t> recess = dilate([](Region c) { return c == Region::Back; });
    const auto fRecess = [&](double x, double y) {
        if (!inWorld(x, y)) {
            return false;
        }
        const Region c = layout::regionAt(L, x, y);
        return c == Region::Back || (c == Region::Front && recess[node(x, y)] == 2);
    };
    const auto fBody = [&](double x, double y) { return inWorld(x, y) && layout::depthAt(L, x, y) >= band; };
    const auto fColl = [&](double x, double y) {
        if (!inWorld(x, y)) {
            return false;
        }
        if (y > G) {
            return true;
        }
        const Region c = layout::regionAt(L, x, y);
        return c == Region::Front || c == Region::Block;
    };
    // morphological opening of a node mask: a node stays solid only if it belongs to a solid 2 x 2 block.
    // Removes specks and fins one node wide (sub-grid remains where outlines of the layout graze each
    // other, e.g. a sliver between an arch and an undercut). Rendered, such a fin is a prism a node wide
    // and a full body deep - its top face projects upwards as a thin needle; in the collision it is a
    // floating chip.
    const auto opened = [&](const std::function<bool(std::size_t)>& mask) {
        const int ny = F.ny;
        std::vector<std::uint8_t> m(count), o(count, 0);
        for (std::size_t k = 0; k < count; k++) {
            m[k] = mask(k) ? 1 : 0;
        }
        for (int j = 0; j < ny - 1; j++) {
            for (int i = 0; i < nx - 1; i++) {
                const std::size_t k = static_cast<std::size_t>(j) * nx + i;
                if (m[k] && m[k + 1] && m[k + nx] && m[k + nx + 1]) {
                    o[k] = o[k + 1] = o[k + nx] = o[k + nx + 1] = 1;
                }
            }
        }
        return o;
    };
    const std::vector<std::uint8_t> bodyMask =
        opened([&](std::size_t k) { return code(k) == Region::Front && !(val[k] & trace::CAP); });
    Rings bodyRings =
        trace::contours(F, [&](std::size_t k) { return static_cast<int>(bodyMask[k]); }, fBody, steps, eps);
    Rings recessRings =
        trace::contours(F, [&](std::size_t k) { return recess[k] ? 1 : 0; }, fRecess, steps, eps);
    const std::vector<std::uint8_t> collMask = opened([&](std::size_t k) {
        const int v = val[k];
        if (v == trace::OUT) {
            return false;
        }
        const Region c = static_cast<Region>(v & trace::CODE_MASK);
        return c == Region::Front || c == Region::Block || (v & trace::BELOW) != 0;
    });
    Rings collRings =
        trace::contours(F, [&](std::size_t k) { return static_cast<int>(collMask[k]); }, fColl, steps, eps);
    // crumbs: small outer rings that do not reach the ground are cut-off chips (sub-grid remains of the
    // erosion) - floating islands; upper levels are large and stay (their back walls hold them). Small
    // holes are closed air pockets nobody can enter (e.g. the foot of a small leg opening closed off by
    // a talus block) - filled: no walk line inside them
    constexpr double CRUMB = 600;                 // world units^2
    std::erase_if(collRings, [&](const Ring& r) { // collision only: small body parts can hang from plates
        const double a = core::ringArea(r);
        if (a <= -CRUMB || a >= CRUMB) {
            return false; // large holes (negative) and large rings stay
        }
        if (a <= 0) {
            return true; // a small closed pocket
        }
        return !(core::ringBBox(r)[3] >= G - 1); // not touching the ground line
    });

    // ---- openings of the body and of the recess
    // tafoni of the layout cut out of the body as stepped funnels (see ribs::plan / ribs::funnel): the
    // layout's ellipse is the outer outline, the window is smaller by the terraces and raised by half
    // the first step's sweep (so that the outline, stretched along the sweep, stays inside the
    // ellipse). Only where the whole outline lies in the body; a funnel that does not fit is tried as a
    // blind one (at most 30 deep, then 18 deep, with wide terraces: a stepped dish), then dropped.
    // Blind ones are cut 18..42 deep, through ones go through the whole body.
    const std::array<double, 2> sweep{-opts.projection.px, opts.projection.py};
    // STRUTS (see ribs::struts): the thick body becomes a frame of struts with large openings between
    // them; the layout's tafoni and the lattice keep `STRUT_KEEP` away from the openings
    // RIB GAPS (layout param ribGaps, default 1): ALL holes of the body and of the recess are the gaps
    // between the struts of such a frame - cells of varying size (holeSize scales them, holeDensity =
    // share of small cells), a throughRatio share through, the others blind slots; no round tafoni and
    // no lattice. ribGaps = 0: the frame with round tafoni and the lattice in its solid patches (the
    // earlier look)
    // CLEAN RIBS (layout param ribStyle, with rib gaps): 1 = the frame is ribs::ribFrame - parallel
    // straight ribs in a frame of cap and rim, the back wall a colonnade of pillars; 2 (the default):
    // ribs that follow a Voronoi pattern (ribs::voronoi; the back wall the colonnade with the pillars
    // spaced irregularly - straight Voronoi pillars left only a few ovals in the low back walls);
    // 0: the warped Voronoi strut net
    const layout::Params& PL = L.P;
    const bool ribGaps = PL.ribGaps >= 0.5;
    // rib style (with rib gaps): 0 = the strut net, 1 = parallel ribs, 2 = Voronoi ribs
    const double ribStyle = ribGaps ? jsm::round(core::clamp(PL.ribStyle, 0, 2)) : 0;
    ribs::FrameOptions gapOpts; // stays empty without rib gaps
    if (ribGaps) {
        gapOpts.solid = ribs::STRUTS.ribSolid;
        gapOpts.small = PL.holeDensity;
        gapOpts.density = PL.holeDensity;
        gapOpts.through = PL.throughRatio;
        gapOpts.scale = orDefault(PL.holeSize, 1.4) / 1.4;
        gapOpts.minInner = ribs::STRUTS.ribInner;
        gapOpts.minBand = ribs::STRUTS.ribBand;
    }
    const double gapScale = orDefault(gapOpts.scale.value_or(0), 1); // `gapOpts.scale || 1`
    std::vector<std::uint8_t> capMask(count);
    for (std::size_t k = 0; k < count; k++) {
        capMask[k] = code(k) == Region::Front && (val[k] & trace::CAP) ? 1 : 0;
    }
    std::optional<ribs::Frame> ST;
    if (opts.struts) {
        ribs::FrameOptions o = gapOpts;
        o.mask = bodyMask;
        o.cap = capMask;
        o.nx = nx;
        o.ny = F.ny;
        o.g = g;
        o.y0 = F.y0;
        if (ochreLook) {
            ribs::OchreOptions ochre;
            ochre.look = opts.visual.forBuild();
            ochre.seed = noiseSeed;
            ochre.frame = frame;
            ochre.bedding = &bedding;
            ochre.partDepth = BODY.depth;
            ST = ribs::voronoiOchre(L, o, ochre);
        } else {
            ST = ribStyle == 1   ? ribs::ribFrame(L, o)
                 : ribStyle == 2 ? ribs::voronoi(L, o)
                                 : ribs::struts(L, o);
        }
    }
    const bool framed = ST && ST->count; // the frame has openings
    constexpr double STRUT_KEEP = 6;
    const auto avoid = [&](double x, double y) { return ST->air(x, y) > -STRUT_KEEP; }; // only when framed
    std::vector<Hole> holes = ST ? ST->holes : std::vector<Hole>{};
    std::vector<ribs::SweptEllipse> outers;
    core::Mulberry32 trnd(jsm::toUint32(L.seed * 2246822519.0) ^ 0x5eed1u);
    if (!ribGaps) {
        for (const layout::Void& e : L.voids) {
            if (e.kind != layout::VoidKind::Hole) {
                continue;
            }
            const double rx = e.rx * (1 + e.amp * 0.5), ry = e.ry * (1 + e.amp * 0.5);
            const bool through0 =
                e.through || std::min(rx, ry) > 22; // large tafoni go through (as in the reference)
            const double blind = core::r2(18 + 24 * std::max(0.0, std::min(1.0, (e.s - 0.5) / 0.25)));
            const double d0 = through0 ? BODY.depth : blind;
            const int terraces = ribs::rimSteps(std::min(rx, ry) * 0.6, trnd);
            const std::pair<bool, double> attempts[3] = {
                {through0, d0}, {false, std::min(blind, 30.0)}, {false, 18}};
            for (const auto& [through, depth] : attempts) {
                // blind: one more terrace, wide ones (a stepped dish down to a small floor)
                // the window: the layout's ellipse less the terraces, raised so that the outline
                // (stretched along the sweep by the first terrace) stays inside the layout's ellipse
                // (through: a compact rim, see ribs::throughPlan)
                const ribs::Plan P =
                    through ? ribs::throughPlan(std::min(rx, ry) * 0.6, depth, trnd)
                            : ribs::plan(std::min(rx, ry), depth, std::min(3, terraces + 1), trnd, 2.2);
                double wsum = 0;
                for (const double w : P.widths) {
                    wsum += w;
                }
                const double firstDepth =
                    P.depths.empty() ? std::numeric_limits<double>::quiet_NaN() : P.depths[0];
                const double lift = 0.5 * firstDepth * (P.widths.empty() ? 0 : 1);
                const double h = lift * jsm::hypot(sweep[0], sweep[1]), wx = rx - wsum - h,
                             wy = ry - wsum - h;
                if (jsMin(wx, wy) < 3) {
                    continue;
                }
                ribs::Funnel f =
                    ribs::funnel(e.cx - sweep[0] * lift, e.cy - sweep[1] * lift, wx, wy, e.rot, P, sweep);
                const Ring& outer = !f.rim.empty() ? f.rim[0].ring : f.ring;
                bool ok = true;
                for (std::size_t i = 0; i < outer.size() && ok; i += 6) {
                    if (!(layout::depthAt(L, outer[i], outer[i + 1]) >= band + 1) ||
                        (framed && avoid(outer[i], outer[i + 1]))) {
                        ok = false;
                    }
                }
                if (!ok) {
                    continue;
                }
                Hole hole;
                hole.kind = HoleKind::Hole;
                hole.through = through;
                hole.depth = through ? BODY.depth : depth;
                hole.ring = std::move(f.ring);
                hole.rim = std::move(f.rim);
                holes.push_back(std::move(hole));
                outers.push_back(f.outer);
                break;
            }
        }
    }
    // more tafoni and grooves between them: the eroded rib lattice (see ribs.hpp); the back lattice:
    // tafoni and grooves of the gallery back walls
    // (the windows of the lattice are sized against the traced body mask: the nearest node)
    const auto bodyAt = [&](double x, double y) {
        const double i = jsm::round(x / g), j = jsm::round((y - F.y0) / g);
        return i >= 0 && j >= 0 && i < nx && j < F.ny &&
               bodyMask[static_cast<std::size_t>(j) * nx + static_cast<std::size_t>(i)] == 1;
    };
    if (!ribGaps) {
        ribs::BodyOptions o;
        o.band = band;
        o.holes = outers;
        o.sweep = sweep;
        o.partDepth = BODY.depth;
        o.mask = bodyAt;
        o.windows = opts.windows;
        if (framed) {
            o.avoid = avoid;
        }
        for (Hole& gv : ribs::forBody(L, o)) {
            holes.push_back(std::move(gv));
        }
    }
    // the recess: its own frame of PILLARS (ribs::PILLARS: another seed, cells of one size stretched
    // nearly vertically, the pillar width from the layout param backOpen, blind slots 0.6 .. 0.85 of its
    // depth deep; the layout cuts no arches or windows into the back wall then) or the back lattice
    const auto& PI_ = ribs::PILLARS;
    const double flow = std::isnan(PL.flowAngle) ? 0 : PL.flowAngle; // `flowAngle || 0`
    const double ribDeg = std::max(-75.0, std::min(75.0, flow * ribs::STEEPEN));
    // the frame of the recess nodes in `mask`, back walls of the openness bOpen (0 = closed)
    const auto pillars = [&](const std::vector<std::uint8_t>& mask, double bOpen) -> std::vector<Hole> {
        if (!opts.struts || bOpen < 0.04) {
            return {};
        }
        // (parallel ribs: the same pitch and pillar width, every gap one opening from the floor to the
        // ceiling)
        const double pillarShare = PI_.width[0] + (PI_.width[1] - PI_.width[0]) * std::min(1.0, bOpen);
        const double pillarW = pillarShare * (ribs::STRUTS.width[0] + ribs::STRUTS.width[1]) / 2;
        ribs::FrameOptions o;
        const std::array<double, 2> blind{RECESS.depth * 0.6, RECESS.depth * 0.85};
        if (ribStyle >= 1) {
            o.salt = 0x3e91d;
            if (ribStyle == 2) {
                o.jitter = ribs::VORONOI.pillarJitter;
                o.minInner = 12;
            }
            o.amount = 1;
            o.through = gapOpts.through;
            o.blind = blind;
            o.angle = 90 - PI_.lean * ribDeg;
            o.pitch = PI_.cell * ribs::STRUTS.cell * gapScale;
            o.width = std::array<double, 2>{pillarW * 0.9, pillarW * 1.1};
            o.len = std::numeric_limits<double>::infinity();
            o.rim = PI_.rim;
            o.round = PI_.round;
            o.minLen = 1;
            o.bend = PI_.bend;
            o.waist = PI_.waist;
        } else {
            o = gapOpts;
            o.salt = 0x3e91d;
            o.small = 0;
            o.minInner = 0;
            o.minBand = 0;
            o.scale = PI_.cell * gapScale;
            o.blind = blind;
            o.angle = 90 - PI_.lean * ribDeg;
            o.elong = PI_.elong;
            o.rim = PI_.rim;
            o.round = PI_.round;
            o.warp = PI_.warp;
            o.widthScale = pillarShare;
        }
        o.mask = mask;
        o.nx = nx;
        o.ny = F.ny;
        o.g = g;
        o.y0 = F.y0;
        return ribStyle >= 1 ? ribs::ribFrame(L, o).holes : ribs::struts(L, o).holes;
    };
    std::vector<Hole> recessHoles;
    if (ribGaps) {
        // a curve may set the openness of the back wall of the gallery it is the floor of
        // (layout::CurveParams): one frame per openness, each over the back walls that have it
        std::map<double, std::vector<std::uint8_t>> masks;
        if (std::ranges::none_of(L.surfs,
                                 [](const layout::Surface& S) { return S.own.backOpen.has_value(); })) {
            auto& mask = masks[PL.backOpen];
            mask.resize(count);
            for (std::size_t k = 0; k < count; k++) {
                mask[k] = recess[k] ? 1 : 0;
            }
        } else {
            // the openness of a back wall node is its gallery's (the floor that owns it); the nodes the
            // recess is dilated by take that of a back wall node next to them
            std::vector<double> open(count, std::numeric_limits<double>::quiet_NaN());
            for (std::size_t k = 0; k < count; k++) {
                if (recess[k] && code(k) == Region::Back) {
                    const int si = layout::galleryFloorAt(L, double(k % nx) * g, F.y0 + double(k / nx) * g);
                    open[k] =
                        si >= 0 ? L.surfs[std::size_t(si)].own.backOpen.value_or(PL.backOpen) : PL.backOpen;
                }
            }
            for (std::size_t k = 0; k < count; k++) {
                if (!recess[k]) {
                    continue;
                }
                double v = open[k];
                const int i = int(k % nx), j = int(k / nx);
                for (int dj = -2; dj <= 2 && std::isnan(v); dj++) {
                    for (int di = -2; di <= 2 && std::isnan(v); di++) {
                        const int a = i + di, b = j + dj;
                        if (a >= 0 && b >= 0 && a < nx && b < F.ny) {
                            v = open[std::size_t(b) * nx + std::size_t(a)];
                        }
                    }
                }
                auto& mask = masks[std::isnan(v) ? PL.backOpen : v];
                mask.resize(count);
                mask[k] = 1;
            }
        }
        for (const auto& [bOpen, mask] : masks) {
            for (Hole& h : pillars(mask, bOpen)) {
                recessHoles.push_back(std::move(h));
            }
        }
    } else {
        ribs::RecessOptions o;
        o.sweep = sweep;
        o.partDepth = RECESS.depth;
        recessHoles = ribs::forRecess(L, o);
    }
    for (Hole& h : recessHoles) {
        if (h.through) {
            h.depth = RECESS.depth;
        }
    }
    // CAVES: the galleries whose floor curve sets `dark` (layout::CurveParams), traced as the recess is:
    // the back wall nodes of such a gallery, and the nodes the recess is dilated by next to them. One cave
    // per darkness; nothing at all when no curve sets one
    std::vector<Cave> caves;
    if (std::ranges::any_of(L.surfs, [](const layout::Surface& S) { return S.own.dark.value_or(0) > 0; })) {
        std::vector<double> dark(count, std::numeric_limits<double>::quiet_NaN());
        for (std::size_t k = 0; k < count; k++) {
            if (recess[k] && code(k) == Region::Back) {
                const int si = layout::galleryFloorAt(L, double(k % nx) * g, F.y0 + double(k / nx) * g);
                dark[k] =
                    si >= 0 ? core::r2(core::clamp(L.surfs[std::size_t(si)].own.dark.value_or(0), 0, 1)) : 0;
            }
        }
        std::vector<double> amount(count, 0);
        std::map<double, std::vector<std::uint8_t>> masks;
        for (std::size_t k = 0; k < count; k++) {
            if (!recess[k]) {
                continue;
            }
            double v = dark[k];
            const int i = int(k % nx), j = int(k / nx);
            for (int dj = -2; dj <= 2 && std::isnan(v); dj++) {
                for (int di = -2; di <= 2 && std::isnan(v); di++) {
                    const int a = i + di, b = j + dj;
                    if (a >= 0 && b >= 0 && a < nx && b < F.ny) {
                        v = dark[std::size_t(b) * nx + std::size_t(a)];
                    }
                }
            }
            if (v > 0) {
                amount[k] = v;
                auto& mask = masks[v];
                mask.resize(count);
                mask[k] = 1;
            }
        }
        for (const auto& [v, mask] : masks) {
            Rings rings = trace::contours(
                F, [&](std::size_t k) { return static_cast<int>(mask[k]); },
                [&](double x, double y) { return fRecess(x, y) && amount[node(x, y)] == v; }, steps, eps);
            if (!rings.empty()) {
                caves.push_back({v, std::move(rings)});
            }
        }
    }
    // VIEW TUNNELS: a through gap between ribs cut straight through the part shows the background only
    // where its outline overlaps itself moved by the projection (0.4 x the depth = 24 for the body): a
    // narrow gap showed only its tunnel wall, a dark slot. Its tunnel follows the view instead:
    // TUNNEL.steps rim steps, each the gap moved along the sweep to the depth where it starts (as the
    // stepped funnels, ribs::funnel), so the whole gap is see-through and small openings show the
    // background as in the references. Visual only (the collision is the layout's)
    const auto tunnel = [&](Hole& h, double D) {
        const int n = TUNNEL.steps;
        if (!n || !h.through || (h.rim && !h.rim->empty()) || h.kind != HoleKind::Hole) {
            return;
        }
        const auto at = [&](int k) {
            const double dx = sweep[0] * k * D / n, dy = sweep[1] * k * D / n;
            Ring moved(h.ring.size());
            for (std::size_t i = 0; i < h.ring.size(); i++) {
                moved[i] = core::r2(h.ring[i] + (i & 1 ? dy : dx));
            }
            return moved;
        };
        std::vector<RimStep> rim;
        for (int k = 0; k < n - 1; k++) {
            rim.push_back({at(k), core::r2((k + 1) * D / n)});
        }
        Ring last = at(n - 1);
        h.rim = std::move(rim);
        h.ring = std::move(last);
    };
    for (Hole& h : holes) {
        tunnel(h, BODY.depth);
    }
    for (Hole& h : recessHoles) {
        tunnel(h, RECESS.depth);
    }
    Rings holeOutlines; // what every hole shows on the front face
    holeOutlines.reserve(holes.size());
    for (const Hole& h : holes) {
        holeOutlines.push_back(outline(h));
    }

    // strata: the hard beds of the body as thin prisms in front of it (see strata.hpp); only on request
    std::vector<Bed> beds;
    if (opts.strata) {
        const strata::Model M(L, *opts.strata);
        const bool preview = orDefault(opts.grid, 2) > 2;
        // a bed lies on the body: a bed ring whose vertices are mostly off the (opened) body mask is a
        // strip left where the opening removed a sliver of the body (it would float), so it is dropped
        const auto onBody = [&](const Ring& r) {
            int n = 0, on = 0;
            for (std::size_t i = 0; i < r.size(); i += 2) {
                n++;
                const double gx = r[i] / g, gy = (r[i + 1] - F.y0) / g;
                const int i0 = clampIndex(std::floor(gx), 0, nx - 2),
                          j0 = clampIndex(std::floor(gy), 0, F.ny - 2);
                const std::size_t k = static_cast<std::size_t>(j0) * nx + i0;
                if (bodyMask[k] || bodyMask[k + 1] || bodyMask[k + nx] || bodyMask[k + nx + 1]) {
                    on++;
                }
            }
            return on >= 0.5 * n;
        };
        const strata::BedsOptions bedsOptions{.band = band,
                                              .holes = holeOutlines,
                                              .grid = preview ? 6 : 2.5,
                                              .steps = preview ? 3 : 4,
                                              .eps = preview ? 0.9 : 0.5};
        for (const strata::Bed& b : strata::beds(L, M, bedsOptions)) {
            Rings kept; // (holes stay with their outline)
            for (const Ring& r : b.rings) {
                if (core::ringArea(r) < 0 || onBody(r)) {
                    kept.push_back(r);
                }
            }
            Rings rings = strata::nestedOnly(kept);
            if (std::none_of(rings.begin(), rings.end(),
                             [](const Ring& r) { return core::ringArea(r) > 0; })) {
                continue;
            }
            for (Ring& r : rings) {
                for (double& v : r) {
                    v = core::r2(v);
                }
            }
            Bed bed;
            bed.kind = b.kind == strata::Kind::Shelf ? BedKind::Shelf : BedKind::Foreset;
            bed.z = core::r2(BODY.z - b.protrude);
            bed.depth = core::r2(b.protrude);
            bed.relief = b.kind == strata::Kind::Shelf ? 4 : 5;
            bed.rings = std::move(rings);
            beds.push_back(std::move(bed));
        }
    }

    // (from the collision alone; the OchreV1 cap reads where jumps begin and end)
    Walkable walkable; // headroom 46, maxStep 14
    if (opts.walk) {
        walkable.lines = walkLines(collRings, fColl, walkable.headroom, walkable.maxStep);
    }

    // plates (cap, talus and the flakes on the body)
    // (the lower beds leave the strut openings open: they reach up to the cap)
    // (the cap's front lies just in front of the body's: plates::BEDS.lip)
    plates::BuildOptions capOptions;
    capOptions.py = opts.projection.py;
    capOptions.dTop = dTop;
    capOptions.zBody = BODY.z;
    if (framed) {
        capOptions.open = [&](double x, double y) { return ST->air(x, y) > 0; };
    }
    if (ochreLook) {
        capOptions.ochre = plates::OchreCap{noiseSeed, surfaceIds, walkable.lines};
    }
    std::vector<Plate> plates = plates::build(L, capOptions);
    // body plates: a few large flakes over the body, kept off its openings and the plates above; in the
    // OchreV1 look also the patches where its coat has peeled off (they come with the body plates' free
    // space, also when there are no body plates)
    std::vector<Peel> peels;
    if (opts.bodyPlates || ochreLook) {
        plates::BodyOptions o;
        o.mask = bodyMask;
        o.nx = nx;
        o.ny = F.ny;
        o.g = g;
        o.y0 = F.y0;
        o.voids = holeOutlines;
        o.plates = plates;
        o.zBody = BODY.z;
        o.py = opts.projection.py;
        o.style = opts.bodyPlatesStyle;
        if (!opts.bodyPlates) {
            o.style.share = 0;
        }
        if (ochreLook) {
            o.ochre = plates::OchreBody{noiseSeed, frame, &bedding};
        }
        plates::BodyFlakes flakes = plates::body(L, o); // reads `plates`: append only afterwards
        plates.insert(plates.end(), std::make_move_iterator(flakes.plates.begin()),
                      std::make_move_iterator(flakes.plates.end()));
        peels = std::move(flakes.peels);
    }
    // the ground strip: paving slabs below the ground line along the whole world. Visual only
    if (opts.groundStrip) {
        plates::GroundOptions o;
        o.py = opts.projection.py;
        o.zBody = BODY.z;
        o.style = opts.groundStyle;
        std::vector<Plate> slabs = plates::ground(L, o);
        plates.insert(plates.end(), std::make_move_iterator(slabs.begin()),
                      std::make_move_iterator(slabs.end()));
    }

    Description terrain;
    terrain.world = {W, H, G};
    terrain.source.seed = static_cast<std::uint32_t>(L.seed);
    terrain.source.curves = L.curves;
    for (const layout::ParamField& p : layout::PARAM_FIELDS) {
        if (p.name != "width" && p.name != "height" && p.name != "ground") {
            terrain.source.params.push_back({std::string(p.name), L.P.*p.field});
        }
    }
    if (std::ranges::any_of(L.surfs, [](const layout::Surface& S) { return S.own.any(); })) {
        for (const layout::Surface& S : L.surfs) {
            std::vector<Param>& own = terrain.source.curveParams.emplace_back();
            for (const layout::CurveParamField& p : layout::CURVE_PARAM_FIELDS) {
                if (const std::optional<double> value = S.own.*p.field) {
                    own.push_back({std::string(p.name), *value});
                }
            }
        }
    }
    terrain.parts.body.ribAngle = core::r2(ribDeg);
    terrain.parts.body.rings = std::move(bodyRings);
    terrain.parts.body.holes = std::move(holes);
    terrain.parts.recess.rings = std::move(recessRings);
    terrain.parts.recess.holes = std::move(recessHoles);
    terrain.parts.beds = std::move(beds);
    terrain.parts.plates = std::move(plates);
    terrain.parts.caves = std::move(caves);
    terrain.parts.peels = std::move(peels);
    terrain.collision.rings = std::move(collRings);
    terrain.walkable = std::move(walkable);

    if (stats) {
        const auto countKind = [](const std::vector<Hole>& list, HoleKind kind) {
            return static_cast<int>(
                std::count_if(list.begin(), list.end(), [kind](const Hole& h) { return h.kind == kind; }));
        };
        std::size_t points = 0;
        for (const Ring& r : terrain.parts.body.rings) {
            points += r.size() / 2;
        }
        for (const Plate& p : terrain.parts.plates) {
            points += p.ring.size() / 2;
        }
        stats->points = static_cast<int>(points);
        stats->plates = static_cast<int>(terrain.parts.plates.size());
        stats->holes = countKind(terrain.parts.body.holes, HoleKind::Hole);
        stats->grooves = countKind(terrain.parts.body.holes, HoleKind::Groove);
        stats->beds = static_cast<int>(terrain.parts.beds.size());
        stats->recessHoles = countKind(terrain.parts.recess.holes, HoleKind::Hole);
        stats->recessGrooves = countKind(terrain.parts.recess.holes, HoleKind::Groove);
        stats->activeCells = static_cast<int>(std::count(F.act.begin(), F.act.end(), 1));
        stats->cells = static_cast<int>(F.act.size());
    }
    terrain.projection = opts.projection;
    if (ochreLook) {
        terrain.visual.version = ochreVisualVersion;
        terrain.visual.params = opts.visual.forBuild();
        terrain.visual.originM = opts.worldOriginM;
        // one surface per surviving curve, in the order of `source.curves`
        terrain.visual.surfaceIds = std::move(surfaceIds);
    }
    return terrain;
}
} // namespace prkos::terrain
