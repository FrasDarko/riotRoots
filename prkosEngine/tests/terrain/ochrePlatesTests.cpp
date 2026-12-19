// The cap of the OchreV1 look (plates::OchreCap) over the seeds 0..19, seen from the level's default angle:
// the joints of the lower beds keep off the cap's joints; collision and walk lines as in Legacy.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/plates.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace prkos::terrain;

namespace {
/// The level's default view, seen from 10 degrees (prkos::Perspective::rise).
constexpr double RISE = 0.17632698070846498;
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
layout::Layout layoutOf(std::uint32_t seed, double ribGaps = 1) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    p.ribGaps = ribGaps;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    return layout::generate(curves, p);
}
BuildOptions optionsOf(bool ochre) {
    BuildOptions o;
    if (ochre) {
        o.visual = VisualParamsV2{};
    }
    o.projection.py = RISE;
    return o;
}

using Box = std::array<double, 4>;
double width(const Plate& p) {
    const Box b = core::ringBBox(p.ring);
    return b[2] - b[0];
}
// distance of (x, y) to the outline of r
double distanceTo(const Ring& r, double x, double y) {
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
// The line two touching plates share (the vertices of each within tol of the other's outline), as the mean of
// its two lowest (bottom = true) or highest vertices; false when they share none.
bool sharedEnd(const Plate& a, const Plate& b, double tol, bool bottom, double& x, double& y) {
    const auto end = [&](const Ring& r, const Ring& other, double& ex, double& ey) {
        bool found = false;
        for (std::size_t i = 0; i < r.size(); i += 2) {
            if (distanceTo(other, r[i], r[i + 1]) <= tol &&
                (!found || (bottom ? r[i + 1] > ey : r[i + 1] < ey))) {
                ex = r[i];
                ey = r[i + 1];
                found = true;
            }
        }
        return found;
    };
    double xa = 0, ya = 0, xb = 0, yb = 0;
    if (!end(a.ring, b.ring, xa, ya) || !end(b.ring, a.ring, xb, yb)) {
        return false;
    }
    x = (xa + xb) / 2;
    y = (ya + yb) / 2;
    return true;
}
// the plates of one kind of every surface, left to right
std::map<int, std::vector<const Plate*>> bySurface(const Description& d, PlateKind kind) {
    std::map<int, std::vector<const Plate*>> out;
    for (const Plate& p : d.parts.plates) {
        if (p.kind == kind && p.surf >= 0) {
            out[p.surf].push_back(&p);
        }
    }
    for (auto& [si, v] : out) {
        std::ranges::stable_sort(v, {}, [](const Plate* p) { return core::ringBBox(p->ring)[0]; });
    }
    return out;
}
// Every joint of a lower bed right under the cap (two touching CapLow plates) keeps OCHRE_CAP.stagger of the
// shorter of the two cap plates from the cap's joints (where they meet at its bottom). Measured on the
// rings: the plates' widths stand in for their lengths and include the lean of their two end lines (up to 18
// each), hence the tolerance. (A cut at a change of support leaves a gap, not a joint: it is not measured.)
void stagger(const Description& d, int seed, int& measured) {
    const auto caps = bySurface(d, PlateKind::Cap);
    const auto lows = bySurface(d, PlateKind::CapLow);
    constexpr double tolerance = 0.15 * 2 * 18;
    for (const auto& [si, cs] : caps) {
        struct J {
            double x, y, len;
        };
        std::vector<J> upper;
        for (std::size_t i = 0; i + 1 < cs.size(); i++) {
            double x = 0, y = 0;
            if (sharedEnd(*cs[i], *cs[i + 1], 2.5, true, x, y)) {
                upper.push_back({x, y, std::min(width(*cs[i]), width(*cs[i + 1]))});
            }
        }
        const auto it = lows.find(si);
        if (it == lows.end()) {
            continue;
        }
        const std::vector<const Plate*>& ls = it->second;
        for (const Plate* a : ls) {
            for (const Plate* b : ls) {
                const Box A = core::ringBBox(a->ring), B = core::ringBBox(b->ring);
                if (a == b || B[0] < A[0] || B[0] > A[2] + 3 ||
                    std::min(A[3], B[3]) - std::max(A[1], B[1]) < 4) {
                    continue;
                }
                double x = 0, y = 0;
                if (!sharedEnd(*a, *b, 1.5, false, x, y)) {
                    continue;
                }
                double worst = std::numeric_limits<double>::infinity();
                const J* at = nullptr;
                for (const J& j : upper) {
                    const double e = std::abs(x - j.x) - plates::OCHRE_CAP.stagger * j.len;
                    if (std::abs(j.y - y) < 8 && e < worst) {
                        worst = e;
                        at = &j;
                    }
                }
                if (at) {
                    measured++;
                    check(worst >= -tolerance,
                          "seed " + std::to_string(seed) + ": the lower joint at x " + std::to_string(x) +
                              " lies " + std::to_string(std::abs(x - at->x)) +
                              " from the cap's joint above it, plates " + std::to_string(at->len) + " long");
                }
            }
        }
    }
}

void harness() {
    int measured = 0;
    for (std::uint32_t s = 0; s < 20; s++) {
        const layout::Layout L = layoutOf(s);
        const Description legacy = build(L, optionsOf(false)), ochre = build(L, optionsOf(true));
        const int seed = static_cast<int>(s);
        check(legacy.collision.rings == ochre.collision.rings &&
                  legacy.walkable.lines == ochre.walkable.lines,
              "seed " + std::to_string(s) + ": collision and walk lines are the same in both looks");
        stagger(ochre, seed, measured);
    }
    check(measured >= 150, "lower joints measured against the cap: " + std::to_string(measured));
}

// The look is chosen by visualV2Active alone: with the OchreV1 procedure asked for where it is not active
// (no rib gaps), the build is the Legacy one, plate for plate.
void legacy() {
    const layout::Layout L = layoutOf(7, 0);
    check(!visualV2Active(L.P, optionsOf(true).visual), "no rib gaps: OchreV1 is not active");
    check(toJson(build(L, optionsOf(true))) == toJson(build(L, optionsOf(false))),
          "an inactive OchreV1 builds the Legacy terrain");
}
} // namespace

int main() {
    harness();
    legacy();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre plates: ok");
    return 0;
}
