// Checks the ribs layer of the terrain generator (riot::terrain::ribs) against fingerprints recorded
// from the JavaScript reference (Rock.ribs).
//
//     terrain_ribs_tests riotEngine/tests/fixtures/terrain/ribs-reference.json
//
// Every run of the fixture generates a layout (a golden case, optionally with other layout params),
// rebuilds the node masks as Rock.terrain.build does and calls the ribs layer the way terrain.js
// calls it: with rib gaps the frame of the body and of the recess, without them the layout's tafoni
// (plan / throughPlan / funnel / rimSteps), forBody and forRecess. A result is identical when the
// FNV-1a hash of its JSON text is; a frame also by a hash of its opening potential on a lattice.
// `direct` compares plan, throughPlan, rimSteps and funnel for fixed inputs as JSON text.
// Regenerate the fixture with tools/terrain-reference/ribsReference.js, which this file mirrors
// statement by statement. The masks and the calls will move into the port of Rock.terrain.build.
#include "riot/procgen/terrain/jsFormat.hpp"
#include "riot/procgen/terrain/ribs.hpp"
#include "riot/procgen/terrain/trace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

using nlohmann::json;
using namespace riot::terrain;

namespace {
int failures = 0;

/// Compare a fingerprint (a hash or a count) with the reference.
bool same(const std::string& what, const std::string& got, const std::string& want) {
    if (got == want) {
        return true;
    }
    failures++;
    std::cout << "    FAIL  " << what << ": got " << got << ", reference " << want << '\n';
    return false;
}
bool same(const std::string& what, long long got, long long want) {
    return same(what, std::to_string(got), std::to_string(want));
}
/// Compare JSON text with the reference text; on a mismatch print where the two part.
bool sameText(const std::string& what, const std::string& got, const std::string& want) {
    if (got == want) {
        return true;
    }
    failures++;
    std::size_t at = 0;
    while (at < got.size() && at < want.size() && got[at] == want[at]) {
        at++;
    }
    const std::size_t from = at > 60 ? at - 60 : 0;
    std::cout << "    FAIL  " << what << ": differs at character " << at << "\n      got       ..."
              << got.substr(from, 120) << "\n      reference ..." << want.substr(from, 120) << '\n';
    return false;
}

/// `a || b` for numbers: zero and NaN select the default.
double orElse(double v, double fallback) {
    return v == 0 || std::isnan(v) ? fallback : v;
}

void applyParams(layout::Params& p, const json& params) {
    const auto read = [&](const char* key, double& field) {
        if (params.contains(key)) {
            field = params.at(key).get<double>();
        }
    };
    read("struts", p.struts);
    read("ribGaps", p.ribGaps);
    read("ribStyle", p.ribStyle);
    read("holeDensity", p.holeDensity);
    read("holeSize", p.holeSize);
    read("throughRatio", p.throughRatio);
    read("flowAngle", p.flowAngle);
    read("backOpen", p.backOpen);
    for (const auto& item : params.items()) { // a param this list does not know would silently be ignored
        static const char* const known[] = {"struts",   "ribGaps",      "ribStyle",  "holeDensity",
                                            "holeSize", "throughRatio", "flowAngle", "backOpen"};
        if (std::none_of(std::begin(known), std::end(known),
                         [&](const char* k) { return item.key() == k; })) {
            failures++;
            std::cout << "    FAIL  the test does not read the layout param '" << item.key() << "'\n";
        }
    }
}
std::vector<layout::Curve> readCurves(const json& curves) {
    std::vector<layout::Curve> list;
    for (const json& curve : curves) {
        layout::Curve points;
        for (const json& point : curve) {
            points.push_back({point.at(0).get<double>(), point.at(1).get<double>()});
        }
        list.push_back(std::move(points));
    }
    return list;
}

// ---------------------------------------------------------------- JSON text as the reference writes it
/// A hole array: members `kind, through, depth, ring, rim?` (as the terrain description writes them).
void writeHoles(JsonWriter& out, const std::vector<Hole>& holes) {
    out.beginArray();
    for (const Hole& h : holes) {
        out.beginObject();
        out.key("kind").string(name(h.kind));
        out.key("through").boolean(h.through);
        out.key("depth");
        if (h.depth) {
            out.number(*h.depth);
        } else {
            out.null();
        }
        out.key("ring").numbers(h.ring);
        if (h.rim) {
            out.key("rim").beginArray();
            for (const RimStep& s : *h.rim) {
                out.beginObject();
                out.key("ring").numbers(s.ring);
                out.key("depth").number(s.depth);
                out.endObject();
            }
            out.endArray();
        }
        out.endObject();
    }
    out.endArray();
}
std::string holesJson(const std::vector<Hole>& holes) {
    JsonWriter out;
    writeHoles(out, holes);
    return out.text();
}
void writeOuter(JsonWriter& out, const ribs::SweptEllipse& e) {
    out.beginObject();
    out.key("cx").number(e.cx).key("cy").number(e.cy).key("rx").number(e.rx).key("ry").number(e.ry);
    out.key("ca").number(e.ca).key("sa").number(e.sa).key("rot").number(e.rot);
    out.key("sx").number(e.sx).key("sy").number(e.sy);
    out.endObject();
}
const double WOB_T[] = {0, 0.7, 2.1, 4.4};
/// planView of the reference script.
void writePlan(JsonWriter& out, const ribs::Plan& P) {
    out.beginObject();
    out.key("widths").numbers(P.widths);
    out.key("depths").numbers(P.depths);
    out.key("shifts").beginArray();
    for (const std::array<double, 2>& s : P.shifts) {
        out.beginArray().number(s[0]).number(s[1]).endArray();
    }
    out.endArray();
    out.key("wobMax").number(P.wobMax);
    out.key("wob").beginArray();
    for (const double t : WOB_T) {
        out.number(P.wob(t));
    }
    out.endArray();
    out.endObject();
}
void writeFunnel(JsonWriter& out, const ribs::Funnel& f) {
    out.beginObject();
    out.key("ring").numbers(f.ring);
    out.key("rim").beginArray();
    for (const RimStep& s : f.rim) {
        out.beginObject();
        out.key("ring").numbers(s.ring);
        out.key("depth").number(s.depth);
        out.endObject();
    }
    out.endArray();
    out.key("outer");
    writeOuter(out, f.outer);
    out.endObject();
}

// ---------------------------------------------------------------- fingerprints
/// Hash of a node mask written as digits.
std::string bits(const std::vector<std::uint8_t>& m) {
    std::string digits(m.size(), '0');
    for (std::size_t k = 0; k < m.size(); k++) {
        digits[k] = static_cast<char>('0' + m[k]);
    }
    return fnv1aHex(digits);
}
/// Hash of the opening potential on a lattice: `Math.round(v * 1000)`, joined with commas.
std::string airHash(const ribs::Frame& f) {
    std::string s;
    for (double y = 100; y < 480; y += 7) {
        for (double x = 3; x < 1800; x += 13) {
            if (!s.empty()) {
                s += ',';
            }
            appendJsNumber(s, jsm::round(f.air(x, y) * 1000) + 0.0);
        }
    }
    return fnv1aHex(s);
}
/// Compare a frame with `{ kind, holes, n, count, air }` of the fixture.
void checkFrame(const std::string& what, const ribs::Frame& f, const json& want, const json* debugHoles) {
    const std::string text = holesJson(f.holes);
    same(what + " openings", static_cast<long long>(f.holes.size()), want.at("n").get<long long>());
    same(what + " count", f.count, want.at("count").get<long long>());
    if (!same(what + " holes", fnv1aHex(text), want.at("holes").get<std::string>()) && debugHoles) {
        sameText(what + " holes (text)", text, debugHoles->get<std::string>());
    }
    same(what + " air", airHash(f), want.at("air").get<std::string>());
}
/// Compare a list of cuts with `{ holes, n }` of the fixture.
void checkCuts(const std::string& what, const std::vector<Hole>& cuts, const json& want) {
    same(what + " cuts", static_cast<long long>(cuts.size()), want.at("n").get<long long>());
    same(what + " holes", fnv1aHex(holesJson(cuts)), want.at("holes").get<std::string>());
}

// ---------------------------------------------------------------- one run
// terrain.js
const double BODY_DEPTH = 60, RECESS_DEPTH = 30;
const std::array<double, 2> SWEEP{-0.0, 0.4}; // [-PROJECTION.px, PROJECTION.py] with px = 0: a negative zero

void run(const json& ref, const json& want) {
    const json& c = ref.at("cases").at(want.at("case").get<std::string>());
    layout::Params params;
    params.seed = c.at("seed").get<double>();
    params.width = 1800;
    params.height = 600;
    params.ground = 472;
    applyParams(params, want.at("params"));
    const layout::Layout L = layout::generate(readCurves(c.at("curves")), params);

    // ---- the masks of Rock.terrain.build
    const double band = layout::CAP_BAND;
    const trace::Field F = trace::sampleField(L, {2, 6, band});
    const std::vector<std::uint8_t>& val = F.val;
    const int nx = F.nx, q = F.q;
    const double g = F.g;
    const int FRONT = static_cast<int>(layout::Region::Front), BACK = static_cast<int>(layout::Region::Back);
    const auto code = [&val](std::size_t k) { return val[k] & trace::CODE_MASK; };
    // recessed layers are dilated 2 nodes under the front rock -> no gap along the shared edge
    std::vector<std::uint8_t> recess(val.size()); // dilate(c => c === REG.BACK)
    for (std::size_t k = 0; k < val.size(); k++) {
        recess[k] = code(k) == BACK ? 1 : 0;
    }
    for (int J = 0; J < F.nCy; J++) {
        for (int I = 0; I < F.nCx; I++) {
            if (!F.act[static_cast<std::size_t>(J) * F.nCx + I]) {
                continue;
            }
            for (int j = J * q; j <= J * q + q; j++) {
                for (int i = I * q; i <= I * q + q; i++) {
                    const std::size_t k = static_cast<std::size_t>(j) * nx + i;
                    if (recess[k] || code(k) != FRONT) {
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
                                code(static_cast<std::size_t>(b) * nx + a) == BACK) {
                                near = true;
                                break;
                            }
                        }
                    }
                    if (near) {
                        recess[k] = 2;
                    }
                }
            }
        }
    }
    // morphological opening of a node mask: a node stays solid only if it belongs to a solid 2 x 2 block
    std::vector<std::uint8_t> front(val.size()), bodyMask(val.size()), capMask(val.size()),
        recessMask(val.size());
    for (std::size_t k = 0; k < val.size(); k++) {
        front[k] = code(k) == FRONT && !(val[k] & trace::CAP) ? 1 : 0;
        capMask[k] = code(k) == FRONT && (val[k] & trace::CAP) ? 1 : 0;
        recessMask[k] = recess[k] ? 1 : 0;
    }
    for (int j = 0; j < F.ny - 1; j++) {
        for (int i = 0; i < nx - 1; i++) {
            const std::size_t k = static_cast<std::size_t>(j) * nx + i;
            if (front[k] && front[k + 1] && front[k + nx] && front[k + nx + 1]) {
                bodyMask[k] = bodyMask[k + 1] = bodyMask[k + nx] = bodyMask[k + nx + 1] = 1;
            }
        }
    }
    std::string regions;
    for (double y = 100; y < 480; y += 7) {
        for (double x = 3; x < 1800; x += 13) {
            regions += static_cast<char>('0' + static_cast<int>(layout::regionAt(L, x, y)));
        }
    }
    const json& up = want.at("upstream");
    const int before = failures;
    same("grid nx", nx, up.at("nx").get<long long>());
    same("grid ny", F.ny, up.at("ny").get<long long>());
    same("grid y0", jsNumber(F.y0), jsNumber(up.at("y0").get<double>()));
    same("regions", fnv1aHex(regions), up.at("regions").get<std::string>());
    same("voids", static_cast<long long>(L.voids.size()), up.at("voids").get<long long>());
    same("body mask", bits(bodyMask), up.at("body").get<std::string>());
    same("cap mask", bits(capMask), up.at("cap").get<std::string>());
    same("recess mask", bits(recessMask), up.at("recess").get<std::string>());
    if (failures != before) {
        std::cout
            << "    (the layout or the region field of this run differs from the reference: upstream of "
               "the ribs layer, which is not compared)\n";
        return;
    }

    // ---- the calls of Rock.terrain.build into Rock.ribs
    const layout::Params& PL = L.P;
    const bool ribGaps = PL.ribGaps >= 0.5;
    const int ribStyle = ribGaps ? static_cast<int>(jsm::round(core::clamp(PL.ribStyle, 0, 2))) : 0;
    ribs::FrameOptions grid; // { nx, ny: F.ny, g, y0: F.y0 }
    grid.nx = nx;
    grid.ny = F.ny;
    grid.g = g;
    grid.y0 = F.y0;
    ribs::FrameOptions gapOpts = grid;
    if (ribGaps) {
        gapOpts.solid = ribs::STRUTS.ribSolid;
        gapOpts.small = PL.holeDensity;
        gapOpts.density = PL.holeDensity;
        gapOpts.through = PL.throughRatio;
        gapOpts.scale = orElse(PL.holeSize, 1.4) / 1.4;
        gapOpts.minInner = ribs::STRUTS.ribInner;
        gapOpts.minBand = ribs::STRUTS.ribBand;
    }
    ribs::FrameOptions bodyOpts =
        gapOpts; // Object.assign({ mask: bodyMask, cap: capMask, nx, ny, g, y0 }, gapOpts)
    bodyOpts.mask = bodyMask;
    bodyOpts.cap = capMask;
    const ribs::Frame ST = ribStyle == 1   ? ribs::ribFrame(L, bodyOpts)
                           : ribStyle == 2 ? ribs::voronoi(L, bodyOpts)
                                           : ribs::struts(L, bodyOpts);
    same("body frame kind",
         ribStyle == 1   ? "ribFrame"
         : ribStyle == 2 ? "voronoi"
                         : "struts",
         want.at("body").at("kind").get<std::string>());
    checkFrame("body", ST, want.at("body"), want.contains("bodyHoles") ? &want.at("bodyHoles") : nullptr);

    // the options of struts that terrain.js does not use (kept in the reference for experiments)
    if (want.contains("experiments")) {
        ribs::FrameOptions lattice = bodyOpts; // a jittered lattice, whole cells, long openings
        lattice.jitter = 0.35;
        lattice.whole = 0.5;
        lattice.minLen = 1.2;
        lattice.minInner = 3;
        lattice.steps = 4;
        lattice.eps = 0.8;
        checkFrame("experiment 1", ribs::struts(L, lattice), want.at("experiments").at(0), nullptr);
        ribs::FrameOptions darts = bodyOpts; // clusters, oval outlines, gallery ceilings
        darts.cluster = 1;
        darts.blindLen = 3;
        darts.oval = 6;
        darts.through = 0.5;
        darts.small = 0.8;
        darts.minThick = 60;
        darts.minBand = 20;
        checkFrame("experiment 2", ribs::struts(L, darts), want.at("experiments").at(1), nullptr);
    }

    const double STRUT_KEEP = 6;
    ribs::PointTest avoid;
    if (ST.count) {
        avoid = [&ST, STRUT_KEEP](double x, double y) { return ST.air(x, y) > -STRUT_KEEP; };
    }
    std::vector<Hole> holes;
    std::vector<ribs::SweptEllipse> outers;
    core::Mulberry32 trnd(jsm::toUint32(L.seed * 2246822519.0) ^ 0x5eed1u);
    if (!ribGaps) {
        // tafoni of the layout cut out of the body as stepped funnels (see terrain.js)
        for (const layout::Void& e : L.voids) {
            if (e.kind != layout::VoidKind::Hole) {
                continue;
            }
            const double rx = e.rx * (1 + e.amp * 0.5), ry = e.ry * (1 + e.amp * 0.5);
            const bool through0 = e.through || std::min(rx, ry) > 22;
            const double blind = core::r2(18 + 24 * std::max(0.0, std::min(1.0, (e.s - 0.5) / 0.25)));
            const double d0 = through0 ? BODY_DEPTH : blind;
            const int steps = ribs::rimSteps(std::min(rx, ry) * 0.6, trnd);
            const std::pair<bool, double> attempts[] = {
                {through0, d0}, {false, std::min(blind, 30.0)}, {false, 18.0}};
            for (const auto& [through, depth] : attempts) {
                const ribs::Plan P =
                    through ? ribs::throughPlan(std::min(rx, ry) * 0.6, depth, trnd)
                            : ribs::plan(std::min(rx, ry), depth, std::min(3, steps + 1), trnd, 2.2);
                double wsum = 0;
                for (const double w : P.widths) {
                    wsum += w;
                }
                const double lift = 0.5 * P.depths[0] * (P.widths.empty() ? 0 : 1);
                const double h = lift * jsm::hypot(SWEEP[0], SWEEP[1]), wx = rx - wsum - h,
                             wy = ry - wsum - h;
                if (std::min(wx, wy) < 3) {
                    continue;
                }
                const ribs::Funnel f =
                    ribs::funnel(e.cx - SWEEP[0] * lift, e.cy - SWEEP[1] * lift, wx, wy, e.rot, P, SWEEP);
                const Ring& outer = !f.rim.empty() ? f.rim[0].ring : f.ring;
                bool ok = true;
                for (std::size_t i = 0; i < outer.size() && ok; i += 6) {
                    if (!(layout::depthAt(L, outer[i], outer[i + 1]) >= band + 1) ||
                        (avoid && avoid(outer[i], outer[i + 1]))) {
                        ok = false;
                    }
                }
                if (!ok) {
                    continue;
                }
                holes.push_back(Hole{HoleKind::Hole, through, through ? BODY_DEPTH : depth, f.ring, f.rim});
                outers.push_back(f.outer);
                break;
            }
        }
        checkCuts("layout tafoni", holes, want.at("tafoni"));
        JsonWriter outersJson;
        outersJson.beginArray();
        for (const ribs::SweptEllipse& e : outers) {
            writeOuter(outersJson, e);
        }
        outersJson.endArray();
        same("layout tafoni outers", fnv1aHex(outersJson.text()), want.at("outers").get<std::string>());
        // (the windows of the lattice are sized against the traced body mask: the nearest node)
        const auto bodyAt = [&](double x, double y) {
            const double i = jsm::round(x / g), j = jsm::round((y - F.y0) / g);
            return i >= 0 && j >= 0 && i < nx && j < F.ny &&
                   bodyMask[static_cast<std::size_t>(j) * nx + static_cast<std::size_t>(i)] == 1;
        };
        ribs::BodyOptions body;
        body.band = band;
        body.holes = outers;
        body.sweep = SWEEP;
        body.partDepth = BODY_DEPTH;
        body.mask = bodyAt;
        body.avoid = avoid;
        checkCuts("forBody", ribs::forBody(L, body), want.at("lattice"));
        ribs::BodyOptions plain;
        plain.band = band;
        plain.holes = outers;
        plain.sweep = SWEEP;
        plain.partDepth = BODY_DEPTH;
        plain.windows = false;
        checkCuts("forBody without windows", ribs::forBody(L, plain), want.at("latticeNoWindows"));
        ribs::RecessOptions back;
        back.sweep = SWEEP;
        back.partDepth = RECESS_DEPTH;
        checkCuts("forRecess", ribs::forRecess(L, back), want.at("recessLattice"));
        return;
    }

    // the recess: its own frame of PILLARS (see terrain.js)
    const ribs::PillarsTable& PI_ = ribs::PILLARS;
    const double bOpen = PL.backOpen;
    const double ribDeg = std::max(-75.0, std::min(75.0, orElse(PL.flowAngle, 0) * ribs::STEEPEN));
    const double pillarW = (PI_.width[0] + (PI_.width[1] - PI_.width[0]) * std::min(1.0, bOpen)) *
                           (ribs::STRUTS.width[0] + ribs::STRUTS.width[1]) / 2;
    const double gapScale = orElse(gapOpts.scale.value_or(0), 1); // gapOpts.scale || 1
    if (bOpen < 0.04) {
        same("recess frame", "none", want.at("recess").is_null() ? "none" : "a frame");
        return;
    }
    ribs::Frame RF;
    if (ribStyle >= 1) {
        ribs::FrameOptions o = grid; // a new object: of the rib gap options only `through` and the scale
        o.mask = recessMask;
        o.salt = 0x3e91d;
        if (ribStyle == 2) {
            o.jitter = ribs::VORONOI.pillarJitter;
            o.minInner = 12;
        }
        o.amount = 1;
        o.through = gapOpts.through;
        o.blind = std::array<double, 2>{RECESS_DEPTH * 0.6, RECESS_DEPTH * 0.85};
        o.angle = 90 - PI_.lean * ribDeg;
        o.pitch = PI_.cell * ribs::STRUTS.cell * gapScale;
        o.width = std::array<double, 2>{pillarW * 0.9, pillarW * 1.1};
        o.len = std::numeric_limits<double>::infinity();
        o.rim = PI_.rim;
        o.round = PI_.round;
        o.minLen = 1;
        o.bend = PI_.bend;
        o.waist = PI_.waist;
        RF = ribs::ribFrame(L, o);
    } else {
        ribs::FrameOptions o = gapOpts; // Object.assign({}, gapOpts, { ... })
        o.mask = recessMask;
        o.salt = 0x3e91d;
        o.small = 0;
        o.minInner = 0;
        o.minBand = 0;
        o.scale = PI_.cell * gapScale;
        o.blind = std::array<double, 2>{RECESS_DEPTH * 0.6, RECESS_DEPTH * 0.85};
        o.angle = 90 - PI_.lean * ribDeg;
        o.elong = PI_.elong;
        o.rim = PI_.rim;
        o.round = PI_.round;
        o.warp = PI_.warp;
        o.widthScale = PI_.width[0] + (PI_.width[1] - PI_.width[0]) * std::min(1.0, bOpen);
        RF = ribs::struts(L, o);
    }
    if (want.at("recess").is_null()) {
        same("recess frame", "a frame", "none");
        return;
    }
    same("recess frame kind", ribStyle >= 1 ? "ribFrame" : "struts",
         want.at("recess").at("kind").get<std::string>());
    checkFrame("recess", RF, want.at("recess"), nullptr);
}

// ---------------------------------------------------------------- plan, throughPlan, rimSteps, funnel
void direct(const json& want) {
    core::Mulberry32 rnd(12345);
    {
        struct Input {
            double r, depth;
            int steps;
            double wide, deep; // undefined in the reference = the defaults here
        };
        const Input inputs[] = {{12, 60, 2, 1, 0},
                                {5, 24, 1, 1.6, 0},
                                {25, 45, 3, 2.2, 0},
                                {3, 18, 0, 1, 0.6},
                                {30, 60, 2, 1, 0.6}};
        JsonWriter out;
        out.beginArray();
        for (const Input& in : inputs) {
            writePlan(out, ribs::plan(in.r, in.depth, in.steps, rnd, in.wide, in.deep));
        }
        out.endArray();
        sameText("plan", out.text(), want.at("plans").get<std::string>());
    }
    {
        JsonWriter out;
        out.beginArray();
        for (const double r : {3.0, 8.0, 20.0, 26.0, 40.0, 22.0, 31.0, 20.5}) {
            writePlan(out, ribs::throughPlan(r, 60, rnd));
        }
        out.endArray();
        sameText("throughPlan", out.text(), want.at("throughPlans").get<std::string>());
    }
    {
        JsonWriter out;
        out.beginArray();
        for (const double r :
             {2.0, 4.0, 9.9, 10.0, 18.0, 18.5, 19.0, 25.0, 30.0, 22.0, 40.0, 19.0, 26.0, 3.99, 50.0, 21.0}) {
            out.number(ribs::rimSteps(r, rnd));
        }
        out.endArray();
        sameText("rimSteps", out.text(), want.at("rimSteps").get<std::string>());
    }
    {
        struct Input {
            double cx, cy, rx, ry, rot, depth;
            int steps;
            double wide, deep;
            std::array<double, 2> sweep;
        };
        const Input inputs[] = {{400.5, 300.25, 14, 9, 0.6, 60, 2, 1, 0.6, {0, 0.4}},
                                {812.3, 251.7, 22.5, 20, -0.9, 42, 3, 1.6, 0, {0, 0.4}},
                                {120, 410, 5, 3.5, 1.2, 18, 0, 1, 0, {0, 0.4}},
                                {1500.1, 222.9, 40, 31, -0.35, 60, 1, 2.2, 0, {-0.15, 0.4}}};
        JsonWriter out;
        out.beginArray();
        for (const Input& in : inputs) {
            const ribs::Plan P = ribs::plan(in.ry, in.depth, in.steps, rnd, in.wide, in.deep);
            writeFunnel(out, ribs::funnel(in.cx, in.cy, in.rx, in.ry, in.rot, P, in.sweep));
        }
        // a hand-made plan without shifts and wobble
        ribs::Plan bare;
        bare.widths = {4, 3};
        bare.depths = {10, 20, 30};
        writeFunnel(out, ribs::funnel(300, 200, 12, 8, 0.3, bare, {0, 0.4}));
        out.endArray();
        sameText("funnel", out.text(), want.at("funnels").get<std::string>());
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: terrain_ribs_tests <ribs-reference.json>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    const json ref = json::parse(file);
    int identical = 0;
    {
        const int before = failures;
        std::cout << "direct: plan, throughPlan, rimSteps, funnel\n";
        direct(ref.at("direct"));
        identical += failures == before;
    }
    for (const json& want : ref.at("runs")) {
        const int before = failures;
        std::cout << want.at("name").get<std::string>() << '\n';
        run(ref, want);
        identical += failures == before;
    }
    const std::size_t total = ref.at("runs").size() + 1;
    if (failures) {
        std::cout << failures << " fingerprint(s) differ from the reference (" << identical << " of " << total
                  << " groups identical)\n";
        return 1;
    }
    std::cout << "ribs: " << total << " groups identical to the reference\n";
    return 0;
}
