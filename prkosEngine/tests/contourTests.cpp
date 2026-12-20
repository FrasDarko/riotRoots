// Outlines of joined boxes and rounded corners (prkos/geometry/contours.hpp), and shapes with many holes cut
// into trapezoids (prkos/geometry/polygonSlabs.hpp).
#include "prkos/geometry/contours.hpp"
#include "prkos/geometry/polygonSlabs.hpp"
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
        // A wall with a row of round holes: the pieces cover the wall without them, none lies in a hole, and
        // there are about as many as points, not as many as points times holes.
        std::vector<prkos::Ring> rings{{{0, 0}, {20, 0}, {20, 3}, {0, 3}}};
        double wanted = area(rings[0]);
        size_t points = 4;
        for (int hole = 0; hole < 9; ++hole) {
            prkos::Ring round;
            for (int k = 0; k < 24; ++k) {
                const double angle = -k * 3.14159265358979 / 12;
                round.push_back(
                    {2 + 2 * hole + .8 * std::cos(angle), 1.5 + .05 * hole + .8 * std::sin(angle)});
            }
            wanted += area(round); // negative: it runs the other way
            points += round.size();
            rings.push_back(round);
        }
        std::vector<const prkos::Ring*> boundaries;
        for (const auto& ring : rings) {
            boundaries.push_back(&ring);
        }
        double covered = 0;
        size_t pieces = 0;
        bool clear = true;
        prkos::geometry::ringTrapezoids(boundaries, [&](const prkos::Ring& piece) {
            covered += area(piece);
            ++pieces;
            const prkos::WorldPoint middle{(piece[0].x + piece[1].x) / 2,
                                           (piece[0].y + piece[1].y + piece[2].y + piece[3].y) / 4};
            for (int hole = 0; hole < 9; ++hole) {
                clear = clear && std::hypot(middle.x - 2 - 2 * hole, middle.y - 1.5 - .05 * hole) > .75;
            }
        });
        expect(std::abs(covered - wanted) < 1e-9 && clear,
               "trapezoids cover a wall and leave its holes free");
        expect(pieces < 1.5 * double(points), "their number grows with the points, not with their square");
    }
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
    {
        // A wall with a chip every 0.5 m beside a floor with bumps of 3 cm and a step of 10.
        prkos::Ring rough{{0, 0}, {1, .03}, {2, 0}, {3, .1}, {4, .1}};
        for (int i = 1; i < 20; ++i) {
            rough.push_back({4 + (i % 2 ? .12 : 0), .1 + i * .5});
        }
        rough.push_back({4, 10.1});
        rough.push_back({0, 10.1});
        std::vector<double> tolerances(rough.size(), .2);
        std::fill_n(tolerances.begin(), 5, .04);
        const auto plain = prkos::geometry::simplifyRing(rough, tolerances);
        expect(plain.size() <= 7, "the chips and the bump are gone");
        const auto has = [&](prkos::WorldPoint p) { return std::ranges::count(plain, p) == 1; };
        expect(has({0, 0}) && has({2, 0}) && has({3, .1}) && has({4, 10.1}) && has({0, 10.1}),
               "the step and the corners stay");
        // every point left out lies within its tolerance of the new outline
        bool within = true;
        for (size_t i = 0; i < rough.size(); ++i) {
            double nearest = INFINITY;
            for (size_t k = 0; k < plain.size(); ++k) {
                const auto a = plain[k], b = plain[(k + 1) % plain.size()];
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double t = std::clamp(
                    ((rough[i].x - a.x) * dx + (rough[i].y - a.y) * dy) / (dx * dx + dy * dy), 0., 1.);
                nearest = std::min(nearest, std::hypot(rough[i].x - a.x - t * dx, rough[i].y - a.y - t * dy));
            }
            within &= nearest <= tolerances[i] + 1e-12;
        }
        expect(within, "no point is further off than its tolerance");
        expect(prkos::geometry::simplifyRing(rough, std::vector<double>(rough.size(), 0.)) == rough,
               "without a tolerance nothing changes");
        expect(prkos::geometry::simplifyRing(rough, std::vector<double>(3, 1.)) == rough,
               "nor with tolerances that are not one a point");
    }
    if (failures == 0) {
        std::puts("contours: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
