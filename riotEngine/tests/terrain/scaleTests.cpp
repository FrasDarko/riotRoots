// Checks the SCALE rule of the terrain generator (layout.hpp): coves, arches and legs grow with the
// height of the rock only up to COVE.maxH, ARCH.maxH and LEGS.maxH, and a rock far taller than the
// one the generator was tuned on still has all three.
//
//     terrain_scale_tests
//
// Three shapes (a hill, a mesa, two mesas, as in the golden cases) are generated 25, 60 and 120 m tall
// (24 units per metre), each with its own seed; only the layout is built. The golden files pin the output
// bit for bit; this test pins the rule, whatever the details.
#include "riot/procgen/terrain/layout.hpp"

#include <algorithm>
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

struct Shape {
    const char* name;
    std::vector<Point> curve; ///< in a world 600 units high with the ground at 472
    std::uint32_t seed;
};
} // namespace

int main() {
    const std::vector<Shape> shapes = {
        {"hill",
         {{0, 455}, {220, 400}, {520, 280}, {800, 215}, {1000, 205}, {1250, 250}, {1550, 370}, {1800, 450}},
         11},
        {"mesa", {{200, 230}, {600, 220}, {1000, 225}, {1500, 235}}, 37},
        {"two mesas", {{100, 250}, {700, 240}, {1100, 300}, {1700, 290}}, 5},
    };
    constexpr double tallest = 472 - 205; // the hill's height above the ground: 11 m
    for (const double metres : {25.0, 60.0, 120.0}) {
        int coves = 0;
        for (const Shape& shape : shapes) {
            // the shape stretched upwards to `metres`, in a world with room above and below it
            const double scale = metres * 24 / tallest;
            layout::Params params;
            params.seed = shape.seed;
            params.width = 1800;
            params.height = metres * 24 + 400;
            params.ground = params.height - 128;
            std::vector<layout::Curve> curves(1);
            for (const Point& p : shape.curve) {
                curves[0].push_back({p.x, params.ground - (472 - p.y) * scale});
            }
            const layout::Layout L = layout::generate(curves, params);
            const std::string run = std::string(shape.name) + ", " + std::to_string(int(metres)) + " m: ";

            // undercuts first, then the arches, then the legs (Layout::voids)
            const auto& voids = L.voids;
            const auto arches = size_t(L.stats.undercuts), legs = arches + size_t(L.stats.arches);
            const auto end = legs + size_t(L.stats.legs);
            check(end <= voids.size(), run + "the voids hold the counted undercuts, arches and legs");
            for (size_t i = 0; i < std::min(end, voids.size()); i++) {
                const layout::Void& v = voids[i];
                const double height = params.ground - v.cy + v.ry; // of an opening from the ground
                if (i < arches) {
                    check(v.kind == layout::VoidKind::Under && v.ext <= layout::COVE.maxH,
                          run + "a cove is at most COVE.maxH high (" + std::to_string(v.ext) + ")");
                } else if (i < legs) {
                    check(height <= layout::ARCH.maxH + 1,
                          run + "an arch is at most ARCH.maxH high (" + std::to_string(height) + ")");
                } else {
                    check(height <= layout::LEGS.maxH + 1,
                          run + "a leg is at most LEGS.maxH high (" + std::to_string(height) + ")");
                }
            }
            check(L.stats.arches >= 1 && L.stats.legs >= 1, run + "the rock still has an arch and legs");
            coves += L.stats.undercuts;
        }
        check(coves > 0, std::to_string(int(metres)) + " m: the cliffs still have coves");
    }
    if (failures > 0) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain scale: coves, arches and legs keep their size on rock 25 to 120 m tall");
    return 0;
}
