// Port of src/scene.js (Rock.scene). Keep the order of floating-point operations: see DETERMINISM.md.
#include "riot/procgen/terrain/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace riot::terrain::scene {
namespace {
constexpr double INF = std::numeric_limits<double>::infinity();

// JavaScript truthiness of a number: `v || fallback` and `if (v)` take every number but 0 and NaN.
bool truthy(double v) {
    return v != 0 && !std::isnan(v);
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
        return std::numeric_limits<double>::quiet_NaN();
    }
    double scale = 0, sumsq = 1;
    hypotStep(scale, sumsq, x);
    hypotStep(scale, sumsq, y);
    hypotStep(scale, sumsq, z);
    return scale * std::sqrt(sumsq);
}

// (the hash of a plate keeps its kind apart; the reference falls back to 7 for a kind it does not know)
constexpr PerPlateKind<int> KIND_HASH{
    .cap = 1, .capLow = 2, .capRaised = 3, .talus = 4, .bodyPlate = 6, .ground = 5};
// the tone of a plate in -1 .. 1: from a hash of its first vertex and its kind (see TONE)
double toneOf(const Plate& p) {
    const double nan = std::numeric_limits<double>::quiet_NaN(); // (a ring without points: the hash takes 0)
    const double x = p.ring.size() > 0 ? p.ring[0] : nan, y = p.ring.size() > 1 ? p.ring[1] : nan;
    const std::uint32_t h = static_cast<std::uint32_t>(jsm::imul(jsm::toInt32(jsm::round(x * 8)), 73856093) ^
                                                       jsm::imul(jsm::toInt32(jsm::round(y * 8)), 19349663) ^
                                                       jsm::imul(KIND_HASH[p.kind], 83492791));
    core::Mulberry32 random(h);
    return random() * 2 - 1;
}

Ring shearRing(const Ring& r, const Shear& sh) {
    Ring out(r.size());
    for (size_t i = 0; i < r.size(); i++) {
        out[i] = (i & 1) ? r[i] : r[i] + shearAt(sh, r[i]);
    }
    return out;
}
} // namespace

// light direction from an angle: deg = angle of the light from the vertical (+ = from the left),
// lz = how much the light comes from the viewer's side (0 = grazing, 1 = head-on)
std::array<double, 3> lightFromAngle(double deg, double lz) {
    const double a = deg * jsm::PI / 180, h = std::sqrt(std::max(0.0, 1 - lz * lz));
    return {-jsm::sin(a) * h, -jsm::cos(a) * h, lz};
}

// x offset of the back outline of a sheared prism at x (see Prism::shear)
double shearAt(const Shear& sh, double x) {
    const double span = sh[2] - sh[0];
    const double t = (x - sh[0]) / (truthy(span) ? span : 1);
    return sh[1] + (sh[3] - sh[1]) * (t < 0 ? 0 : t > 1 ? 1 : t);
}

Scene build(const Description& terrain, const Options& opts) {
    Scene S;
    const Projection proj = terrain.projection; // (its members default to px 0, py 0.4)
    std::array<double, 3> L = opts.light ? *opts.light : lightFromAngle(opts.lightAngle, opts.lightFront);
    const double ll = hypot3(L[0], L[1], L[2]);
    L = {L[0] / ll, L[1] / ll, L[2] / ll};
    std::vector<Prism>& prisms = S.prisms;
    std::vector<Volume>& volumes = S.volumes;

    // Adds a prism and says whether it did. Not given (empty optional) in the reference's calls: back =
    // the front rings, sortY = the top of the front face, walls = every front ring over the whole depth,
    // sortZ = z.
    const auto add = [&](int kind, double z, double depth, Rings front, std::optional<Rings> back,
                         const std::array<double, 3>& normal, std::optional<double> sortY, double relief,
                         std::optional<std::vector<Wall>> walls, std::vector<Floor> floors,
                         std::optional<double> sortZ, const std::optional<Shear>& shear) {
        if (front.empty()) {
            return false;
        }
        double x0 = INF, y0 = INF, x1 = -INF, y1 = -INF;
        for (const Ring& r : front) {
            const std::array<double, 4> b = core::ringBBox(r);
            x0 = std::min(x0, b[0]);
            y0 = std::min(y0, b[1]);
            x1 = std::max(x1, b[2]);
            y1 = std::max(y1, b[3]);
        }
        const double sx = proj.px * depth, sy = -proj.py * depth; // extrusion offset of the back face
        const double kx0 = shear ? std::min({0.0, (*shear)[1], (*shear)[3]}) : 0;
        const double kx1 = shear ? std::max({0.0, (*shear)[1], (*shear)[3]}) : 0;
        Prism& p = prisms.emplace_back();
        p.id = static_cast<int>(prisms.size()) - 1;
        p.kind = kind;
        p.z = z;
        p.depth = depth;
        if (walls) {
            p.walls = std::move(*walls);
        } else {
            p.walls.reserve(front.size());
            for (const Ring& ring : front) {
                p.walls.push_back({ring, 0, depth});
            }
        }
        const Rings& backRings = back ? *back : front;
        if (shear) {
            p.back.reserve(backRings.size());
            for (const Ring& r : backRings) {
                p.back.push_back(shearRing(r, *shear));
            }
        } else if (back) {
            p.back = std::move(*back);
        } else {
            p.back = front;
        }
        p.front = std::move(front);
        p.floors = std::move(floors);
        p.normal = normal;
        p.relief = truthy(relief) ? relief : 0;
        p.bbox = {std::min(x0, x0 + sx) + kx0, std::min(y0, y0 + sy), std::max(x1, x1 + sx) + kx1,
                  std::max(y1, y1 + sy)};
        p.sortY = sortY ? *sortY : y0;
        p.sortZ = sortZ ? *sortZ : z;
        if (shear) {
            p.shear = shear;
        }
        return true;
    };

    const Parts& P = terrain.parts;
    prisms.reserve(2 + P.beds.size() + P.plates.size());

    // a part with cut holes (through: front and back face; blind: walls to its depth + a floor). A stepped
    // hole (rim steps, see ribs.funnel): the front face is cut by its outermost step, every step has walls
    // from the depth of the step around it to its own depth and a terrace (floor) between its ring and the
    // next one
    const auto holed = [&](int kind, const HoledPart& part) {
        if (part.rings.empty()) {
            return;
        }
        const std::vector<terrain::Hole>& cuts = part.holes;
        const double D = part.depth;
        const auto cut = [&](const terrain::Hole& h) {
            return h.through ? D : std::min(D, h.depth ? *h.depth : D);
        };
        Rings front, back;
        std::vector<Wall> walls;
        std::vector<Floor> floors;
        size_t through = 0, stepCount = 0;
        for (const terrain::Hole& h : cuts) {
            through += h.through ? 1 : 0;
            stepCount += 1 + (h.rim ? h.rim->size() : 0);
        }
        front.reserve(part.rings.size() + cuts.size());
        front = part.rings;
        walls.reserve(part.rings.size() + stepCount);
        for (const Ring& ring : part.rings) {
            walls.push_back({ring, 0, D});
        }
        floors.reserve(stepCount);
        back.reserve(part.rings.size() + through);
        back = part.rings;
        for (const terrain::Hole& h : cuts) {
            if (h.through) {
                back.push_back(h.ring);
            }
        }
        struct Step {
            const Ring* ring;
            double to;
        };
        std::vector<Step> steps;
        for (const terrain::Hole& h : cuts) {
            steps.clear();
            if (h.rim) {
                for (const RimStep& s : *h.rim) {
                    steps.push_back({&s.ring, std::min(D, s.depth)});
                }
            }
            steps.push_back({&h.ring, cut(h)});
            front.push_back(*steps[0].ring);
            for (size_t k = 0; k < steps.size(); k++) {
                const Step& s = steps[k];
                const double from = k ? steps[k - 1].to : 0;
                if (s.to > from) {
                    walls.push_back({*s.ring, from, s.to});
                }
                if (k < steps.size() - 1) {
                    Floor& f = floors.emplace_back();
                    f.rings.reserve(2);
                    f.rings.push_back(*s.ring);
                    f.rings.push_back(*steps[k + 1].ring);
                    f.depth = s.to;
                } else if (!h.through && s.to < D) {
                    Floor& f = floors.emplace_back();
                    f.rings.push_back(*s.ring);
                    f.depth = s.to;
                }
            }
        }
        std::stable_sort(floors.begin(), floors.end(),
                         [](const Floor& a, const Floor& b) { return b.depth < a.depth; });
        add(kind, part.z, D, std::move(front), std::move(back), {0, 0, 1}, std::nullopt, part.relief,
            std::move(walls), std::move(floors), std::nullopt, std::nullopt);
    };
    holed(KIND.RECESS, P.recess);
    holed(KIND.BODY, P.body);
    // (a bed lies in front of the body, if only a little: drawn after it - the painter's order groups depths
    // in steps of 3)
    const double bedSort = P.body.z - 3;
    for (const Bed& b : P.beds) {
        add(KIND.BODY, b.z, b.depth, b.rings, std::nullopt, {0, 0, 1}, std::nullopt, b.relief, std::nullopt,
            {}, std::min(b.z, bedSort), std::nullopt);
    }
    const double toneK = opts.tone;
    for (const Plate& p : P.plates) {
        Rings rings; // (a body plate has holes around the openings)
        rings.reserve(1 + p.holes.size());
        rings.push_back(p.ring);
        rings.insert(rings.end(), p.holes.begin(), p.holes.end());
        const bool added = add(PLATE_KIND[p.kind], p.z, p.depth, std::move(rings), std::nullopt, p.normal,
                               p.topY, p.relief, std::nullopt, {}, p.sortZ, p.shear);
        const double ta = TONE[p.kind] * toneK;
        if (truthy(ta) && added) {
            prisms.back().tone = jsm::round(toneOf(p) * ta * 1000) / 1000;
        }
    }
    // VOLUMES (renderer step 2b): the outlines of the rounded masses, filled with the nonzero rule (outlines
    // clockwise, holes reversed). The body: its rings less its tafoni and windows (not the grooves), plus the
    // cap plates - the body does not round off under the cap, the struts run on into it. The recess: its
    // rings less its through holes.
    const auto holeOut = [](const terrain::Hole& h) -> const Ring& {
        return h.rim && !h.rim->empty() ? (*h.rim)[0].ring : h.ring;
    };
    if (!P.body.rings.empty()) {
        Volume& v = volumes.emplace_back();
        v.kind = KIND.BODY;
        v.rings.reserve(P.body.rings.size() + P.body.holes.size() + P.plates.size());
        v.rings = P.body.rings;
        for (const terrain::Hole& h : P.body.holes) {
            if (h.kind == HoleKind::Hole) {
                v.rings.push_back(holeOut(h));
            }
        }
        for (const Plate& p : P.plates) {
            if (p.kind == PlateKind::Cap || p.kind == PlateKind::CapLow) {
                v.rings.push_back(p.ring);
            }
        }
    }
    if (!P.recess.rings.empty()) {
        Volume& v = volumes.emplace_back();
        v.kind = KIND.RECESS;
        v.rings.reserve(P.recess.rings.size() + P.recess.holes.size());
        v.rings = P.recess.rings;
        for (const terrain::Hole& h : P.recess.holes) {
            if (h.through) {
                v.rings.push_back(holeOut(h));
            }
        }
    }
    // HOLES (renderer step 2d): the openings of the rounded masses with the width of their funnels
    const std::optional<HoleDepth>& HD = opts.holeDepth;
    if (HD) {
        const std::pair<int, const HoledPart*> masses[] = {{KIND.BODY, &P.body}, {KIND.RECESS, &P.recess}};
        for (const auto& [kind, part] : masses) {
            if (part->rings.empty()) {
                continue;
            }
            for (const terrain::Hole& h : part->holes) {
                if (h.kind != HoleKind::Hole) {
                    continue;
                }
                const Ring& ring = holeOut(h);
                double per = 0;
                for (size_t i = 0, n = ring.size(); i < n; i += 2) {
                    per += jsm::hypot(ring[(i + 2) % n] - ring[i], ring[(i + 3) % n] - ring[i + 1]);
                }
                const double rin = per > 0 ? 2 * std::abs(core::ringArea(ring)) / per : 0;
                S.holes.push_back({kind, ring, std::max(HD->min, std::min(HD->max, HD->width * rin)),
                                   truthy(part->z) ? part->z : 0, truthy(part->depth) ? part->depth : 0});
            }
        }
    }
    // painter's order: far -> near; parts at (almost) the same depth: lower ones first, so an upper
    // plate's overhanging lip is drawn over the top face of the plate below it
    // (sortZ = z unless a part asks to be drawn elsewhere: a raised plate lies on the top face of a nearer
    // plate)
    std::stable_sort(prisms.begin(), prisms.end(), [](const Prism& a, const Prism& b) {
        const double byDepth = jsm::round(b.sortZ / 3) - jsm::round(a.sortZ / 3);
        return (truthy(byDepth) ? byDepth : b.sortY - a.sortY) < 0;
    });
    // (a parameter the description does not carry counts as its default: plates and ribs)
    const std::optional<double> capPlates = terrain.source.param("capPlates");
    const std::optional<double> ribGaps = terrain.source.param("ribGaps"),
                                ribStyle = terrain.source.param("ribStyle");
    const bool plated = !capPlates || *capPlates >= 0.5;
    const bool ribbed = (!ribGaps || *ribGaps >= 0.5) && (!ribStyle || *ribStyle >= 0.5);
    double zMin = INF, zMax = -INF, reliefMax = 0;
    for (const Prism& p : prisms) {
        zMin = std::min(zMin, p.z);
        zMax = std::max(zMax, p.z + p.depth);
        reliefMax = std::max(reliefMax, p.relief);
    }
    // the sky light; the light seen through the holes has its colour unless the hole depth has one of its own
    const std::optional<Sky>& sky = opts.sky;
    std::optional<HoleDepth> holeDepth = opts.holeDepth;
    if (holeDepth && !holeDepth->colour) {
        holeDepth->colour = sky ? sky->colour : SKY.colour;
    }
    S.proj = proj;
    S.light = L;
    S.ambient = opts.ambient;
    S.diffuse = opts.diffuse;
    S.shadow = opts.shadow;
    S.bounce = opts.bounce;
    S.toon = opts.toon;
    S.sky = sky;
    S.style.reliefScale = opts.reliefScale;
    S.style.aoLarge = opts.aoLarge;
    S.style.ink = opts.ink;
    S.style.volume = opts.volume;
    // (SHINGLES_RIBS laid over SHINGLES names every member: it is the whole table)
    S.style.shingles = opts.shingles ? *opts.shingles
                       : plated      ? std::optional<Shingles>(ribbed ? SHINGLES_RIBS : SHINGLES)
                                     : std::nullopt;
    S.style.holeDepth = holeDepth;
    S.zMin = zMin;
    S.zMax = zMax;
    S.reliefMax = reliefMax;
    S.world = terrain.world;
    S.toned =
        std::any_of(prisms.begin(), prisms.end(), [](const Prism& p) { return p.tone && truthy(*p.tone); });
    S.ribAngle = P.body.ribAngle; // (-50 when the description does not say: the default of Body::ribAngle)
    return S;
}
} // namespace riot::terrain::scene
