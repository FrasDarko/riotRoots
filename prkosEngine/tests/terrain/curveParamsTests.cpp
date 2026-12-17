// Checks the parameters a curve sets for the rock under it (layout::CurveParams in layout.hpp): they
// shape that curve's coves, arches and legs, and only those - the other curves keep theirs exactly, and a
// curve that sets nothing leaves the terrain exactly as it was.
//
//     terrain_curve_params_tests
//
// Two mesas side by side (curve 0 on the left, curve 1 on the right, each 10 m tall), several seeds; only
// the layout is built, and one terrain description to check that it carries the values.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"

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

constexpr double split = 875; // between the two mesas
const std::vector<layout::Curve> curves{{{100, 250}, {350, 235}, {750, 245}},
                                        {{1000, 240}, {1350, 230}, {1700, 250}}};

/// The coves, arches and legs of curve `si`, in the order of the voids.
std::vector<layout::Void> openings(const layout::Layout& L, int si) {
    std::vector<layout::Void> out;
    for (const layout::Void& v : L.voids) {
        if ((v.kind == layout::VoidKind::Under && v.si == si) ||
            (v.kind == layout::VoidKind::Arch && (v.cx < split) == (si == 0))) {
            out.push_back(v);
        }
    }
    return out;
}
bool same(const std::vector<layout::Void>& a, const std::vector<layout::Void>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i].kind != b[i].kind || a[i].cx != b[i].cx || a[i].cy != b[i].cy || a[i].rx != b[i].rx ||
            a[i].ry != b[i].ry || a[i].rot != b[i].rot || a[i].reach != b[i].reach) {
            return false;
        }
    }
    return true;
}
/// A large arch is wide and flat (at least 1.48 x archSize as wide as high), a leg round (at most 1.25).
bool isArch(const layout::Void& v) {
    return v.kind == layout::VoidKind::Arch && v.rx > 1.3 * v.ry;
}
int count(const std::vector<layout::Void>& voids, bool (*what)(const layout::Void&)) {
    int n = 0;
    for (const layout::Void& v : voids) {
        n += what(v) ? 1 : 0;
    }
    return n;
}
bool isLeg(const layout::Void& v) {
    return v.kind == layout::VoidKind::Arch && !isArch(v);
}
bool isCove(const layout::Void& v) {
    return v.kind == layout::VoidKind::Under;
}
/// The tafoni in the rock of curve `si`.
int tafoni(const layout::Layout& L, int si) {
    int n = 0;
    for (const layout::Void& v : L.voids) {
        n += v.kind == layout::VoidKind::Hole && layout::ownerAt(L, v.cx, v.cy) == si ? 1 : 0;
    }
    return n;
}
/// The holes of the body (tafoni and the gaps between its ribs) left or right of the split.
int bodyHoles(const Description& d, bool left) {
    int n = 0;
    for (const Hole& h : d.parts.body.holes) {
        n += !h.ring.empty() && (h.ring[0] < split) == left ? 1 : 0;
    }
    return n;
}
} // namespace

int main() {
    int arches0 = 0, ownArches = 0, legs0 = 0, ownLegs = 0, tafoni0 = 0, halfTafoni = 0;
    double reach0 = 0, ownReach = 0;
    for (const std::uint32_t seed : {5u, 11u, 37u, 101u}) {
        layout::Params params;
        params.seed = seed;
        const std::string run = "seed " + std::to_string(seed) + ": ";
        const layout::Layout base = layout::generate(curves, params);
        const auto left = openings(base, 0), right = openings(base, 1);
        check(!left.empty() && !right.empty(), run + "both mesas have coves or openings");
        const auto with = [&](const std::vector<layout::CurveParams>& own) {
            return layout::generate(curves, params, own);
        };

        // a curve that sets nothing changes nothing
        const layout::Layout unset = with({{}, {}});
        check(same(unset.voids, base.voids) && unset.stats.holes == base.stats.holes,
              run + "curves without values of their own leave the layout as it was");

        // a massive left mesa: no coves, arches or legs under it, the right one exactly as before
        const layout::Layout massive = with({{.arches = 0, .legs = 0, .undercut = 0}});
        check(openings(massive, 0).empty(), run + "the massive mesa has no coves, arches or legs");
        check(same(openings(massive, 1), right), run + "the other mesa keeps its coves, arches and legs");

        // three wide arches of its own, and no legs
        const layout::Layout arched = with({{.arches = 3, .archSize = 1.3, .legs = 0}});
        const auto archedLeft = openings(arched, 0);
        check(count(archedLeft, isArch) <= 3 && count(archedLeft, isLeg) == 0,
              run + "the mesa has at most its three arches and no legs");
        check(same(openings(arched, 1), right), run + "the other mesa keeps its own (arches)");
        arches0 += count(left, isArch);
        ownArches += count(archedLeft, isArch);

        // changing one curve's values does not re-roll the other's
        const layout::Layout fewer = with({{.arches = 2, .archSize = 1.3, .legs = 0}});
        check(same(openings(fewer, 1), right), run + "the other mesa keeps its own (two arches)");

        // fewer legs on the left (the terrain's density already fills it: there is room for about four;
        // the right one, with the arch, has hardly room for one)
        const layout::Layout legged = with({{.legs = 0.4}});
        check(same(openings(legged, 1), right), run + "the other mesa keeps its own (legs)");
        legs0 += count(left, isLeg);
        ownLegs += count(openings(legged, 0), isLeg);

        // no holes in the left mesa, half as far from open space in the right one: neither changes a
        // cove, arch or leg
        const layout::Layout holed = with({{.holes = 0}, {.holes = 0.5}});
        check(tafoni(holed, 0) == 0, run + "a mesa with holes 0 has no tafoni");
        check(tafoni(holed, 1) <= tafoni(base, 1), run + "a mesa with holes 0.5 has no more tafoni");
        check(same(openings(holed, 0), left) && same(openings(holed, 1), right),
              run + "the share of holes changes no cove, arch or leg");
        tafoni0 += tafoni(base, 0);
        halfTafoni += tafoni(holed, 1) - tafoni(base, 1);

        // deeper coves on the left
        const layout::Layout deep = with({{.undercut = 1.8}});
        check(same(openings(deep, 1), right), run + "the other mesa keeps its own (coves)");
        for (const layout::Void& v : left) {
            reach0 += isCove(v) ? v.reach : 0;
        }
        for (const layout::Void& v : openings(deep, 0)) {
            ownReach += isCove(v) ? v.reach : 0;
        }

        if (seed == 5) {
            // the frames of the body: no gaps between the ribs of a mesa with holes 0 either
            const Description open = build(base, previewOptions()), closed = build(holed, previewOptions());
            check(bodyHoles(open, true) > 0 && bodyHoles(closed, true) == 0,
                  run + "the body of a mesa with holes 0 has no holes (" +
                      std::to_string(bodyHoles(open, true)) + " -> " +
                      std::to_string(bodyHoles(closed, true)) + ")");
            check(bodyHoles(closed, false) <= bodyHoles(open, false),
                  run + "a mesa with holes 0.5 has no more holes in its body");

            // the terrain description carries the values, and only when a curve sets one
            const Description plain = build(base, previewOptions());
            check(plain.source.curveParams.empty() && toJson(plain).find("curveParams") == std::string::npos,
                  run + "a description without curve values has no curveParams");
            const Description d = fromJson(toJson(build(arched, previewOptions())));
            const std::vector<std::vector<Param>>& own = d.source.curveParams;
            check(own.size() == 2 && own[0].size() == 3 && own[1].empty(),
                  run + "the description holds the values of both curves");
            if (own.size() == 2 && own[0].size() == 3) {
                check(own[0][0].name == "arches" && own[0][0].value == 3 && own[0][1].name == "archSize" &&
                          own[0][1].value == 1.3 && own[0][2].name == "legs" && own[0][2].value == 0,
                      run + "the values read back as written");
            }
        }
    }
    std::printf("arches %d -> %d, legs %d -> %d, cove reach %.0f -> %.0f, tafoni %d -> 0, at 0.5 %+d\n",
                arches0, ownArches, legs0, ownLegs, reach0, ownReach, tafoni0, halfTafoni);
    check(tafoni0 > 0, "the mesas have tafoni of their own to take away");
    check(ownArches > arches0, "three arches of its own give a mesa more arches than its share");
    check(ownLegs > 0 && ownLegs * 2 < legs0, "legs 0.4 give a mesa fewer legs than the terrain's 1");
    check(ownReach > reach0 * 1.3, "undercut 1.8 gives a mesa deeper coves");
    if (failures > 0) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain curve params: a curve's own values shape its rock and leave the others' as they were");
    return 0;
}
