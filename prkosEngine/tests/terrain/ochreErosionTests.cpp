// The weathering of the OchreV1 look over the seeds 0..19 of the specification's test world: the peeled
// patches of the body (plates::OchrePeelTable, Parts::peels) and what the painter makes of them.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/merge.hpp"
#include "prkos/procgen/terrain/plates.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace prkos::terrain;

namespace {
constexpr double perM = visual::unitsPerMetre;
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
/// The specification's test world (section 9 A): 2400 x 1440 units, two walk curves and a gallery floor.
layout::Layout layoutOf(std::uint32_t seed) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    return layout::generate(curves, p);
}
BuildOptions ochre() {
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.worldOriginM = {-130, 40}; // (somewhere in a level, also left of its origin)
    o.surfaceIds = {11, 22, 33};
    return o;
}

// distance of (x, y) to the outline of r
double toOutline(const Ring& r, double x, double y) {
    double d = std::numeric_limits<double>::infinity();
    const std::size_t n = r.size() / 2;
    for (std::size_t i = 0; i < n; i++) {
        const double ax = r[2 * i], ay = r[2 * i + 1], bx = r[2 * ((i + 1) % n)],
                     by = r[2 * ((i + 1) % n) + 1];
        const double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
        const double t = l > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l, 0.0, 1.0) : 0;
        d = std::min(d, std::hypot(x - ax - t * dx, y - ay - t * dy));
    }
    return d;
}
// the least distance between the outlines of two rings (a vertex of one of them is nearest), 0 when one
// reaches into the other
double between(const Ring& a, const Ring& b) {
    double d = std::numeric_limits<double>::infinity();
    for (int pass = 0; pass < 2; pass++) {
        const Ring& p = pass ? b : a;
        const Ring& q = pass ? a : b;
        for (std::size_t i = 0; i + 1 < p.size(); i += 2) {
            if (core::pointInRings({q}, p[i], p[i + 1])) {
                return 0;
            }
            d = std::min(d, toOutline(q, p[i], p[i + 1]));
        }
    }
    return d;
}
double across(const Ring& r) {
    double best = 0;
    for (std::size_t i = 0; i < r.size(); i += 2) {
        for (std::size_t j = i + 2; j < r.size(); j += 2) {
            best = std::max(best, std::hypot(r[j] - r[i], r[j + 1] - r[i + 1]));
        }
    }
    return best;
}
const Ring& outline(const Hole& h) {
    return h.rim && !h.rim->empty() ? (*h.rim)[0].ring : h.ring;
}
// square metres of the body's front face: its rings less its openings
double frontAreaM2(const Description& d) {
    double a = 0;
    for (const Ring& r : d.parts.body.rings) {
        a += core::ringArea(r);
    }
    for (const Hole& h : d.parts.body.holes) {
        a -= std::abs(core::ringArea(outline(h)));
    }
    return a / (perM * perM);
}

// ---- the peeled patches over the seeds 0..19, and what Legacy keeps
void patches() {
    int count = 0;
    double area = 0, small = 0;
    for (std::uint32_t s = 0; s < 20; s++) {
        const layout::Layout L = layoutOf(s);
        const Description legacy = build(L), d = build(L, ochre());
        const std::string seed = "seed " + std::to_string(s) + ": ";
        check(legacy.parts.peels.empty() && toJson(legacy).find("\"peels\"") == std::string::npos,
              seed + "Legacy has no peeled patches and writes none");
        check(d.collision.rings == legacy.collision.rings && d.walkable.lines == legacy.walkable.lines,
              seed + "collision and walk lines are those of Legacy");
        area += frontAreaM2(d);
        for (const Peel& p : d.parts.peels) {
            count++;
            const double size = across(p.ring) / perM;
            small += size < 1.5 ? 1 : 0;
            check(size >= 0.5 && size <= 4, seed + "a patch is 0.5 to 4 m across: " + std::to_string(size));
            check(core::ringArea(p.ring) > 0, seed + "a patch's outline is clockwise");
            check(p.lip >= -140 && p.lip <= -40, seed + "the sharp edge faces up: " + std::to_string(p.lip));
            double clear = std::numeric_limits<double>::infinity();
            for (const Hole& h : d.parts.body.holes) {
                clear = std::min(clear, between(p.ring, outline(h)));
            }
            check(clear >= 0.25 * perM,
                  seed + "a patch keeps 0.25 m off every opening: " + std::to_string(clear));
            for (const Plate& q : d.parts.plates) {
                if (q.kind == PlateKind::Cap || q.kind == PlateKind::CapLow ||
                    q.kind == PlateKind::CapRaised) {
                    check(between(p.ring, q.ring) > 0, seed + "no patch lies on a walk plate");
                }
            }
            for (const Peel& other : d.parts.peels) {
                check(&other == &p || between(p.ring, other.ring) > 0, seed + "two patches do not overlap");
            }
        }
    }
    const double density = 100 * count / area;
    std::printf("peeled patches: %d on %.0f m2 of front face, %.2f per 100 m2, %.0f %% under 1.5 m\n", count,
                area, density, 100 * small / std::max(1, count));
    check(density >= 1 && density <= 3, "1 to 3 patches per 100 m2: " + std::to_string(density));
    check(small * 2 > count, "most patches are small");
}

// ---- the description: determinism, JSON, merge
void description() {
    const layout::Layout L = layoutOf(3);
    const Description d = build(L, ochre());
    check(!d.parts.peels.empty(), "the terrain has peeled patches");
    check(toJson(d) == toJson(build(L, ochre())), "the same input gives the same bytes");
    const Description back = fromJson(toJson(d));
    check(back.parts.peels == d.parts.peels, "the JSON form keeps the patches");
    check(toJson(back) == toJson(d), "and writes them back as read");
    // a patch moves with its piece; the patches of the pieces follow each other
    const Description other = build(layoutOf(4), ochre());
    const std::array<Placed, 2> pieces{{{&d, 0, 120}, {&other, 2400, 120}}};
    const Description joined = merge(pieces, {4800, 1560, 1440});
    check(joined.parts.peels.size() == d.parts.peels.size() + other.parts.peels.size(),
          "the merge keeps every patch");
    bool moved = true;
    for (std::size_t k = 0; k < joined.parts.peels.size() && moved; k++) {
        const bool first = k < d.parts.peels.size();
        const Peel& from = first ? d.parts.peels[k] : other.parts.peels[k - d.parts.peels.size()];
        const Peel& to = joined.parts.peels[k];
        moved = to.lip == from.lip && to.cellI == from.cellI && to.cellJ == from.cellJ &&
                to.ring.size() == from.ring.size();
        for (std::size_t i = 0; i < to.ring.size() && moved; i += 2) {
            moved = to.ring[i] == core::r2(from.ring[i] + (first ? 0 : 2400)) &&
                    to.ring[i + 1] == core::r2(from.ring[i + 1] + 120);
        }
    }
    check(moved, "a patch moves with its piece");
}
} // namespace

int main() {
    patches();
    description();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre erosion: ok");
    return 0;
}
