// Checks the SCALE rule of the terrain generator (layout.hpp): coves, arches and legs grow with the
// height of the rock only up to COVE.maxH, ARCH.maxH and LEGS.maxH, tafoni stay near open space
// (HOLES), a rock far taller than the one the generator was tuned on still has all of them, and the
// gallery under a level far above another is at most GALLERY.maxH high.
//
//     terrain_scale_tests
//
// Three shapes (a hill, a mesa, two mesas, as in the golden cases) are generated 25, 60 and 120 m tall
// (24 units per metre), each with its own seed; only the layout is built. The golden files pin the output
// bit for bit; this test pins the rule, whatever the details.
#include "prkos/procgen/terrain/layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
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
        int coves = 0, tafoni = 0;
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

            // HOLES: a tafone lies within holeReach of open space - some point of a circle that wide
            // around it lies in the air, an opening or a gallery above the ground (sampled; the layout
            // measures on a 3-unit grid with a chamfer distance, a few percent off)
            for (size_t i = end; i < voids.size(); i++) {
                const layout::Void& v = voids[i];
                if (v.kind != layout::VoidKind::Hole) {
                    continue;
                }
                const double reach = 1.08 * layout::holeReach(L, v.cx, v.cy, layout::HOLES.tafoni) + 6;
                bool near = false;
                for (double r = 6; r <= reach && !near; r += 12) {
                    for (int a = 0; a < 64 && !near; a++) {
                        const double x = v.cx + r * std::cos(a * std::numbers::pi / 32),
                                     y = v.cy + r * std::sin(a * std::numbers::pi / 32);
                        const layout::Region region = layout::regionAt(L, x, y);
                        near = y <= params.ground && region != layout::Region::Front &&
                               region != layout::Region::Block;
                    }
                }
                check(near, run + "a tafone lies near open space (" + std::to_string(v.cx) + ", " +
                                std::to_string(v.cy) + ")");
                tafoni++;
            }
            coves += L.stats.undercuts;
        }
        check(coves > 0 && tafoni > 0,
              std::to_string(int(metres)) + " m: the rock still has coves and tafoni");

        // a level `metres` above the ground over one 3 m above it: a cave along the lower one, at most
        // GALLERY.maxH high but where the upper slab ends (its overhang rises from there, at most 80 + a
        // nose units in)
        layout::Params params;
        params.width = 1800;
        params.height = metres * 24 + 400;
        params.ground = params.height - 128;
        const double G = params.ground, top = G - metres * 24;
        const std::vector<layout::Curve> levels{{{100, G - 72}, {900, G - 80}, {1700, G - 72}},
                                                {{500, top}, {900, top - 20}, {1300, top}}};
        const layout::Layout L = layout::generate(levels, params);
        const std::string run = "gallery, " + std::to_string(int(metres)) + " m: ";
        check(!L.galleries.empty(), run + "the lower level runs through a gallery");
        for (const layout::Gallery& g : L.galleries) {
            const layout::Surface& S = L.surfs[size_t(g.si)];
            double highest = 0;
            for (int i = g.ga + 100; i <= g.gb - 100; i++) {
                highest = std::max(highest, double(S.topF[size_t(i)]) - double(S.ceil[size_t(i)]));
            }
            check(highest <= layout::GALLERY.maxH + 0.5,
                  run + "the passage is at most GALLERY.maxH high (" + std::to_string(highest) + ")");
            check(highest >= layout::GALLERY.maxH - 0.5,
                  run + "and as high as that under a level so far above");
        }
    }
    if (failures > 0) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain scale: coves, arches and legs keep their size on rock 25 to 120 m tall");
    return 0;
}
