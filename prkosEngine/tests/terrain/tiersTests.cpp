// Checks the TIERS rule of the terrain generator (layout.hpp): a wall higher than TIERS.minDrop is a
// staircase of cliffs with walkable benches between them, its top edge where the curve has it, its
// benches within the room in front of it and never over another curve; a lower wall, or a curve that
// sets `tiers` 0, stays one cliff; a curve's tiers are its own.
//
//     terrain_tiers_tests
//
// Mesas 25, 60 and 120 m tall (24 units per metre) with free ends, a canyon between two tall walls of
// one curve and a level high above another, each on several seeds; only the layout is built, and one
// terrain description for the walkable lines on the benches. The golden case tall_mesas_s37 pins the
// output bit for bit; this test pins the rule, whatever the details.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace prkos::terrain;

namespace {
int failures = 0;
void check(bool condition, const std::string& what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
std::string num(double v) {
    return std::to_string(std::lround(v));
}

/// A mesa `metres` tall whose free ends have all the room their benches need.
struct Mesa {
    layout::Params params;
    double drop, xa, xb; ///< the height of its walls; the ends of the drawn curve
    std::vector<layout::Curve> curves;
};
Mesa mesa(double metres, std::uint32_t seed) {
    Mesa m;
    m.drop = metres * 24;
    const double margin = layout::tierReach(m.drop) + layout::TIERS.edge + 60;
    m.xa = std::round(margin);
    m.xb = m.xa + 1200;
    m.params.seed = seed;
    m.params.width = m.xb + margin;
    m.params.height = m.drop + 400;
    m.params.ground = m.params.height - 128;
    const double top = m.params.ground - m.drop;
    m.curves = {{{m.xa, top}, {m.xa + 400, top - 15}, {m.xa + 800, top + 10}, {m.xb, top}}};
    return m;
}

/// The cliffs of a surface beyond x (side +1) or before it (side -1), from the top edge outwards.
std::vector<layout::Cliff> wall(const layout::Surface& S, double x, int side) {
    std::vector<layout::Cliff> out;
    for (const layout::Cliff& c : S.cliffs) {
        if ((c.xm - x) * side >= -3) {
            out.push_back(c);
        }
    }
    std::ranges::sort(out, [&](const auto& a, const auto& b) { return a.xm * side < b.xm * side; });
    return out;
}

/// The staircase of a wall: its tiers at most 2 x TIERS.h[1] high and as many as its height needs, adding
/// up to it; its benches at least TIERS.minDepth deep and flat.
void staircase(const layout::Surface& S, const std::vector<layout::Cliff>& cliffs, double drop, int side,
               const std::string& run) {
    check(cliffs.size() >= 2, run + "the wall is a staircase (" + num(double(cliffs.size())) + " cliffs)");
    double sum = 0;
    for (size_t i = 0; i < cliffs.size(); i++) {
        const layout::Cliff& c = cliffs[i];
        const double h = c.yLow - c.yHigh;
        sum += h;
        check(h <= 2 * layout::TIERS.h[1], run + "a tier is at most 2 x TIERS.h[1] high (" + num(h) + ")");
        if (i + 1 < cliffs.size()) { // the bench between this cliff and the next one
            const double a = std::min(c.xm, cliffs[i + 1].xm), b = std::max(c.xm, cliffs[i + 1].xm);
            check(b - a >= layout::TIERS.minDepth - 2,
                  run + "a bench is at least TIERS.minDepth deep (" + num(b - a) + ")");
            bool flat = true;
            for (int k = int(a) + 4; k <= int(b) - 3; k++) {
                flat = flat && std::abs(S.topF[size_t(k)] - c.yLow) < 1;
            }
            check(flat, run + "a bench is flat, at the foot of the cliff above it");
        }
    }
    check(std::abs(sum - drop) < 2,
          run + "the tiers add up to the wall (" + num(sum) + " of " + num(drop) + ")");
    check(cliffs.size() >= size_t(std::ceil(drop / (2 * layout::TIERS.h[1]))),
          run + "the wall has as many tiers as its height needs");
    (void)side;
}
} // namespace

int main() {
    const std::vector<std::uint32_t> seeds{5, 11, 37, 101};

    // ---- mesas with free ends
    for (const double metres : {25.0, 60.0, 120.0}) {
        for (const std::uint32_t seed : seeds) {
            if ((metres > 100 && seed != 37) || (metres > 50 && seed == 5)) {
                continue; // the tall ones on fewer seeds: each takes a second
            }
            const Mesa m = mesa(metres, seed);
            const std::string run = "mesa " + num(metres) + " m, seed " + num(seed) + ": ";
            const layout::Layout L = layout::generate(m.curves, m.params);
            const layout::Surface& S = L.surfs.at(0);
            const double top = m.params.ground - m.drop;
            check(std::abs(S.topC[size_t(m.xa)] - top) < 1 && std::abs(S.topC[size_t(m.xb)] - top) < 1,
                  run + "the top edge stays where the curve has it");
            check(L.curves.at(0).front().x == m.xa && L.curves.at(0).back().x == m.xb,
                  run + "the layout keeps the drawn curve");
            const double reach = layout::tierReach(m.drop);
            check(S.x1 > m.xb + layout::TIERS.minDepth && S.x1 <= m.xb + reach + 1 &&
                      S.x0 < m.xa - layout::TIERS.minDepth && S.x0 >= m.xa - reach - 1,
                  run + "the benches reach out from the free ends, at most tierReach");
            staircase(S, wall(S, m.xb, 1), m.drop, 1, run + "right: ");
            staircase(S, wall(S, m.xa, -1), m.drop, -1, run + "left: ");

            if (metres > 30) {
                continue;
            }
            // tiers 0: one cliff at each end, as drawn
            std::vector<layout::CurveParams> own(1);
            own[0].tiers = 0;
            const layout::Layout one = layout::generate(m.curves, m.params, own);
            const layout::Surface& O = one.surfs.at(0);
            check(O.x0 == m.xa && O.x1 == m.xb && O.cliffs.size() == 2,
                  run + "tiers 0: one cliff at each end (" + num(double(O.cliffs.size())) + ")");
            // tiers 0.5: shallower benches
            own[0].tiers = 0.5;
            const layout::Layout half = layout::generate(m.curves, m.params, own);
            check(half.surfs.at(0).x1 - m.xb < S.x1 - m.xb &&
                      half.surfs.at(0).x1 - m.xb <= layout::tierReach(m.drop, 0.5) + 1,
                  run + "tiers 0.5: shallower benches");
        }
    }

    // ---- a wall below TIERS.minDrop stays one cliff, the layout exactly as with tiers 0
    for (const std::uint32_t seed : seeds) {
        const Mesa m = mesa(layout::TIERS.minDrop / 24 - 0.5, seed);
        std::vector<layout::CurveParams> own(1);
        own[0].tiers = 0;
        const layout::Layout a = layout::generate(m.curves, m.params),
                             b = layout::generate(m.curves, m.params, own);
        check(a.surfs.at(0).topC == b.surfs.at(0).topC && a.plates.size() == b.plates.size() &&
                  a.voids.size() == b.voids.size(),
              "seed " + num(seed) + ": a wall just below TIERS.minDrop stays one cliff");
    }

    // ---- little room: another curve in front of the free end
    for (const std::uint32_t seed : seeds) {
        Mesa m = mesa(40, seed);
        const double gap = 300;
        m.curves.push_back({{m.xb + gap, m.params.ground - 30}, {m.params.width - 10, m.params.ground - 40}});
        const layout::Layout L = layout::generate(m.curves, m.params);
        const layout::Surface& S = L.surfs.at(0);
        const std::string run = "little room, seed " + num(seed) + ": ";
        check(S.x1 > m.xb && S.x1 <= m.xb + layout::TIERS.room * gap + 0.5,
              run + "the benches take at most TIERS.room of the ground in front of the end (" +
                  num(S.x1 - m.xb) + ")");
        const auto cliffs = wall(S, m.xb, 1);
        for (size_t i = 0; i + 1 < cliffs.size(); i++) {
            check(cliffs[i + 1].xm - cliffs[i].xm >= layout::TIERS.minDepth - 2,
                  run + "no bench narrower than TIERS.minDepth");
        }
    }

    // ---- a canyon across: two tall walls of one curve facing each other
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 2400;
        p.height = 1300;
        p.ground = 1200;
        const double top = 300, floor = 1130, x1 = 1000, x2 = 1400; // the canyon floor: x1..x2
        const std::vector<layout::Curve> curves{{{40, top},
                                                 {500, top - 10},
                                                 {x1 - 30, top},
                                                 {x1, floor},
                                                 {x2, floor},
                                                 {x2 + 30, top + 5},
                                                 {2360, top}}};
        const layout::Layout L = layout::generate(curves, p);
        const layout::Surface& S = L.surfs.at(0);
        const std::string run = "canyon, seed " + num(seed) + ": ";
        std::vector<layout::Cliff> left, right;
        for (const layout::Cliff& c : S.cliffs) { // the walls of the canyon, not the ends of the curve
            if (c.xm > x1 - 400 && c.xm < x2 + 400) {
                (c.xm < (x1 + x2) / 2 ? left : right).push_back(c);
            }
        }
        std::ranges::sort(left, {}, &layout::Cliff::xm);
        std::ranges::sort(right, [](const auto& a, const auto& b) { return a.xm > b.xm; });
        staircase(S, left, floor - top, 1, run + "left wall: ");
        staircase(S, right, floor - top - 5, -1, run + "right wall: ");
        int open = 0;
        for (int i = int(x1); i <= int(x2); i++) {
            open += std::abs(S.topF[size_t(i)] - floor) < 2;
        }
        check(open >= 0.1 * (x2 - x1), run + "the canyon keeps a floor (" + num(open) + " columns)");
    }

    // ---- a level high above another: its ends lie over the lower curve and get no benches
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 2000;
        p.height = 1300;
        p.ground = 1200;
        const std::vector<layout::Curve> curves{{{500, 400}, {1000, 390}, {1500, 400}},
                                                {{100, 1128}, {1000, 1120}, {1900, 1128}}};
        const layout::Layout L = layout::generate(curves, p);
        check(L.surfs.at(0).x0 == 500 && L.surfs.at(0).x1 == 1500 && L.surfs.at(1).x0 == 100 &&
                  L.surfs.at(1).x1 == 1900,
              "upper level, seed " + num(seed) + ": no benches over or under another curve");
    }

    // ---- a curve's tiers are its own: another curve's value leaves them as they are
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 3200;
        p.height = 1300;
        p.ground = 1200;
        const std::vector<layout::Curve> curves{{{500, 500}, {1000, 490}, {1300, 500}},
                                                {{1900, 480}, {2300, 470}, {2700, 480}}};
        std::vector<layout::CurveParams> own(2);
        own[1].tiers = 0.5;
        const layout::Layout a = layout::generate(curves, p), b = layout::generate(curves, p, own);
        check(a.surfs.at(0).topC == b.surfs.at(0).topC && a.surfs.at(1).topC != b.surfs.at(1).topC,
              "seed " + num(seed) + ": the tiers of one curve do not move those of another");
    }

    // ---- the benches are walkable: a walkable line on every bench of a 25 m mesa
    {
        const Mesa m = mesa(25, 37);
        const layout::Layout L = layout::generate(m.curves, m.params);
        const Description terrain = build(L);
        const layout::Surface& S = L.surfs.at(0);
        for (const int side : {-1, 1}) {
            const auto cliffs = wall(S, side > 0 ? m.xb : m.xa, side);
            for (size_t i = 0; i + 1 < cliffs.size(); i++) {
                const double x = (cliffs[i].xm + cliffs[i + 1].xm) / 2, y = cliffs[i].yLow;
                bool walkable = false;
                for (const Polyline& line : terrain.walkable.lines) {
                    for (size_t k = 0; k + 3 < line.size(); k += 2) {
                        const double xa = line[k], ya = line[k + 1], xb = line[k + 2], yb = line[k + 3];
                        if (x >= std::min(xa, xb) && x <= std::max(xa, xb)) {
                            const double t = xb == xa ? 0 : (x - xa) / (xb - xa);
                            walkable = walkable || std::abs(ya + t * (yb - ya) - y) < 24;
                        }
                    }
                }
                check(walkable, "25 m mesa: a walkable line on the bench at x " + num(x));
            }
        }
    }

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain tiers: all checks passed");
    return 0;
}
