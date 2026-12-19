// The cap of the OchreV1 look (plates::OchreCap) over the seeds 0..19, seen from the level's default angle:
// the joints of the lower beds keep off the cap's joints, no raised plate near the start or the end of a jump
// and no plate under one above its take-off plane, the fills behind the joints only on rock and drawn behind
// the plates in front of them; collision and walk lines as in Legacy, which has none of it.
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
bool overlaps(const Box& a, const Box& b) {
    return a[0] <= b[2] && a[2] >= b[0] && a[1] <= b[3] && a[3] >= b[1];
}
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
bool isFill(const Plate& p) {
    return p.kind == PlateKind::BodyPlate && p.surf >= 0;
}
// the vertical extent of ring r at x: false where it does not reach x
bool spanAt(const Ring& r, double x, double& top, double& bot) {
    top = std::numeric_limits<double>::infinity();
    bot = -top;
    const std::size_t n = r.size() / 2;
    for (std::size_t i = 0; i < n; i++) {
        const double ax = r[2 * i], ay = r[2 * i + 1], bx = r[2 * ((i + 1) % n)],
                     by = r[2 * ((i + 1) % n) + 1];
        if ((ax <= x && x < bx) || (bx <= x && x < ax)) {
            const double y = ay + (by - ay) * (x - ax) / (bx - ax);
            top = std::min(top, y);
            bot = std::max(bot, y);
        }
    }
    return bot >= top;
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

// the highest point (smallest y) of the walk lines over [x0, x1] within 30 of y, interpolated at the ends
double highestWalk(const Description& d, double x0, double x1, double y) {
    double high = std::numeric_limits<double>::infinity();
    for (const Polyline& w : d.walkable.lines) {
        for (std::size_t i = 0; i + 3 < w.size(); i += 2) {
            const double ax = w[i], ay = w[i + 1], bx = w[i + 2], by = w[i + 3];
            const double lo = std::max(x0, std::min(ax, bx)), hi = std::min(x1, std::max(ax, bx));
            if (lo > hi) {
                continue;
            }
            for (const double x : {lo, hi}) {
                const double v = bx != ax ? ay + (by - ay) * (x - ax) / (bx - ax) : std::min(ay, by);
                if (std::abs(v - y) < 30) {
                    high = std::min(high, v);
                }
            }
        }
    }
    return high;
}

// Under the start and the end of every jump: no raised plate within jumpClearM, and the cap plate there does
// not reach above its take-off plane (its top face's back edge at most dT / 2 above the highest point of the
// walk lines over it and 2 beyond, the reach of a jump's end, as everywhere on the cap).
void jumps(const Description& d, int seed, double py) {
    const double clear = plates::OCHRE_CAP.jumpClearM * 24, dTmax = 16 * 1.08;
    for (const Polyline& w : d.walkable.lines) {
        for (const std::size_t e : {std::size_t{0}, w.size() - 2}) {
            const double xe = w[e], ye = w[e + 1];
            const std::string at =
                "seed " + std::to_string(seed) + " jump at " + std::to_string(xe) + ", " + std::to_string(ye);
            for (const Plate& p : d.parts.plates) {
                const Box b = core::ringBBox(p.ring);
                if (p.kind == PlateKind::CapRaised) {
                    check(!(b[0] < xe + clear - 0.01 && b[2] > xe - clear + 0.01 && std::abs(b[3] - ye) < 20),
                          at + ": no raised plate within " + std::to_string(clear));
                }
                if (p.kind != PlateKind::Cap || xe < b[0] - 2 || xe > b[2] + 2 || std::abs(b[1] - ye) > 30) {
                    continue;
                }
                const double rise = highestWalk(d, b[0] - 2, b[2] + 2, b[1]) - (b[1] - p.depth * py);
                check(rise <= dTmax / 2 + plates::BEDS.jitterY + 0.5,
                      at + ": the plate under it rises " + std::to_string(rise) + " above the walk line");
            }
        }
    }
}

// The fills: on rock (the collision under their lower part) and one draw group behind every plate of their
// surface's cap and beds that they overlap.
void fills(const Description& d, int seed, int& count) {
    const Collider rock(d);
    for (const Plate& f : d.parts.plates) {
        if (!isFill(f)) {
            continue;
        }
        count++;
        const Box fb = core::ringBBox(f.ring);
        const double x = (fb[0] + fb[2]) / 2;
        double top = 0, bot = 0;
        const std::string at = "seed " + std::to_string(seed) + " fill at x " + std::to_string(x);
        check(spanAt(f.ring, x, top, bot) && rock.solid(x, std::max(top + 2, bot - 3)), at + ": on rock");
        check(f.sortZ.has_value() && f.z > -1e9, at + ": has its draw depth");
        for (const Plate& q : d.parts.plates) {
            if (q.surf != f.surf || (q.kind != PlateKind::Cap && q.kind != PlateKind::CapLow) ||
                !overlaps(core::ringBBox(q.ring), fb)) {
                continue;
            }
            const double qz = q.sortZ.value_or(q.z);
            check(std::round(*f.sortZ / 3) > std::round(qz / 3),
                  at + ": drawn before the plates in front of it");
            check(f.z > q.z - 1e-9 || f.z > qz, at + ": lies behind them");
        }
    }
}

void harness() {
    const double py = RISE;
    int measured = 0, count = 0;
    for (std::uint32_t s = 0; s < 20; s++) {
        const layout::Layout L = layoutOf(s);
        const Description legacy = build(L, optionsOf(false)), ochre = build(L, optionsOf(true));
        const int seed = static_cast<int>(s);
        check(legacy.collision.rings == ochre.collision.rings &&
                  legacy.walkable.lines == ochre.walkable.lines,
              "seed " + std::to_string(s) + ": collision and walk lines are the same in both looks");
        check(std::ranges::none_of(legacy.parts.plates, isFill),
              "seed " + std::to_string(s) + ": Legacy has no fills");
        stagger(ochre, seed, measured);
        jumps(ochre, seed, py);
        fills(ochre, seed, count);
    }
    check(measured >= 150, "lower joints measured against the cap: " + std::to_string(measured));
    check(count >= 200, "fills: " + std::to_string(count));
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
