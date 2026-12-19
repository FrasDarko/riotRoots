// Supports under platforms as pure geometry (prkos/procgen/buildings/supports.hpp): the three layouts
// reproduce the reference scenes, the outline they cast has the openings and the ends it should, and the
// depth of a rib follows profile E.
#include "prkos/procgen/buildings/supports.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {
using prkos::Ring;
using prkos::WorldPoint;
using namespace prkos::buildings;
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
bool near(WorldPoint p, WorldPoint q, double tolerance) {
    return std::hypot(p.x - q.x, p.y - q.y) <= tolerance;
}
double area(const Ring& ring) {
    double sum = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}
double widthOf(const SupportGraph& g, size_t a, size_t b) {
    for (const auto& e : g.edges) {
        if ((e.from == a && e.to == b) || (e.from == b && e.to == a)) {
            return e.widthM;
        }
    }
    return -1;
}
Cliff straight(double height) {
    return {height, [](double) { return 0.; }};
}
// How far above the level `top` the outline lies at `x`: its highest crossing of the vertical there within
// a metre above the top, as a height (0 on the top).
double heightAt(const std::vector<Ring>& outline, double x, double top) {
    double highest = top;
    for (const auto& ring : outline) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if ((a.x - x) * (b.x - x) > 0 || a.x == b.x) {
                continue;
            }
            const double y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
            if (y > top - 1 && y < highest) {
                highest = y;
            }
        }
    }
    return top - highest;
}
} // namespace

int main() {
    // The bridge of 96 m with anchors 15 and 10 m down: nodes A B C D E F G on each side.
    {
        const auto g = bridgeGraph(96, straight(15), straight(10), .36);
        expect(g.nodes.size() == 14, "a bridge has seven nodes a side");
        const auto &a = g.nodes[0], &b = g.nodes[1], &c = g.nodes[2], &d = g.nodes[3], &e = g.nodes[4],
                   &f = g.nodes[5], &gg = g.nodes[6];
        expect(near(a, {0, 15}, 1e-9) && near(b, {0, .55 * 15}, 1e-9) && near(c, {0, 0}, 1e-9),
               "the left anchors lie on the cliff at H and 0.55 H, the span ends at its edge");
        expect(near(d, {13, 0}, 1e-9) && near(f, {15, 6}, 1e-9) && near(gg, {-.36, 18}, 1e-9),
               "D at 13/96 of the span, F at (15/96 of it, 0.4 H), G at 1.2 H in the rock");
        expect(near(e, {38, 0}, .2) && near(g.nodes[11], {63, 0}, .2),
               "the main ribs meet the slab where the reference bridge has them (38 and 63)");
        expect(near(g.nodes[12], {81, 4}, 1e-9) && near(g.nodes[7], {96, 10}, 1e-9),
               "the right side mirrors the left with its own depth");
        expect(near(g.nodes[8], {96, 6}, .5) && near(g.nodes[13], {96.36, 13}, 1.01),
               "the right upper anchor and end lie near the reference (6 and 13 m down)");
        expect(std::abs(widthOf(g, 6, 0) - .62) < 1e-9 && std::abs(widthOf(g, 0, 1) - .90) < 1e-9 &&
                   std::abs(widthOf(g, 1, 2) - .70) < 1e-9 && std::abs(widthOf(g, 1, 3) - .42) < 1e-9 &&
                   std::abs(widthOf(g, 0, 5) - .53) < 1e-9 && std::abs(widthOf(g, 5, 4) - .48) < 1e-9 &&
                   std::abs(widthOf(g, 2, 3) - .34) < 1e-9,
               "the deeper side has the left widths of the reference");
        expect(std::abs(widthOf(g, 13, 7) - .61) < 1e-9 && std::abs(widthOf(g, 7, 8) - .80) < 1e-9 &&
                   std::abs(widthOf(g, 8, 10) - .36) < 1e-9 && std::abs(widthOf(g, 12, 11) - .44) < 1e-9 &&
                   std::abs(widthOf(g, 4, 11) - .34) < 1e-9,
               "the shallower side the right widths, the link between the main ribs 0.34");
        const auto wide = bridgeGraph(96, straight(15), straight(10), .72);
        expect(std::abs(widthOf(wide, 0, 1) - 1.8) < 1e-9, "another material scales the widths");
        const auto longer = bridgeGraph(192, straight(30), straight(20), .36);
        expect(std::abs(widthOf(longer, 0, 1) - .90) < 1e-9 && near(longer.nodes[3], {26, 0}, 1e-9),
               "a longer bridge moves its nodes, not its widths");

        const auto outline = supportOutline(g);
        expect(outline.size() == 5, "one outline and two closed openings on each side: " +
                                        std::to_string(outline.size()) + " rings");
        int holes = 0;
        for (size_t k = 0; k < outline.size(); ++k) {
            holes += area(outline[k]) < 0;
        }
        // Anchors off the face by a hair, or a face leaning a little: the ribs still run on through them.
        auto shifted = g;
        shifted.nodes[0].x += 3e-4;
        shifted.nodes[1].x += 3e-4;
        shifted.nodes[2].x -= 5e-4;
        auto leaning = g;
        leaning.nodes[0].x += .3;
        expect(supportOutline(shifted).size() == 5 && supportOutline(leaning).size() == 5,
               "nodes nearly in line keep every opening");
        expect(area(outline[0]) > 0 && holes == 4, "the outline runs clockwise, the openings the other way");
        // Under the span, between the main arches, the background stays open.
        bool open = true;
        for (const auto& ring : outline) {
            int crossings = 0;
            const WorldPoint p{48, 8};
            for (size_t k = 0; k < ring.size(); ++k) {
                const auto a1 = ring[k], b1 = ring[(k + 1) % ring.size()];
                if ((a1.y > p.y) != (b1.y > p.y) &&
                    p.x < a1.x + (p.y - a1.y) / (b1.y - a1.y) * (b1.x - a1.x)) {
                    ++crossings;
                }
            }
            open &= crossings % 2 == 0;
        }
        expect(open, "no middle column: the span is free");
    }
    // The cantilever of 29 m from a vertical face, 14 m deep, ribs 0.40 m.
    {
        const auto g = cantileverGraph(29, straight(14), .4);
        expect(g.nodes.size() == 8 && near(g.nodes[0], {0, 14}, 1e-9) && near(g.nodes[1], {0, 7}, 1e-9) &&
                   near(g.nodes[2], {0, 0}, 1e-9),
               "A, B and C on the face at H, 0.5 H and 0");
        expect(near(g.nodes[3], {.35 * 29, 0}, 1e-9) && near(g.nodes[4], {.83 * 29, 0}, 1e-9) &&
                   near(g.nodes[5], {.92 * 29, 0}, 1e-9) && near(g.nodes[6], {.38 * 29, .36 * 14}, 1e-9) &&
                   near(g.nodes[7], {-.4, 1.2 * 14}, 1e-9),
               "D, E, T on the slab, F under it, G a rib width into the rock");
        expect(std::abs(widthOf(g, 7, 0) - .6) < 1e-9 && std::abs(widthOf(g, 0, 1) - .84) < 1e-9 &&
                   std::abs(widthOf(g, 1, 2) - .66) < 1e-9 && std::abs(widthOf(g, 4, 5) - .3) < 1e-9 &&
                   std::abs(widthOf(g, 1, 3) - .38) < 1e-9 && std::abs(widthOf(g, 6, 4) - .448) < 1e-9,
               "the widths of the reference cantilever");
        const auto outline = supportOutline(g);
        expect(outline.size() == 3, "a cantilever keeps two closed openings");
        double far = -1e9;
        for (const auto& p : outline[0]) {
            far = std::max(far, p.x);
        }
        expect(far < 29 * .92 + .2 && far > 29 * .92, "its end stays short of the slab's free end");
    }
    // The column under the two rooms of the reference scene.
    {
        const std::vector<SupportArea> areas{{-16, -4, .42}, {-2, 10, .42}};
        const auto g = treeGraph({{-3, 13}}, areas, .36);
        expect(near(g.nodes[1], {-3, 7.7164}, 1e-9), "the main fork");
        expect(near(g.nodes[2], {-8.95, 3.33856}, 1e-9), "the left fork");
        expect(near(g.nodes[3], {-13.72, .42}, 1e-9) && near(g.nodes[4], {-6.28, .42}, 1e-9),
               "the two left contacts");
        const auto right =
            std::ranges::find_if(g.nodes, [](WorldPoint p) { return near(p, {2.95, 3.33856}, 1e-9); });
        expect(right != g.nodes.end(), "the right fork");
        const bool contacts =
            std::ranges::any_of(g.nodes, [](WorldPoint p) { return near(p, {.28, .42}, 1e-9); }) &&
            std::ranges::any_of(g.nodes, [](WorldPoint p) { return near(p, {7.72, .42}, 1e-9); });
        expect(contacts, "the two right contacts");
        expect(std::abs(widthOf(g, 0, 1) - 1.55 * .36 * std::sqrt(2.)) < 1e-12 &&
                   std::abs(widthOf(g, 1, 2) - 1.55 * .36) < 1e-12,
               "a rib carrying N areas is 1.55 √N rib widths wide");
        const auto outline = supportOutline(g);
        int holes = 0;
        for (const auto& ring : outline) {
            holes += area(ring) < 0;
        }
        expect(holes == 2, "one rounded window under each area: " + std::to_string(holes));
        // On the ground its foot spreads in two ribs, which only the ground hides.
        const size_t last = g.nodes.size() - 1;
        expect(near(g.nodes[last - 1], {-8, 13.6}, 1e-9) && near(g.nodes[last], {2, 13.6}, 1e-9) &&
                   std::abs(widthOf(g, 0, last - 1) - 1.5 * .36) < 1e-12 &&
                   std::abs(widthOf(g, 0, last) - 1.5 * .36) < 1e-12 && g.feet.empty(),
               "on the ground the foot spreads 5 m either way and 0.6 m into it, 1.5 rib widths wide");
    }
    // The same column standing on the top of a slab: no ribs along the top, the trunk widens into it.
    {
        const std::vector<SupportArea> areas{{-16, -4, .42}, {-2, 10, .42}};
        const double r = 1.55 * .36 * std::sqrt(2.) / 2; // the trunk's half width
        const auto ground = treeGraph(ColumnBase{{-3, 13}}, areas, .36);
        // A level top with room either way.
        const StandingSurface level{{{-10, 13}, {4, 13}}};
        const auto wide = treeGraph({-3, 13}, level, areas, .36);
        expect(wide.has_value(), "a top with room holds the column");
        if (wide) {
            expect(wide->nodes.size() == ground.nodes.size() - 2 &&
                       wide->edges.size() == ground.edges.size() - 2 &&
                       std::equal(wide->nodes.begin(), wide->nodes.end(), ground.nodes.begin()) &&
                       wide->contacts == ground.contacts,
                   "it is the column on the ground without the ribs along what it stands on");
            expect(std::ranges::count_if(wide->edges, [](const SupportEdge& e) { return e.from == 0; }) == 1,
                   "only the trunk leaves the foot");
            expect(wide->feet.size() == 1 && wide->feet[0].node == 0 && wide->feet[0].sinkM == .15 &&
                       near(wide->feet[0].surface.front(), {-3 - r - .8, 13}, 1e-6) &&
                       near(wide->feet[0].surface.back(), {-3 + r + .8, 13}, 1e-6),
                   "the foot covers the trunk's footprint and a joint's radius either side");
            const auto outline = supportOutline(*wide);
            double lowest = -1e300, left = 1e300, right = -1e300;
            for (const auto& ring : outline) {
                for (const auto p : ring) {
                    lowest = std::max(lowest, p.y);
                    if (p.y > 13 - .5) {
                        left = std::min(left, p.x);
                        right = std::max(right, p.x);
                    }
                }
            }
            expect(std::abs(lowest - 13.15) < 1e-6, "the outline closes 0.15 m inside the top: no cap");
            expect(std::abs(left - (-3 - r - .8)) < 1e-6 && std::abs(right - (-3 + r + .8)) < 1e-6,
                   "near the top the outline is as wide as the foot's stretch, no wider");
            // The flanks: the trunk's own width a metre up, landing on the top along its direction.
            expect(std::abs(heightAt(outline, -3 - r - .7, 13)) < .012 &&
                       std::abs(heightAt(outline, -3 + r + .7, 13)) < .012,
                   "0.1 m inside its landing a flank lies within a centimetre of the top: tangent to it");
            expect(heightAt(outline, -3 - r - .1, 13) > .3 && heightAt(outline, -3 + r + .1, 13) > .3,
                   "beside the trunk a flank stands well above the top");
        }
        // The top ends half a metre right of the axis: the foot moves in by the least that gives its
        // footprint and a joint room, the trunk leans to the first fork, the crown stays.
        const StandingSurface ending{{{-10, 13}, {-2.5, 13}}};
        const auto moved = treeGraph({-3, 13}, ending, areas, .36);
        expect(moved.has_value(), "a top that ends beside the axis still holds the column");
        if (moved && wide) {
            expect(near(moved->nodes[0], {-2.5 - 1.5 * r, 13}, 2e-3),
                   "the foot moves in until its footprint and half its half width fit before the end");
            expect(std::equal(moved->nodes.begin() + 1, moved->nodes.end(), wide->nodes.begin() + 1) &&
                       moved->contacts == wide->contacts && moved->edges == wide->edges,
                   "the forks and the contacts on the slab above stay where they were");
            expect(moved->feet.size() == 1 && near(moved->feet[0].surface.back(), {-2.5, 13}, 1e-9) &&
                       moved->feet[0].surface.front().x < moved->nodes[0].x - r - .79,
                   "the short flank ends with the top, the other keeps its length");
            double right = -1e300, lowest = -1e300;
            for (const auto& ring : supportOutline(*moved)) {
                for (const auto p : ring) {
                    lowest = std::max(lowest, p.y);
                    if (p.y > 13 - .5) {
                        right = std::max(right, p.x);
                    }
                }
            }
            expect(right <= -2.5 + 1e-6 && lowest < 13.15 + 1e-6,
                   "nothing of the foot reaches past the end of the top or deeper into it");
        }
        // No room for the footprint anywhere: no column.
        const StandingSurface narrow{{{-3.3, 13}, {-2.7, 13}}};
        expect(!treeGraph({-3, 13}, narrow, areas, .36), "a top narrower than the footprint holds none");
        expect(!treeGraph({-3, 13}, level, {}, .36), "nothing to carry: none");
        // A sloping top: the vertical trunk stays vertical and covers more of it.
        const StandingSurface slope{{{-10, 14.4}, {4, 11.6}}};
        const auto sloped = treeGraph({-3, 13}, slope, areas, .36);
        expect(sloped.has_value(), "a sloping top holds the column");
        if (sloped) {
            const double length = std::hypot(1, .2);
            const WorldPoint t{1 / length, -.2 / length}, n{-.2 / length, -1 / length}; // along it, out of it
            const double half = r * length + .8;                                        // r / |v · n|
            expect(near(sloped->nodes[0], {-3, 13}, 1e-6), "a vertical column does not tilt");
            expect(sloped->feet.size() == 1 &&
                       near(sloped->feet[0].surface.front(), {-3 - half * t.x, 13 - half * t.y}, 1e-6) &&
                       near(sloped->feet[0].surface.back(), {-3 + half * t.x, 13 + half * t.y}, 1e-6),
                   "on a slope the footprint is r / |v . n| either side");
            bool within = true;
            for (const auto& ring : supportOutline(*sloped)) {
                for (const auto p : ring) {
                    const double out = (p.x + 3) * n.x + (p.y - 13) * n.y,
                                 by = (p.x + 3) * t.x + (p.y - 13) * t.y;
                    within = within && out > -.15 - 1e-6 && (out > .5 || std::abs(by) < half + 1e-6);
                }
            }
            expect(within, "the outline stays within the foot's stretch near the top, and 0.15 m inside it");
        }
        // Mirrored, the mirror image.
        std::vector<SupportArea> flipped{{-10, 2, .42}, {4, 16, .42}};
        const StandingSurface endingLeft{{{2.5, 13}, {10, 13}}};
        const auto mirrored = treeGraph({3, 13}, endingLeft, flipped, .36);
        expect(mirrored && moved && mirrored->nodes.size() == moved->nodes.size() &&
                   std::ranges::all_of(mirrored->nodes,
                                       [&](WorldPoint p) {
                                           return std::ranges::any_of(moved->nodes, [&](WorldPoint q) {
                                               return near(p, {-q.x, q.y}, 1e-9);
                                           });
                                       }),
               "mirrored, the foot and the crown are the mirror image");
    }
    // A free end: the cap reaches half a width past the last node.
    {
        SupportGraph g{{{0, 0}, {10, 0}}, {{0, 1, .36}}, {}};
        const auto outline = supportOutline(g);
        double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;
        for (const auto& p : outline.front()) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
        expect(outline.size() == 1 && std::abs(left + .18) < 2e-3 && std::abs(right - 10.18) < 2e-3 &&
                   std::abs(top + .18) < 1e-9 && std::abs(bottom - .18) < 1e-9,
               "a rib 0.36 m wide ends 0.18 m past its node");
    }
    // Profile E: a straight rib 0.36 m wide is about 0.30 m deep, rounded to its rim.
    {
        const Ring strip{{0, -.18}, {6, -.18}, {6, .18}, {0, .18}};
        SurfaceSettings settings;
        settings.cellM = .03;
        const auto triangles = supportSurface(std::span{&strip, 1}, settings, {});
        expect(!triangles.empty() && triangles.size() % 3 == 0, "the face is triangles");
        auto depthAt = [&](WorldPoint p) {
            float best = std::numeric_limits<float>::infinity(), z = 0;
            for (const auto& v : triangles) {
                const float d = std::hypot(v.x - float(p.x), v.y - float(p.y));
                if (d < best) {
                    best = d;
                    z = v.depth;
                }
            }
            return double(z);
        };
        const double middle = settings.middleM - depthAt({3, 0});
        expect(std::abs(2 * middle - .30) < .015, "0.30 m deep in the middle: " + std::to_string(2 * middle));
        const double expected = supportHalfThickness(std::sqrt(.18 * .18 - .09 * .09), settings.limitM);
        expect(std::abs(settings.middleM - depthAt({3, .09}) - expected) < .006,
               "the depth follows 2u = a² − s² across the rib");
        bool rim = false;
        for (const auto& v : triangles) {
            rim |= std::abs(std::abs(v.y) - .18f) < 1e-3f && std::abs(v.normal[2]) < 1e-3f;
        }
        expect(rim, "at the rim the front meets the back: the normal lies in the plane");
        // The rock hides what lies in it.
        const auto clipped =
            supportSurface(std::span{&strip, 1}, settings, [](WorldPoint p) { return p.x < 2; });
        expect(std::ranges::all_of(clipped, [](const SurfaceVertex& v) { return v.x >= 1.99f; }) &&
                   std::ranges::any_of(clipped, [](const SurfaceVertex& v) { return v.x < 2.01f; }),
               "a support ends at the face of the rock");
    }
    // The C bend: R at the contact, nothing at its foot or beyond its reach.
    {
        const SlabBend bend{{0, 0}, {1, 0}};
        const std::vector<SlabBend> bends{bend};
        expect(std::abs(supportShift({0, 0}, bends) - 1.04) < 1e-12, "S = R at the contact");
        expect(std::abs(supportShift({0, 2.4}, bends)) < 1e-12, "nothing at the foot of the bend");
        expect(std::abs(supportShift({4, .1}, bends)) < 1e-12, "nothing beyond its reach");
        const double half = supportShift({0, 1.2}, bends);
        expect(half > 0 && half < 1.04 * .2, "a quarter circle between");
        const std::vector<SlabBend> two{bend, {{1, 0}, {1, 0}}};
        expect(std::abs(supportShift({.5, 0}, two) - std::max(supportShift({.5, 0}, bends), 0.)) < 1.04 &&
                   supportShift({.5, 0}, two) <= 1.04,
               "of two bends the larger shift, never their sum");
    }
    // A rib standing on a roof, joined to it: the roof hides what lies in it, and round the joint the
    // front comes forward into the roof as one cast (the smooth union); far from it nothing changes.
    {
        const double k = .35;
        expect(std::abs(supportBlend(0, k) - k) < 1e-12 && std::abs(supportBlend(k / 4, k) - k / 4) < 1e-12 &&
                   supportBlend(k, k) == 0 && supportBlend(2 * k, k) == 0 && supportBlend(.1, 0) == 0,
               "the blend is k at the solid, k / 4 where both faces lie k / 4 off, nothing from k out");
        expect(supportBlend(.01, k) - supportBlend(.02, k) >
                   10 * (supportBlend(k - .02, k) - supportBlend(k - .01, k)),
               "the blend runs into the solid steeply and leaves the face flat");
        const Ring rib{{-.2, -3}, {.2, -3}, {.2, .3}, {-.2, .3}};
        const Ring roof{{-3, 0}, {3, 0}, {3, .5}, {-3, .5}};
        SurfaceSettings alone;
        alone.cellM = .04;
        auto joined = alone;
        joined.joined = {roof};
        joined.joints = {{{0, 0}, k, .5}};
        const auto bare = supportSurface(std::span{&rib, 1}, alone, {});
        const auto blended = supportSurface(std::span{&rib, 1}, joined, {});
        expect(!blended.empty() &&
                   std::ranges::none_of(blended, [](const SurfaceVertex& v) { return v.y > 1e-4; }),
               "nothing of the rib in the roof is drawn");
        const auto frontAt = [](const std::vector<SurfaceVertex>& t, double y) {
            double front = 1e9;
            for (const auto& v : t) {
                if (std::abs(v.x) < .03 && std::abs(v.y - y) < .025) {
                    front = std::min(front, double(v.depth));
                }
            }
            return front;
        };
        const double forward = frontAt(bare, -.1) - frontAt(blended, -.1);
        expect(std::abs(forward - supportBlend(.1, k)) < .02,
               "0.1 m above the roof the front comes forward by the blend");
        expect(std::abs(frontAt(bare, -2.5) - frontAt(blended, -2.5)) < 1e-6,
               "far from the joint nothing changes");
        double up = 0;
        int count = 0;
        for (const auto& v : blended) {
            if (std::abs(v.x) < .1 && v.y > -.05) {
                up += v.normal[1];
                ++count;
            }
        }
        expect(count > 0 && up / count < -.5, "at the roof the rib's face turns to the roof's");
        auto unblended = joined;
        unblended.joints.clear();
        const auto cut = supportSurface(std::span{&rib, 1}, unblended, {});
        expect(std::ranges::none_of(cut, [](const SurfaceVertex& v) { return v.y > 1e-4; }) &&
                   std::abs(frontAt(bare, -.1) - frontAt(cut, -.1)) < 1e-6,
               "joined with no blend, the roof still hides the rib, and its front stays");
    }
    if (failures == 0) {
        std::puts("supports: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
