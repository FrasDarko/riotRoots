// Union, difference and intersection of labelled polygons (prkos/geometry/polygonBooleans.hpp): areas,
// holes, edges shared or touching, labels and crossings, trimming a line by a region, and the indexed
// queries (SegmentCutter, RegionIndex) answering as the plain ones.
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/geometry/worldScale.hpp"
#include <cmath>
#include <cstdio>
#include <numbers>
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
// Rings to query: wavy outlines that overlap, a hole, a star, rings of one and two points, boxes that share
// edges and corners, far apart. The waves put many short edges in one height, as cast buildings have.
std::vector<LabelledRing> queryRegion() {
    std::vector<LabelledRing> region;
    const auto wavy = [](double cx, double cy, double r, int n, double wave, bool hole) {
        Ring ring;
        for (int k = 0; k < n; ++k) {
            const double a = 2 * std::numbers::pi * (hole ? n - k : k) / n;
            const double radius = r * (1 + wave * std::sin(7 * a));
            ring.push_back({cx + radius * std::cos(a), cy + radius * std::sin(a)});
        }
        return prkos::geometry::labelled(ring, 0);
    };
    region.push_back(wavy(0, 0, 3, 300, .08, false));
    region.push_back(wavy(2.5, .5, 2, 200, .15, false)); // overlaps the first
    region.push_back(wavy(0, 0, 1, 90, .05, true));      // a hole in the first
    region.push_back(wavy(20, -3, 1.5, 10, .6, false));  // a star
    region.push_back(box(30, 0, 32, 2, 0));
    region.push_back(box(32, 0, 34, 2, 0)); // sharing an edge
    region.push_back(box(34, 2, 36, 4, 0)); // sharing a corner
    region.push_back(prkos::geometry::labelled({{10, 1}}, 0));
    region.push_back(prkos::geometry::labelled({{11, 1}, {12, 2}}, 0));
    return region;
}

// The indexed queries against the plain ones: every point of a fine grid and every vertex, edge middle and
// box corner, and segments between them, along edges and through vertices.
void indexedQueries() {
    const auto region = queryRegion();
    std::vector<prkos::WorldPoint> points;
    for (double x = -4; x <= 37; x += .173) {
        for (double y = -6; y <= 5; y += .131) {
            points.push_back({x, y});
        }
    }
    for (const auto& ring : region) {
        for (size_t k = 0; k < ring.ring.size(); ++k) {
            const auto a = ring.ring[k], b = ring.ring[(k + 1) % ring.ring.size()];
            points.push_back(a);
            points.push_back({(a.x + b.x) / 2, (a.y + b.y) / 2});
        }
    }
    const prkos::geometry::RegionIndex index(region), coarse(region, 3);
    std::vector<Ring> rings;
    for (const auto& ring : region) {
        rings.push_back(ring.ring);
    }
    const prkos::geometry::RegionIndex parity{std::span<const Ring>(rings)};
    size_t wrong = 0, wrongParity = 0, inside = 0;
    for (const auto p : points) {
        const bool in = prkos::geometry::covers(region, p);
        inside += in;
        wrong += index.covers(p) != in || coarse.covers(p) != in;
        bool odd = false;
        for (const auto& ring : rings) {
            odd = odd != prkos::insidePolygon(p, ring);
        }
        wrongParity += parity.evenOdd(p) != odd;
    }
    expect(inside > 1000 && inside < points.size() - 1000, "the points lie inside and outside");
    expect(wrong == 0, "an index of rows answers as covers() (" + std::to_string(wrong) + " apart)");
    expect(wrongParity == 0, "an index of rows answers as insidePolygon() ring by ring (" +
                                 std::to_string(wrongParity) + " apart)");

    prkos::geometry::SegmentCutter cutter(region);
    size_t segments = 0, wrongCuts = 0, wrongCovers = 0, crossed = 0;
    std::uint32_t seed = 12345;
    const auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    const auto segment = [&](prkos::WorldPoint a, prkos::WorldPoint b) {
        ++segments;
        auto expected = prkos::geometry::crossingsAlong(a, b, region);
        crossed += !expected.empty();
        expected.insert(expected.begin(), 0.);
        expected.push_back(1.);
        const auto& cuts = cutter.cut(a, b);
        wrongCuts += cuts != expected;
        for (size_t c = 0; c + 1 < cuts.size(); ++c) {
            const double t = (cuts[c] + cuts[c + 1]) / 2;
            const prkos::WorldPoint m{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            wrongCovers += cutter.covers(m) != prkos::geometry::covers(region, m);
        }
    };
    for (int k = 0; k < 20000; ++k) {
        const auto a = points[next() % points.size()];
        const auto b = points[next() % points.size()];
        // Mostly short segments, as the walking lines are cut, and some across the whole region.
        const double share = k % 10 == 0 ? 1 : .02;
        segment(a, {a.x + (b.x - a.x) * share, a.y + (b.y - a.y) * share});
    }
    for (const auto& ring : region) {
        for (size_t k = 0; k < ring.ring.size(); ++k) {
            segment(ring.ring[k], ring.ring[(k + 1) % ring.ring.size()]); // along an edge
        }
    }
    segment({29, 0}, {37, 0});  // along the shared top edges
    segment({31, -1}, {35, 3}); // through the shared corner
    segment({10, 1}, {10, 1});  // no length
    expect(crossed > 1000, "segments cross the region");
    expect(wrongCuts == 0, "a segment cutter cuts as crossingsAlong() (" + std::to_string(wrongCuts) +
                               " of " + std::to_string(segments) + " apart)");
    expect(wrongCovers == 0,
           "a segment cutter covers as covers() (" + std::to_string(wrongCovers) + " apart)");
    expect(prkos::geometry::RegionIndex(std::span<const LabelledRing>{}).covers({0, 0}) == false &&
               prkos::geometry::RegionIndex(region).covers({0, std::nan("")}) == false,
           "an empty index and a point without a height cover nothing");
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
    indexedQueries();
    if (failures == 0) {
        std::printf("polygon booleans: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
