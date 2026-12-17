// Buildings cast from rectangles (riot/procgen/buildings): the shapes the generator must give, the
// structure rooms share, and that the casting never changes what a player walks on.
#include "riot/geometry/polygonChecks.hpp"
#include "riot/procgen/buildings/extrusion.hpp"
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {
using riot::Bounds;
using riot::Ring;
using riot::WorldPoint;
using riot::buildings::Room;
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
double segmentDistance(WorldPoint p, WorldPoint a, WorldPoint b) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    const double t = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0., 1.) : 0.;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}
double distanceToRing(WorldPoint p, const Ring& ring) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < ring.size(); ++k) {
        best = std::min(best, segmentDistance(p, ring[k], ring[(k + 1) % ring.size()]));
    }
    return best;
}
bool insideOutline(const riot::buildings::Building& b, WorldPoint p) {
    int count = 0;
    for (const auto& ring : b.outline) {
        count += riot::insidePolygon(p, ring) ? 1 : 0;
    }
    return count % 2 == 1;
}
// Every ring is simple, every hollow lies inside the cast outline and keeps most of a wall's
// thickness from it, and floors are exactly where the rooms were drawn.
void checkCast(const std::vector<Room>& rooms, const riot::buildings::Style& style, const char* name) {
    const auto built = riot::buildings::generate(rooms, style);
    for (const auto& b : built) {
        for (const auto& ring : b.outline) {
            expect(riot::geometry::simple(ring), std::string(name) + ": the cast outline is simple");
        }
        for (const auto& hollow : b.hollows) {
            expect(riot::geometry::simple(hollow.outline), std::string(name) + ": a hollow is simple");
            double thinnest = std::numeric_limits<double>::infinity();
            for (const auto p : hollow.outline) {
                expect(insideOutline(b, p), std::string(name) + ": a hollow lies inside the outline");
                for (const auto& ring : b.outline) {
                    thinnest = std::min(thinnest, distanceToRing(p, ring));
                }
            }
            expect(thinnest >= .8 * style.wallM,
                   std::string(name) + ": a wall keeps its thickness (" + std::to_string(thinnest) + " m)");
        }
        for (const auto& floor : b.floors) {
            const auto room = std::ranges::find(rooms, floor.id, &Room::id);
            expect(floor.points.front().y == room->bounds.bottom &&
                       floor.points.back().y == room->bounds.bottom,
                   std::string(name) + ": a floor lies where it was drawn");
        }
    }
}
} // namespace

int main() {
    using riot::buildings::generate;
    using riot::buildings::Joint;
    const riot::buildings::Style style;
    const double wall = style.wallM;

    // A small room on its own: one outline, one hollow, nothing shared.
    {
        const std::vector<Room> rooms{{u"cell", {0, 4, -3, 0}}};
        const auto built = generate(rooms, style);
        expect(built.size() == 1 && built[0].footprint.size() == 1 && built[0].hollows.size() == 1,
               "a lone room is one building with one hollow");
        const auto& b = built[0];
        expect(b.footprint[0] ==
                   Ring{{-wall / 2, -3}, {4 + wall / 2, -3}, {4 + wall / 2, wall}, {-wall / 2, wall}},
               "its footprint is its rectangle with half a wall at each side and a slab under it");
        expect(b.hollows[0].box ==
                   Ring{{wall / 2, -3 + wall}, {4 - wall / 2, -3 + wall}, {4 - wall / 2, 0}, {wall / 2, 0}},
               "its hollow is the rectangle less the structure");
        expect(b.boundaries.empty() && b.floors.size() == 1, "a lone room shares nothing and has a floor");
        expect(b.bounds.left >= -wall / 2 - style.maxSwellM &&
                   b.bounds.right <= 4 + wall / 2 + style.maxSwellM && b.bounds.top >= -3 - style.maxSwellM,
               "the cast outline stays close to the footprint");
    }
    // A wide hall: the walking surface is flat from wall to wall.
    {
        const std::vector<Room> rooms{{u"hall", {0, 30, -6, 0}}};
        const auto b = generate(rooms, style).front();
        double low = INFINITY, high = -INFINITY;
        for (const auto p : b.hollows[0].outline) {
            expect(p.y <= 0, "nothing of a hall's hollow lies below its floor");
            if (p.y == 0) {
                low = std::min(low, p.x);
                high = std::max(high, p.x);
            }
        }
        // A cove is at least coveM; under a strongly rounded outer corner it follows that corner.
        expect(low >= wall / 2 + style.coveM - 1e-9 && low <= wall / 2 + 1 && high >= 30 - wall / 2 - 1,
               "a hall's floor runs flat between its coves (" + std::to_string(low) + " to " +
                   std::to_string(high) + ")");
        expect(b.outline[0].size() > 40, "a long face is bowed: points along it");
    }
    // A tower: four rooms one above the other share three decks.
    {
        std::vector<Room> rooms;
        for (int k = 0; k < 4; ++k) {
            rooms.push_back({riot::Id(u"storey-") + char16_t(u'0' + k), {0, 6, -4. * (k + 1), -4. * k}});
        }
        const auto built = generate(rooms, style);
        expect(built.size() == 1 && built[0].hollows.size() == 4 && built[0].footprint[0].size() == 4,
               "a tower is one building of four hollows");
        int decks = 0;
        for (const auto& shared : built[0].boundaries) {
            decks += shared.joint == Joint::Deck;
            if (shared.joint == Joint::Deck) {
                // The deck is the upper room's floor: the room above stands on the shared line.
                const auto upper = std::ranges::find(rooms, shared.first, &Room::id);
                expect(upper->bounds.bottom == shared.a.y, "a deck's first room is the one above it");
            }
        }
        expect(decks == 3, "three decks, one between each pair of storeys");
        checkCast(rooms, style, "tower");
    }
    // An H: two wings and a bridge half way up keep both notches open.
    {
        const std::vector<Room> rooms{
            {u"west", {0, 4, -12, 0}}, {u"east", {10, 14, -12, 0}}, {u"bridge", {4, 10, -8, -4}}};
        const auto built = generate(rooms, style);
        expect(built.size() == 1 && built[0].footprint.size() == 1 && built[0].footprint[0].size() == 12,
               "an H is one building whose footprint has twelve corners");
        int partitions = 0;
        for (const auto& shared : built[0].boundaries) {
            partitions += shared.joint == Joint::Partition;
        }
        expect(partitions == 2, "the bridge shares one partition with each wing");
        expect(!insideOutline(built[0], {7, -10}) && !insideOutline(built[0], {7, -1}),
               "the notches above and below the bridge stay open");
        checkCast(rooms, style, "H");
    }
    // Two rooms side by side share one partition, a wall thick, centred on their shared edge.
    {
        const std::vector<Room> rooms{{u"a", {0, 6, -4, 0}}, {u"b", {6, 14, -4, 0}}};
        const auto b = generate(rooms, style).front();
        expect(b.boundaries.size() == 1 && b.boundaries[0].joint == Joint::Partition &&
                   b.boundaries[0].first == u"a" && b.boundaries[0].a == WorldPoint{6, -4},
               "one partition between rooms side by side, left room first");
        expect(b.hollows.size() == 2 && b.hollows[0].box[1].x == 6 - wall / 2 &&
                   b.hollows[1].box[0].x == 6 + wall / 2,
               "the partition is one wall thick");
        expect(b.footprint[0].size() == 4, "the shared edge leaves no trace in the footprint");
    }
    // Separate buildings: apart, or touching only at a corner.
    {
        const std::vector<Room> apart{{u"a", {0, 4, -3, 0}}, {u"b", {6, 10, -3, 0}}};
        expect(generate(apart, style).size() == 2, "rooms that do not touch are separate buildings");
        const std::vector<Room> corner{{u"a", {0, 4, -3, 0}}, {u"b", {4, 8, -6, -3}}};
        expect(generate(corner, style).size() == 2, "rooms touching at a corner are separate buildings");
    }
    // A tunnel joins two complexes into one.
    {
        std::vector<Room> rooms{{u"a", {0, 6, -5, 0}}, {u"b", {20, 26, -5, 0}}};
        expect(generate(rooms, style).size() == 2, "two complexes apart");
        rooms.push_back({u"tunnel", {6, 20, -2.5, 0}});
        const auto built = generate(rooms, style);
        expect(built.size() == 1 && built[0].boundaries.size() == 2,
               "a tunnel joins them with two partitions");
        checkCast(rooms, style, "tunnel");
    }
    // Rooms around a court: the court stays open, as a hole of the footprint.
    {
        const std::vector<Room> rooms{{u"n", {0, 12, -10, -7}},
                                      {u"s", {0, 12, -3, 0}},
                                      {u"w", {0, 3, -7, -3}},
                                      {u"e", {9, 12, -7, -3}}};
        const auto built = generate(rooms, style);
        expect(built.size() == 1 && built[0].footprint.size() == 2 && built[0].outline.size() == 2,
               "a court is a hole of the footprint and of the outline");
        expect(!insideOutline(built[0], {6, -5}), "the court stays open");
        checkCast(rooms, style, "court");
    }
    // An irregular complex: rooms of many sizes, offset in height, joined into one honeycomb.
    const std::vector<Room> complex{{u"hall", {0, 14, -6, 0}},      {u"store", {14, 19, -4, 0}},
                                    {u"office", {14, 19, -7, -4}},  {u"loft", {3, 10, -10, -6}},
                                    {u"stair", {10, 12, -12, -6}},  {u"lookout", {19, 23, -9.5, -6.5}},
                                    {u"cellar", {-5, 0, -3.5, 0.5}}};
    {
        const auto built = generate(complex, style);
        expect(built.size() == 1 && built[0].hollows.size() == complex.size(),
               "an irregular complex is one building");
        checkCast(complex, style, "complex");
        expect(generate(complex, style) == built, "the same rooms give the same building");
    }
    // The casting is for the eye: another style changes the outline, never what a player walks on.
    {
        auto loose = style;
        loose.rounding = .5;
        loose.swell = .08;
        loose.maxSwellM = 1;
        loose.coveM = .6;
        loose.vault = .45;
        loose.seed = 99;
        const auto a = generate(complex, style).front(), b = generate(complex, loose).front();
        expect(a.footprint == b.footprint && a.floors == b.floors && a.solid == b.solid &&
                   a.boundaries == b.boundaries,
               "the footprint, floors, solid and shared boundaries do not depend on the casting");
        expect(a.outline != b.outline, "the casting changes the outline");
        checkCast(complex, loose, "complex, loosely cast");
    }
    // Depth: rear walls first, faces running back, then the section and its bevel.
    {
        const auto built = generate(complex, style);
        const auto mesh = riot::buildings::extrude(built, style, riot::Perspective{});
        expect(!mesh.vertices.empty() && mesh.vertices.size() % 3 == 0, "the mesh is triangles");
        auto rank = [](riot::buildings::Face f) {
            using F = riot::buildings::Face;
            return f == F::Rear ? 0 : f == F::Side || f == F::Inner ? 1 : f == F::Front ? 2 : 3;
        };
        bool ordered = true, rear = false, inner = false;
        for (size_t i = 1; i < mesh.vertices.size(); ++i) {
            ordered &= rank(mesh.vertices[i - 1].face) <= rank(mesh.vertices[i].face);
        }
        for (const auto& v : mesh.vertices) {
            rear |= v.face == riot::buildings::Face::Rear;
            inner |= v.face == riot::buildings::Face::Inner;
        }
        expect(ordered && rear && inner, "rear walls, faces running back, section and bevel, in that order");
        const double lift = riot::Perspective{}.rise * style.depthM;
        expect(std::abs(mesh.bounds.top - (built[0].bounds.top - lift + riot::walkFrontM)) < 1e-4,
               "the back is drawn higher by the view's rise");
        const riot::buildings::MeshVertex up{0, 0, 0, {0, -1, 0}, riot::buildings::Face::Side};
        const riot::buildings::MeshVertex down{0, 0, 0, {0, 1, 0}, riot::buildings::Face::Side};
        const std::array<float, 3> sun{-.39f, -.84f, .37f};
        expect(riot::buildings::lightness(up, sun) > riot::buildings::lightness(down, sun),
               "a roof is lighter than an underside");
    }
    if (failures == 0) {
        std::puts("buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
