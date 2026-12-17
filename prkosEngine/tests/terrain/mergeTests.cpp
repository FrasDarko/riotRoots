// Checks merge (merge.hpp): terrains generated side by side become one description. Their parts are
// moved into the larger world, their curves are numbered across them, and at every seam the ground and
// the walkable line along it continue as one outline and one line.
//
//     terrain_merge_tests
//
// Plain ground, a mesa and a second mesa, in worlds whose tops lie at different heights.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/merge.hpp"

#include <array>
#include <cmath>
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
Description terrain(double width, double height, double ground, const std::vector<layout::Curve>& curves) {
    layout::Params p;
    p.seed = 37;
    p.width = width;
    p.height = height;
    p.ground = ground;
    return build(layout::generate(curves, p));
}
/// Whether ring b is ring a moved by (dx, dy).
bool movedBy(const Ring& a, const Ring& b, double dx, double dy) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); i++) {
        if (b[i] != core::r2(a[i] + (i % 2 ? dy : dx))) {
            return false;
        }
    }
    return true;
}
std::array<double, 4> box(const Ring& r) {
    return core::ringBBox(r);
}
} // namespace

int main() {
    // the merged world: 2640 x 600 units, the ground line at 480; the first piece's world starts 240 lower
    const Description ground = terrain(480, 360, 240, {});
    const Description mesa = terrain(1200, 600, 480, {{{300, 200}, {600, 190}, {900, 200}}});
    Description small =
        terrain(960, 600, 480, {{{200, 260}, {500, 250}, {760, 260}}, {{240, 400}, {700, 400}}});
    small.parts.caves.push_back({1, small.parts.recess.rings}); // its gallery a dark cave
    const std::array<Placed, 3> pieces{{{&ground, 0, 240}, {&mesa, 480, 0}, {&small, 1680, 0}}};
    const World world{2640, 600, 480};
    const Description whole = merge(pieces, world);

    check(whole.world.width == 2640 && whole.world.height == 600 && whole.world.ground == 480, "the world");
    // the parts of a piece, moved
    check(whole.parts.body.rings.size() == mesa.parts.body.rings.size() + small.parts.body.rings.size(),
          "the body rings of both mesas");
    bool moved = true;
    for (std::size_t i = 0; i < mesa.parts.body.rings.size(); i++) {
        moved = moved && movedBy(mesa.parts.body.rings[i], whole.parts.body.rings[i], 480, 0);
    }
    for (std::size_t i = 0; i < small.parts.body.rings.size(); i++) {
        moved = moved && movedBy(small.parts.body.rings[i],
                                 whole.parts.body.rings[mesa.parts.body.rings.size() + i], 1680, 0);
    }
    check(moved, "the body rings lie where their pieces put them");
    bool caves = whole.parts.caves.size() == 1 &&
                 whole.parts.caves[0].rings.size() == small.parts.caves[0].rings.size();
    for (std::size_t i = 0; caves && i < small.parts.caves[0].rings.size(); i++) {
        caves = movedBy(small.parts.caves[0].rings[i], whole.parts.caves[0].rings[i], 1680, 0);
    }
    check(caves, "the caves lie where their pieces put them");
    check(whole.parts.plates.size() ==
              ground.parts.plates.size() + mesa.parts.plates.size() + small.parts.plates.size(),
          "every plate");
    // the curves numbered across the pieces
    check(whole.source.curves.size() == 3, "three curves");
    bool numbered = true;
    for (std::size_t i = 0; i < small.parts.plates.size(); i++) {
        const Plate& a = small.parts.plates[i];
        const Plate& b = whole.parts.plates[ground.parts.plates.size() + mesa.parts.plates.size() + i];
        numbered = numbered && (a.surf < 0 ? b.surf == a.surf : b.surf == a.surf + 1) &&
                   movedBy(a.ring, b.ring, 1680, 0) && b.topY == core::r2(a.topY);
    }
    check(numbered, "the second mesa's plates belong to the second and third curve");
    check(whole.source.curves[1].front().x == core::r2(small.source.curves[0].front().x + 1680),
          "the curves lie where their pieces put them");

    // one ground: a single outline reaches the bottom, from the left edge of the world to the right one
    int grounds = 0;
    for (const Ring& r : whole.collision.rings) {
        const auto b = box(r);
        if (core::ringArea(r) > 0 && b[3] > 599) {
            grounds++;
            check(b[0] < 0.1 && b[2] > 2639.9, "the ground reaches across the world");
        }
    }
    check(grounds == 1, "one outline holds the ground (" + std::to_string(grounds) + ")");
    const Collider collider(whole);
    for (const double x : {479.5, 480.5, 1679.5, 1680.5}) {
        check(collider.solid(x, 490) && !collider.solid(x, 470),
              "the seam at " + std::to_string(int(x)) + " is ground below the line and air above it");
    }
    // the walkable line along the ground goes over the seams
    bool left = false, right = false;
    for (const Polyline& line : whole.walkable.lines) {
        const double x0 = line.front(), x1 = line[line.size() - 2];
        left = left || (x0 < 0.1 && x1 > 600 && std::abs(line[1] - 480) < 1);
        right = right || (x0 < 1600 && x1 > 1760 && std::abs(line[1] - 480) < 1);
    }
    check(left, "the ground's walkable line runs from the left edge over the first seam");
    check(right, "the ground's walkable line runs over the second seam");

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain merge: all checks passed");
    return 0;
}
