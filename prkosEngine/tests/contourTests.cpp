// Outlines of joined boxes and rounded corners (prkos/geometry/contours.hpp).
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
int failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}
// Positive for a ring that keeps the solid on its right (clockwise on screen, +Y down).
double area(const prkos::Ring& ring) {
    double sum = 0;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}
bool near(prkos::WorldPoint p, prkos::WorldPoint q) {
    return std::hypot(p.x - q.x, p.y - q.y) < 1e-9;
}
} // namespace

int main() {
    using prkos::Bounds;
    using prkos::geometry::boxOutlines;
    {
        const Bounds one[] = {{0, 4, 0, 3}};
        const auto rings = boxOutlines(one);
        expect(rings.size() == 1 && rings[0].size() == 4, "a box has one ring of four corners");
        expect(near(rings[0][0], {0, 0}) && near(rings[0][1], {4, 0}),
               "the ring starts top-left, going right");
        expect(std::abs(area(rings[0]) - 12) < 1e-12, "the solid lies on the right");
    }
    {
        const Bounds row[] = {{0, 4, 0, 3}, {4, 10, 0, 3}};
        const auto rings = boxOutlines(row);
        expect(rings.size() == 1 && rings[0].size() == 4,
               "two boxes of one height make one box: shared edge gone");
    }
    {
        // Two wings and a bridge between them half way up: an H keeps its two notches.
        const Bounds h[] = {{0, 4, 0, 12}, {10, 14, 0, 12}, {4, 10, 4, 8}};
        const auto rings = boxOutlines(h);
        expect(rings.size() == 1 && rings[0].size() == 12, "an H is one ring of twelve corners");
        expect(std::abs(area(rings[0]) - (48 + 48 + 24)) < 1e-12, "the H covers what its boxes cover");
    }
    {
        // Four rooms around a court: the court is a hole, running the other way.
        const Bounds court[] = {{0, 10, 0, 2}, {0, 10, 8, 10}, {0, 2, 2, 8}, {8, 10, 2, 8}};
        const auto rings = boxOutlines(court);
        expect(rings.size() == 2, "a court is a hole of its own");
        if (rings.size() == 2) {
            expect(std::abs(area(rings[0]) - 100) < 1e-12 && std::abs(area(rings[1]) + 36) < 1e-12,
                   "the outline runs clockwise and the hole counter-clockwise");
        }
    }
    {
        const Bounds corner[] = {{0, 2, 0, 2}, {2, 4, 2, 4}};
        expect(boxOutlines(corner).size() == 2, "boxes touching at a corner stay apart");
        const Bounds overlap[] = {{0, 4, 0, 4}, {2, 6, 2, 6}};
        const auto rings = boxOutlines(overlap);
        expect(rings.size() == 1 && rings[0].size() == 8 && std::abs(area(rings[0]) - 28) < 1e-12,
               "overlapping boxes merge");
        const Bounds empty[] = {{0, 0, 0, 4}};
        expect(boxOutlines(empty).empty(), "an empty box has no outline");
        const Bounds slab[] = {{0, 10, 0, 4}}, inside[] = {{4, 6, 1, 3}}, edge[] = {{4, 6, 2, 5}};
        const auto holed = boxOutlines(slab, inside);
        expect(holed.size() == 2 && std::abs(area(holed[0]) + area(holed[1]) - 36) < 1e-12 &&
                   area(holed[0]) * area(holed[1]) < 0,
               "a box cut out inside leaves a hole, running the other way");
        const auto notched = boxOutlines(slab, edge);
        expect(notched.size() == 1 && notched[0].size() == 8 && std::abs(area(notched[0]) - 36) < 1e-12,
               "a box cut out at the edge opens a notch");
    }
    {
        using prkos::geometry::cornerCurve;
        const auto curve = cornerCurve({0, 0}, {10, 0}, {10, 10}, 2, {.steps = 4});
        expect(curve.size() == 5 && near(curve.front(), {8, 0}) && near(curve.back(), {10, 2}),
               "a corner curve leaves each edge its radius from the corner");
        const auto short_ = cornerCurve({9, 0}, {10, 0}, {10, 10}, 2, {.steps = 4});
        expect(near(short_.front(), {9.55, 0}), "a curve takes at most 45 % of a short edge");
        const auto square = prkos::Ring{{0, 0}, {4, 0}, {4, 4}, {0, 4}};
        const size_t all[] = {0, 1, 2, 3};
        const auto round = prkos::geometry::roundCorners(square, all, 1, {.steps = 6});
        expect(round.size() == 28, "every corner becomes seven points");
        expect(prkos::geometry::roundCorners(square, all, 0, {}) == square, "radius zero changes nothing");
        const auto line = prkos::geometry::roundCorners(square, all, 1, {.closed = false});
        expect(line.front() == square.front() && line.back() == square.back() && line.size() == 2 + 2 * 7,
               "an open line keeps its ends");
    }
    {
        // A 10 m square whose corners have control points 1 m and 2 m along each edge.
        const prkos::WorldPoint corners[] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
        prkos::Ring controls;
        for (size_t i = 0; i < 4; ++i) {
            const auto a = corners[i], b = corners[(i + 1) % 4];
            const prkos::WorldPoint d{(b.x - a.x) / 10, (b.y - a.y) / 10};
            for (const double u : {0., 1., 2., 8., 9.}) {
                controls.push_back({a.x + d.x * u, a.y + d.y * u});
            }
        }
        const auto smooth = prkos::geometry::smoothRing(controls, .1);
        bool inside = true, straight = true;
        double nearest = INFINITY;
        for (const auto p : smooth) {
            inside &= p.x >= 0 && p.x <= 10 && p.y >= 0 && p.y <= 10;
            if (p.y < 1e-9 || p.y > 10 - 1e-9) {
                straight &= p.x >= 1 - 1e-12 && p.x <= 9 + 1e-12;
            }
            nearest = std::min(nearest, std::hypot(p.x, p.y));
        }
        expect(inside, "a smooth curve stays inside its control polygon");
        expect(std::ranges::count(smooth, prkos::WorldPoint{1, 0}) == 1 &&
                   std::ranges::count(smooth, prkos::WorldPoint{9, 0}) == 1 && straight,
               "it leaves each edge 1 m from the corner, exactly on the edge");
        expect(std::abs(nearest - std::sqrt(2.) / 6) < .01, "and cuts the corner a sixth of its diagonal");
        std::vector<size_t> stretches;
        const auto traced = prkos::geometry::smoothRing(controls, .1, &stretches);
        expect(traced == smooth && stretches.size() == smooth.size() && std::ranges::is_sorted(stretches) &&
                   stretches.back() < controls.size(),
               "every point of the curve knows the control point its stretch starts from");
        controls.insert(controls.begin() + 5, 2, prkos::WorldPoint{10, 0});
        expect(std::ranges::count(prkos::geometry::smoothRing(controls, .1), prkos::WorldPoint{10, 0}) == 1,
               "a point given three times is a sharp corner");
    }
    if (failures == 0) {
        std::puts("contours: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
