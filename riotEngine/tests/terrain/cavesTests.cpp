// Checks the caves of the terrain generator (layout.hpp): a drop between two floors under one level
// opens a shaft from the upper passage down into the lower one (the gallery cap of SCALE is measured from
// the highest floor nearby).
//
//     terrain_caves_tests
//
// A floor with a 22 m step under a level 60 m up, on several seeds; only the layout is built.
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

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain caves: all checks passed");
    return 0;
}
