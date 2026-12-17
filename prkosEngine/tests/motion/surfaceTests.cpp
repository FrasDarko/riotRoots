// engine.collision.surface: the surface queries against values recorded from the animation prototype, and the
// solid map's own rules.
#include "prkos/collision/solidMap.hpp"
#include "prkos/collision/surface.hpp"
#include "reference.hpp"

#include <cmath>
#include <vector>

using namespace prkos::collision;
using prkos::math::Vec2;
using reference::number;
using reference::vec2;

namespace {
// The analytic level of the trace script: a floor, a 45 degree ramp, a block and a slab over a gap.
const auto level = [](double x, double y) {
    return y >= 100 || (x >= 40 && x <= 80 && y >= 140 - x) || (x >= 120 && x <= 150 && y >= 70) ||
           (x >= 170 && x <= 230 && y >= 40 && y <= 52);
};

void checkMap(reference::Check& check) {
    SolidMap map(100, 60, 2);
    const std::vector<std::vector<Vec2>> polygons = {
        {{0, 40}, {100, 40}, {100, 60}, {0, 60}},  // a floor
        {{20, 40}, {40, 20}, {40, 40}},            // a ramp up to the right
        {{60, 10}, {80, 10}, {80, 20}, {60, 20}},  // a floating block, drawn clockwise
        {{80, 20}, {60, 20}, {60, 10}, {80, 10}}}; // and again the other way round: still solid
    map.fill(polygons);
    check.require(map.solid(50, 50) && !map.solid(50, 30), "the floor is solid, the air above it is not");
    check.require(map.solid(70, 15) && !map.solid(70, 25), "a block is solid whichever way it is drawn");
    check.require(map.solid(35, 30) && !map.solid(25, 30), "a ramp is solid under its line only");
    check.require(map.solid(-1, 10) && map.solid(100, 10) && !map.solid(50, -1) && !map.solid(50, 60),
                  "walls at the sides, open above and below");
    const auto ground = map.groundAt(50, 35);
    check.require(ground && std::abs(*ground - 40) < 0.05, "the ground under a point");
    const auto ramp = map.smoothGroundAt(30, 28, 16, 24);
    check.require(ramp && std::abs(*ramp - 30) < 0.3, "a ramp's cells averaged to its line");
    check.require(!map.groundAt(70, 15, 2, 2), "no ground within reach inside a block");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: surface_tests <surface-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-12);
    const auto& doc = check.doc();
    for (const auto& c : doc["lines"]) {
        const Vec2 p = vec2(c["p"]);
        const Vec2 n = vec2(c["n"]);
        const auto q = surfaceOnLine(level, p, n, number(c["up"]), number(c["down"]));
        check.equal(q.has_value(), !c["line"].is_null(), "line found");
        if (q && !c["line"].is_null()) {
            check.near(*q, c["line"], "line");
        }
        const auto s = surfaceAlong(level, p, n, number(c["up"]), number(c["down"]));
        check.equal(s.has_value(), !c["along"].is_null(), "along found");
        if (s && !c["along"].is_null()) {
            check.near(s->point, c["along"]["q"], "along.point");
            check.near(s->normal, c["along"]["nrm"], "along.normal");
            check.near(s->kink, c["along"]["kink"], "along.kink");
        }
    }
    for (const auto& c : doc["rays"]) {
        const auto hit = rayDistance(level, vec2(c["p"]), vec2(c["d"]), number(c["len"]));
        check.equal(hit.has_value(), !c["ray"].is_null(), "ray found");
        if (hit && !c["ray"].is_null()) {
            check.near(*hit, c["ray"], "ray");
        }
        const auto out = leaveDistance(level, vec2(c["p"]), vec2(c["d"]), number(c["len"]));
        check.equal(out.has_value(), !c["leave"].is_null(), "leave found");
        if (out && !c["leave"].is_null()) {
            check.near(*out, c["leave"], "leave");
        }
    }
    for (const auto& c : doc["arcs"]) {
        const auto hit = arcCast(level, vec2(c["c"]), number(c["r"]), number(c["a0"]), number(c["sweep"]),
                                 number(c["step"]));
        check.equal(hit.has_value(), !c["hit"].is_null(), "arc found");
        if (hit && !c["hit"].is_null()) {
            check.near(hit->point, c["hit"]["q"], "arc.point");
            check.near(hit->direction, c["hit"]["d"], "arc.direction");
        }
    }
    checkMap(check);
    return check.finish("engine.collision.surface");
}
