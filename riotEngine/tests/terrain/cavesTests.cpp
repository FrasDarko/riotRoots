// Checks the caves of the terrain generator (layout.hpp): a drop between two floors under one level
// opens a shaft from the upper passage down into the lower one (the gallery cap of SCALE is measured from
// the highest floor nearby), and a floor curve may give its gallery a passage, a ceiling and a back wall
// of its own (CurveParams clearance, hang, backOpen) without changing another gallery.
//
//     terrain_caves_tests
//
// A floor with a 22 m step under a level 60 m up, and two mesas side by side with a cave each, on
// several seeds; the layout is built, and the terrain description for the back walls.
#include "riot/procgen/terrain/build.hpp"
#include "riot/procgen/terrain/layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace riot::terrain;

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
/// The height of the passage of floor S at column i (NaN where it has no gallery).
double passage(const layout::Surface& S, int i) {
    return S.ceil.empty() ? NAN : S.topF[size_t(i)] - S.ceil[size_t(i)];
}
/// Whether two ceilings are the same, NaN (no gallery) included.
bool same(const std::vector<float>& a, const std::vector<float>& b) {
    return std::ranges::equal(a, b,
                              [](float u, float v) { return u == v || (std::isnan(u) && std::isnan(v)); });
}
/// The smallest x of a ring (x, y pairs).
double ringLeft(const Ring& r) {
    double x = INFINITY;
    for (size_t i = 0; i < r.size(); i += 2) {
        x = std::min(x, r[i]);
    }
    return x;
}
} // namespace

int main() {
    const std::vector<std::uint32_t> seeds{5, 11, 37, 101};

    // ---- a shaft: a step of 22 m in a cave floor under a level 60 m up
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 2000;
        p.height = 2000;
        p.ground = 1900;
        const double low = 1828, high = 1300, step = 955; // the floor: low left of the step, high right
        const std::vector<layout::Curve> curves{{{200, 460}, {1000, 450}, {1800, 460}},
                                                {{300, low}, {950, low}, {960, high}, {1700, high}}};
        const layout::Layout L = layout::generate(curves, p);
        const layout::Surface& S = L.surfs.at(1);
        const std::string run = "shaft, seed " + num(seed) + ": ";
        bool open = true;
        for (int i = int(step) - 40; i <= int(step) - 6; i++) {
            open = open && S.ceil[size_t(i)] < high - 48;
        }
        check(open, run + "next to the step the lower passage rises above the upper floor");
        double far = 0, upper = 0;
        for (int i = 320; i <= 400; i++) { // the shaft's ceiling falls off at 45 degrees: 528 wide
            far = std::max(far, passage(S, i));
        }
        for (int i = 1200; i <= 1500; i++) {
            upper = std::max(upper, passage(S, i));
        }
        check(far <= layout::GALLERY.maxH + 0.5 && far > layout::GALLERY.maxH - 0.5,
              run + "far from the step the lower passage is GALLERY.maxH high (" + num(far) + ")");
        check(upper <= layout::GALLERY.maxH + 0.5,
              run + "the upper passage is at most GALLERY.maxH high (" + num(upper) + ")");
    }

    // ---- caves of their own: two mesas, each over a cave whose floor is its own curve
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 3000;
        p.height = 1300;
        p.ground = 1200;
        const double split = 1500, floor = 1130;
        const std::vector<layout::Curve> curves{{{100, 900}, {700, 895}, {1300, 900}},
                                                {{200, floor}, {1200, floor}},
                                                {{1700, 900}, {2300, 895}, {2900, 900}},
                                                {{1800, floor}, {2800, floor}}};
        const std::string run = "caves, seed " + num(seed) + ": ";
        const auto median = [](const layout::Surface& S, int a, int b) {
            std::vector<double> v;
            for (int i = a; i <= b; i++) {
                v.push_back(passage(S, i));
            }
            std::ranges::sort(v);
            return v[v.size() / 2];
        };
        const layout::Layout base = layout::generate(curves, p);
        std::vector<layout::CurveParams> own(4);
        own[1].clearance = 60;
        own[1].hang = 1;
        const layout::Layout low = layout::generate(curves, p, own);
        own[1].clearance = 150;
        const layout::Layout high = layout::generate(curves, p, own);
        const double m0 = median(base.surfs[1], 400, 1000), m1 = median(low.surfs[1], 400, 1000),
                     m2 = median(high.surfs[1], 400, 1000);
        check(std::abs(m1 - 60) < 10 && std::abs(m2 - 150) < 10 && std::abs(m0 - 60) > 20,
              run + "the floor curve's clearance sets its passage (" + num(m0) + ", " + num(m1) + ", " +
                  num(m2) + ")");
        check(same(base.surfs[3].ceil, low.surfs[3].ceil) && same(low.surfs[3].ceil, high.surfs[3].ceil),
              run + "the other cave keeps its ceiling");
        const auto openingsRight = [&](const layout::Layout& L) {
            std::vector<double> xs;
            for (const layout::Void& v : L.openings) {
                if (v.cx > split) {
                    xs.push_back(v.cx);
                }
            }
            return xs;
        };
        check(openingsRight(low) == openingsRight(high),
              run + "the other cave keeps the openings of its back wall");
    }

    // ---- a closed cave: back wall openness 0 on one floor curve, the other cave keeps its pillars
    {
        layout::Params p;
        p.seed = 37;
        p.width = 3000;
        p.height = 1300;
        p.ground = 1200;
        const double split = 1500;
        const std::vector<layout::Curve> curves{{{100, 700}, {700, 695}, {1300, 700}},
                                                {{200, 1130}, {1200, 1130}},
                                                {{1700, 700}, {2300, 695}, {2900, 700}},
                                                {{1800, 1130}, {2800, 1130}}};
        std::vector<layout::CurveParams> own(4);
        own[1].backOpen = 0;
        const Description terrain = build(layout::generate(curves, p, own));
        int left = 0, right = 0;
        for (const Hole& h : terrain.parts.recess.holes) {
            (ringLeft(h.ring) < split ? left : right)++;
        }
        check(left == 0 && right > 0, "closed cave: no openings in its back wall, the other has them (" +
                                          num(left) + ", " + num(right) + ")");
    }

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain caves: all checks passed");
    return 0;
}
