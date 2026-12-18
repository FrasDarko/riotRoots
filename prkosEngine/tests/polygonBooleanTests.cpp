// Union, difference and intersection of labelled polygons (prkos/geometry/polygonBooleans.hpp): areas,
// holes, edges shared or touching, labels and crossings, and trimming a line by a region.
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include <cmath>
#include <cstdio>
#include <string>

namespace {
using prkos::Ring;
using prkos::geometry::BooleanOp;
using prkos::geometry::LabelledRing;
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}
// A box as a ring with the solid on its right: clockwise on screen.
LabelledRing box(double left, double top, double right, double bottom, std::uint32_t label) {
    return prkos::geometry::labelled({{left, top}, {right, top}, {right, bottom}, {left, bottom}}, label);
}
bool simpleAll(const std::vector<LabelledRing>& rings) {
    for (const auto& r : rings) {
        if (!prkos::geometry::simple(r.ring) || r.labels.size() != r.ring.size() ||
            r.crossings.size() != r.ring.size()) {
            return false;
        }
    }
    return true;
}
} // namespace

int main() {
    using prkos::geometry::area;
    using prkos::geometry::combine;
    const auto a = box(0, 0, 4, 4, 1), b = box(2, 2, 6, 6, 2);
    // Two overlapping squares: one outline of eight corners, two of them crossings.
    {
        const auto u = combine({&a, 1}, {&b, 1}, BooleanOp::Union);
        expect(u.size() == 1 && u[0].ring.size() == 8, "two overlapping squares unite into one octagon");
        expect(near(area(u), 28), "the union covers 28 m2");
        expect(simpleAll(u), "the union is simple and labelled");
        int crossings = 0, first = 0, second = 0;
        for (size_t k = 0; k < u[0].ring.size(); ++k) {
            crossings += u[0].crossings[k];
            first += u[0].labels[k] == 1;
            second += u[0].labels[k] == 2;
        }
        expect(crossings == 2 && first == 4 && second == 4, "edges keep their labels; two new corners");
        const auto d = combine({&a, 1}, {&b, 1}, BooleanOp::Difference);
        expect(d.size() == 1 && near(area(d), 12), "the difference is an L of 12 m2");
        const auto i = combine({&a, 1}, {&b, 1}, BooleanOp::Intersection);
        expect(i.size() == 1 && near(area(i), 4) && i[0].ring.size() == 4, "the intersection is a square");
    }
    // A square less a square inside it: an outline and a hole.
    {
        const auto inner = box(1, 1, 3, 3, 3);
        const auto d = combine({&a, 1}, {&inner, 1}, BooleanOp::Difference);
        expect(d.size() == 2 && near(area(d), 12), "a hole is cut");
        double positive = 0, negative = 0;
        for (const auto& r : d) {
            (area({&r, 1}) > 0 ? positive : negative) += area({&r, 1});
        }
        expect(near(positive, 16) && near(negative, -4), "the hole runs the other way");
        expect(prkos::geometry::covers(d, {.5, .5}) && !prkos::geometry::covers(d, {2, 2}),
               "the hole is not covered");
        const auto back = combine(d, {&inner, 1}, BooleanOp::Union);
        expect(back.size() == 1 && near(area(back), 16) && back[0].ring.size() == 4,
               "filling the hole again gives the square back, its collinear points merged");
    }
    // Boxes side by side share an edge: it goes; boxes that only touch at a corner stay apart.
    {
        const auto right = box(4, 1, 7, 3, 2);
        const auto u = combine({&a, 1}, {&right, 1}, BooleanOp::Union);
        expect(u.size() == 1 && near(area(u), 22) && u[0].ring.size() == 8, "a shared edge disappears");
        const auto corner = box(4, 4, 6, 6, 2);
        const auto apart = combine({&a, 1}, {&corner, 1}, BooleanOp::Union);
        expect(apart.size() == 2 && near(area(apart), 20) && simpleAll(apart),
               "boxes touching at a corner are two rings");
    }
    // Rings of one input that overlap, and a ring that winds the wrong way, are tidied by a union.
    {
        const LabelledRing both[] = {a, b};
        const auto u = combine(both, {}, BooleanOp::Union);
        expect(u.size() == 1 && near(area(u), 28), "a union of one input joins its rings");
        auto backwards = a;
        std::ranges::reverse(backwards.ring);
        const auto hole = combine({&backwards, 1}, {}, BooleanOp::Union);
        expect(
            hole.size() == 1 && near(area(hole), 16),
            "a ring that winds the wrong way still covers its inside (non-zero winding): it is turned round");
    }
    // A slanted band across a box: the crossings are new corners, every point of the inputs is kept.
    {
        const auto band = prkos::geometry::labelled({{-2, 1}, {8, 2}, {8, 3}, {-2, 2}}, 7);
        const auto d = combine({&a, 1}, {&band, 1}, BooleanOp::Difference);
        expect(d.size() == 2 && near(area(d), 16 - 4), "a band through a box cuts it in two");
        int crossings = 0;
        for (const auto& r : d) {
            for (size_t k = 0; k < r.ring.size(); ++k) {
                crossings += r.crossings[k];
                const bool corner =
                    (r.ring[k].x == 0 || r.ring[k].x == 4) && (r.ring[k].y == 0 || r.ring[k].y == 4);
                expect(r.crossings[k] != corner, "corners of the box are its own points");
            }
        }
        expect(crossings == 4, "the band crosses the box's sides four times");
    }
    // Edges that overlap along part of their length.
    {
        const auto shifted = box(2, 4, 8, 7, 2);
        const auto u = combine({&a, 1}, {&shifted, 1}, BooleanOp::Union);
        expect(u.size() == 1 && near(area(u), 16 + 18) && simpleAll(u), "edges overlapping in part join");
        const auto i = combine({&a, 1}, {&shifted, 1}, BooleanOp::Intersection);
        expect(i.empty(), "boxes that only share part of an edge have no intersection");
    }
    // Two thin bands meeting at a corner that hardly turns overlap in a sliver: an end of one lies a
    // fraction of a micrometre from the other's edge. They still unite into one ring.
    {
        const auto first = prkos::geometry::labelled({{-7.8285706718226127, -4.1671038204926898},
                                                      {-5.0641567966362739, -8.3654588488695047},
                                                      {-4.6465550763263455, -8.0904882991842921},
                                                      {-7.4109689515126842, -3.8921332708074763}},
                                                     1);
        const auto second = prkos::geometry::labelled({{-5.0643758527059672, -8.365125876412046},
                                                       {-3.5319985511738032, -10.696413096083811},
                                                       {-3.1141777747941815, -10.421775518856057},
                                                       {-4.6465550763263455, -8.0904882991842921}},
                                                      2);
        const std::vector<LabelledRing> both{first, second};
        const auto u = combine(both, {}, BooleanOp::Union);
        const double separate = area({&first, 1}) + area({&second, 1});
        expect(u.size() == 1 && area(u) > separate - 1e-3 && area(u) <= separate + 1e-9 && simpleAll(u),
               "bands meeting at a corner that hardly turns unite");
    }
    // Trimming a line: what lies outside the box is kept, in two pieces.
    {
        const Ring line{{-2, 2}, {2, 2}, {6, 2}};
        const auto outside = prkos::geometry::trimPath(line, {&a, 1}, [](auto, bool in) { return !in; });
        expect(outside.size() == 2 && outside[0] == Ring{{-2, 2}, {0, 2}} &&
                   outside[1] == Ring{{4, 2}, {6, 2}},
               "a line is trimmed where the box covers it");
    }
    if (failures == 0) {
        std::printf("polygon booleans: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
