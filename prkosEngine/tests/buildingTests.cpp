// Buildings cast from rectangles (prkos/procgen/buildings): the shapes the generator must give, the
// structure rooms share, the openings through it, and that the casting never changes what a player
// walks on.
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>

namespace {
using prkos::Bounds;
using prkos::Ring;
using prkos::WorldPoint;
using prkos::buildings::Room;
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
bool insideOutline(const prkos::buildings::Building& b, WorldPoint p) {
    int count = 0;
    for (const auto& ring : b.outline) {
        count += prkos::insidePolygon(p, ring) ? 1 : 0;
    }
    return count % 2 == 1;
}
// Where a ring crosses a vertical line: its highest crossing (the least y).
double topAt(const Ring& ring, double x) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        if (a.x != b.x && (a.x - x) * (b.x - x) <= 0) {
            best = std::min(best, a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x));
        }
    }
    return best;
}
// Where a ring crosses a horizontal line: its rightmost crossing.
double rightAt(const Ring& ring, double y) {
    double best = -std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        if (a.y != b.y && (a.y - y) * (b.y - y) <= 0) {
            best = std::max(best, a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y));
        }
    }
    return best;
}
// The rings of a building's cast section that face into it on every edge: its rooms, with the passages
// and hatches between them.
std::vector<Ring> holes(const prkos::buildings::Building& b) {
    std::vector<Ring> found;
    for (const auto& part : b.section) {
        if (std::ranges::all_of(part.inner, [](bool inner) { return inner; })) {
            found.push_back(part.ring);
        }
    }
    return found;
}
// The sharpest turn of a ring from one segment to the next, in degrees.
double sharpestTurn(const Ring& ring) {
    double sharpest = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()], c = ring[(k + 2) % ring.size()];
        const double turn = std::atan2((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x),
                                       (b.x - a.x) * (c.x - b.x) + (b.y - a.y) * (c.y - b.y));
        sharpest = std::max(sharpest, std::abs(turn) * 180 / std::numbers::pi);
    }
    return sharpest;
}
// Every ring is simple, the section knows which of its edges face in, every room's hollow lies inside
// the cast outline and keeps most of a wall's thickness from it, and floors are exactly where the rooms
// were drawn.
void checkCast(const std::vector<Room>& rooms, const prkos::buildings::Style& style, const char* name,
               std::span<const prkos::Path> ground = {}) {
    const auto built = prkos::buildings::generate(rooms, style, {}, ground);
    for (const auto& b : built) {
        for (const auto& ring : b.outline) {
            expect(prkos::geometry::simple(ring), std::string(name) + ": the cast outline is simple");
        }
        for (const auto& part : b.section) {
            expect(prkos::geometry::simple(part.ring), std::string(name) + ": the cast section is simple");
            expect(part.inner.size() == part.ring.size(),
                   std::string(name) + ": every edge is outside or in");
        }
        for (const auto& hole : holes(b)) {
            double thinnest = std::numeric_limits<double>::infinity();
            for (const auto p : hole) {
                expect(insideOutline(b, p), std::string(name) + ": a hollow lies inside the outline");
                for (const auto& ring : b.outline) {
                    thinnest = std::min(thinnest, distanceToRing(p, ring));
                }
            }
            expect(thinnest >= .8 * std::min(style.wallM, style.partitionM),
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
// Whether a point lies in a building's exact solid (its rings, holes included, even-odd).
bool inSolid(const prkos::buildings::Building& b, WorldPoint p) {
    int count = 0;
    for (const auto& ring : b.solid) {
        count += prkos::insidePolygon(p, ring) ? 1 : 0;
    }
    return count % 2 == 1;
}
// Whether a point lies in the exact space of a building's tunnels.
bool inTunnel(const prkos::buildings::Building& b, WorldPoint p) {
    return std::ranges::any_of(b.tunnelSpace, [&](const Ring& r) { return prkos::insidePolygon(p, r); });
}
// How far a point lies from a tunnel's drawn line.
double offLine(const prkos::buildings::Tunnel& t, WorldPoint p) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k + 1 < t.points.size(); ++k) {
        best = std::min(best, segmentDistance(p, t.points[k].at, t.points[k + 1].at));
    }
    return best;
}
// Every cast ring is simple and every edge says where it faces and how deep it runs; the floors of a
// tunnel drawn as its floor lie on its line, with free space above them.
void checkTunnels(const std::vector<Room>& rooms, std::span<const prkos::buildings::Tunnel> tunnels,
                  const char* name, std::span<const prkos::Path> ground = {}) {
    const prkos::buildings::Style style;
    const auto built = prkos::buildings::generate(rooms, style, {}, ground, tunnels);
    expect(built == prkos::buildings::generate(rooms, style, {}, ground, tunnels),
           std::string(name) + ": the same input casts the same buildings");
    for (const auto& b : built) {
        for (const auto& part : b.section) {
            expect(prkos::geometry::simple(part.ring), std::string(name) + ": the cast section is simple");
            expect(part.inner.size() == part.ring.size() && part.depth.size() == part.ring.size(),
                   std::string(name) + ": every edge says where it faces and how deep it runs");
        }
        for (const auto& floor : b.floors) {
            const auto tunnel = std::ranges::find(tunnels, floor.id, &prkos::buildings::Tunnel::id);
            if (tunnel == tunnels.end()) {
                continue;
            }
            for (size_t k = 0; k + 1 < floor.points.size(); ++k) {
                const auto a = floor.points[k], c = floor.points[k + 1];
                expect(c.x > a.x, std::string(name) + ": a tunnel's floor runs left to right");
                const WorldPoint middle{(a.x + c.x) / 2, (a.y + c.y) / 2};
                expect(!inSolid(b, {middle.x, middle.y - .01}) && inSolid(b, {middle.x, middle.y + .01}),
                       std::string(name) + ": a floor has free space above it and structure under it");
                if (tunnel->line == prkos::buildings::TunnelLine::Floor &&
                    !prkos::buildings::isShaft(tunnel->points.front().at, tunnel->points.back().at)) {
                    expect(offLine(*tunnel, a) < 1e-9 || offLine(*tunnel, c) < 1e-9 ||
                               std::abs(a.y - c.y) < 1e-9,
                           std::string(name) + ": a tunnel's floor is its drawn line");
                }
            }
        }
    }
}
} // namespace

int main() {
    using prkos::buildings::generate;
    using prkos::buildings::Joint;
    const prkos::buildings::Style style;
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
        expect(b.openings.empty() && b.section.size() == 2 && b.section[0].ring == b.outline[0] &&
                   std::ranges::none_of(b.section[0].inner, [](bool in) { return in; }),
               "with no opening the section's outside is the cast outline");
        expect(b.bounds.left >= -wall / 2 - style.maxSwellM &&
                   b.bounds.right <= 4 + wall / 2 + style.maxSwellM && b.bounds.top >= -3 - style.maxSwellM,
               "the cast outline stays close to the footprint");
    }
    // A wide hall: the walking surface is flat from wall to wall.
    {
        const std::vector<Room> rooms{{u"hall", {0, 30, -6, 0}}};
        const auto b = generate(rooms, style).front();
        double low = INFINITY, high = -INFINITY;
        const auto hollow = holes(b).at(0);
        for (const auto p : hollow) {
            expect(p.y <= 0, "nothing of a hall's hollow lies below its floor");
            if (p.y == 0) {
                low = std::min(low, p.x);
                high = std::max(high, p.x);
            }
        }
        // A cove is at least coveM; under the building's rounded foot it runs as far as keeps the foot
        // its thickness.
        expect(low >= wall / 2 + style.coveM - 1e-9 && low <= wall / 2 + 1 && high >= 30 - wall / 2 - 1,
               "a hall's floor runs flat between its coves (" + std::to_string(low) + " to " +
                   std::to_string(high) + ")");
        expect(b.outline[0].size() > 40, "a long face is bowed: points along it");
    }
    // A tower: four rooms one above the other share three decks.
    {
        std::vector<Room> rooms;
        for (int k = 0; k < 4; ++k) {
            rooms.push_back({prkos::Id(u"storey-") + char16_t(u'0' + k), {0, 6, -4. * (k + 1), -4. * k}});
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
    // Two rooms side by side share one partition, centred on their shared edge.
    {
        const std::vector<Room> rooms{{u"a", {0, 6, -4, 0}}, {u"b", {6, 14, -4, 0}}};
        const auto b = generate(rooms, style).front();
        expect(b.boundaries.size() == 1 && b.boundaries[0].joint == Joint::Partition &&
                   b.boundaries[0].first == u"a" && b.boundaries[0].a == WorldPoint{6, -4},
               "one partition between rooms side by side, left room first");
        expect(b.hollows.size() == 2 && b.hollows[0].box[1].x == 6 - style.partitionM / 2 &&
                   b.hollows[1].box[0].x == 6 + style.partitionM / 2 && b.hollows[0].box[0].x == wall / 2,
               "the partition is a partition thick, the outer walls a wall");
        expect(b.footprint[0].size() == 4, "the shared edge leaves no trace in the footprint");
        // Yet the outline knows it: the roof is two rooms' sides meeting at the partition, and the
        // outline draws in there, between the two rooms' swellings.
        const auto roofs = std::ranges::count_if(
            b.sides, [](const prkos::buildings::Side& side) { return side.a.y == -4 && side.b.y == -4; });
        expect(roofs == 2 &&
                   std::ranges::count(b.sides, prkos::buildings::Side{u"a", {-wall / 2, -4}, {6, -4}}) &&
                   std::ranges::count(b.sides, prkos::buildings::Side{u"b", {6, -4}, {14 + wall / 2, -4}}),
               "the roof is divided between the rooms at the partition");
        const auto& outline = b.outline[0];
        expect(topAt(outline, 6) > topAt(outline, 3) && topAt(outline, 6) > topAt(outline, 10),
               "the roof draws in where the rooms meet (" + std::to_string(topAt(outline, 3)) + ", " +
                   std::to_string(topAt(outline, 6)) + ", " + std::to_string(topAt(outline, 10)) + ")");
        expect(topAt(outline, 6) < -4 + .5 * wall,
               "the waist is shallow: the roof keeps most of its thickness");
        auto plain = style;
        plain.jointPinch = 0;
        plain.cellDefinition = 0;
        const auto smooth = generate(rooms, plain).front().outline[0];
        expect(topAt(smooth, 6) < topAt(outline, 6), "without cell definition or pinches there is no waist");
        expect(sharpestTurn(outline) < 15,
               "the outline turns smoothly (" + std::to_string(sharpestTurn(outline)) + " degrees)");
    }
    // A small room is cast almost as a capsule, a hall with long calm faces and wide end roundings, a
    // tall room with bulging walls.
    {
        const auto cell = generate(std::vector<Room>{{u"cell", {0, 4, -3, 0}}}, style).front().outline[0];
        const auto hall = generate(std::vector<Room>{{u"hall", {0, 30, -6, 0}}}, style).front().outline[0];
        // How far the outline stays off the footprint's upper corner, as a share of the room's height.
        const double small = distanceToRing({-wall / 2, -3}, cell) / 3,
                     large = distanceToRing({-wall / 2, -6}, hall) / 6;
        expect(small > 1.3 * large, "a small room's corners are rounder than a hall's (" +
                                        std::to_string(small) + ", " + std::to_string(large) + ")");
        expect(distanceToRing({-wall / 2, -6}, hall) > .75, "a hall's ends round widely");
        double calm = 0;
        for (double x = 8; x <= 22; x += .5) {
            calm = std::max(calm, std::abs(topAt(hall, x) - topAt(hall, x + .5)));
        }
        expect(calm < .05, "a hall's roof is calm: it hardly rises or falls along its middle");
        expect(sharpestTurn(cell) < 15 && sharpestTurn(hall) < 15, "small rooms and halls turn smoothly");
        const auto tower = generate(std::vector<Room>{{u"tower", {0, 4, -12, 0}}}, style).front().outline[0];
        expect(rightAt(tower, -6) > 4 + wall / 2 + .1, "a tall room's walls bulge");
    }
    // Straight walls keep their thickness; the structure thickens towards the middle of a rounded corner,
    // to (1 + cornerThickening) walls, and not at all without thickening.
    {
        const std::vector<Room> rooms{{u"hall", {0, 30, -6, 0}}};
        const auto thickness = [&](const prkos::buildings::Style& cast) {
            const auto b = generate(rooms, cast).front();
            const auto hollow = holes(b).at(0);
            double roof = topAt(hollow, 15) - topAt(b.outline[0], 15), corner = 0;
            for (const auto p : hollow) {
                if (p.x < 4 && p.y < -2) {
                    corner = std::max(corner, distanceToRing(p, b.outline[0]));
                }
            }
            return std::pair{roof, corner};
        };
        const auto [roof, corner] = thickness(style);
        expect(std::abs(roof - wall) < .01, "a roof keeps its thickness (" + std::to_string(roof) + " m)");
        expect(std::abs(corner - (1 + style.cornerThickening) * wall) < .1 * wall,
               "a rounded corner thickens towards its middle (" + std::to_string(corner) + " m)");
        auto even = style;
        even.cornerThickening = 0;
        const auto [evenRoof, evenCorner] = thickness(even);
        expect(std::abs(evenRoof - wall) < .01 && std::abs(evenCorner - wall) < .05 * wall,
               "without thickening the structure keeps its thickness round the corner (" +
                   std::to_string(evenCorner) + " m)");
    }
    // Where rooms join, the structure thickens most: the haunches over a partition and the cove
    // between two storeys outside widen with the thickening.
    {
        const std::vector<Room> rooms{{u"low", {0, 8, -4, 0}}, {u"high", {8, 14, -8, 0}}};
        auto even = style, strong = style;
        even.cornerThickening = 0;
        strong.cornerThickening = 1;
        even.autoPassages = strong.autoPassages = false; // the whole partition, not its lintel
        const auto a = generate(rooms, even).front(), b = generate(rooms, strong).front();
        const WorldPoint haunch{8 - style.partitionM / 2, -4 + wall}, cove{8 - wall / 2, -4};
        const auto hollow = [&](const prkos::buildings::Building& k) {
            for (const auto& hole : holes(k)) {
                if (prkos::insidePolygon({4, -2}, hole)) {
                    return hole; // the low room's
                }
            }
            return Ring{};
        };
        expect(distanceToRing(haunch, hollow(b)) > distanceToRing(haunch, hollow(a)) + .1,
               "the haunch where a partition joins the roof widens");
        expect(distanceToRing(cove, b.outline[0]) > distanceToRing(cove, a.outline[0]) + .1,
               "the cove between two rooms outside widens");
        checkCast(rooms, strong, "strongly thickened");
    }
    // A narrow connector stays narrower than the rooms it joins, neither swollen nor thinned.
    {
        const std::vector<Room> rooms{
            {u"a", {0, 6, -5, 0}}, {u"b", {20, 26, -5, 0}}, {u"tunnel", {6, 20, -2.5, 0}}};
        const auto outline = generate(rooms, style).front().outline[0];
        const double roof = topAt(outline, 13);
        expect(roof <= -2.5 && roof > -2.5 - .1 * 2.5,
               "a tunnel's roof keeps its line (" + std::to_string(roof) + ")");
        expect(roof > topAt(outline, 3) + 2 && roof > topAt(outline, 23) + 2,
               "a tunnel stays lower than the rooms it joins");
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
        loose.cellDefinition = 1;
        loose.jointPinch = 1;
        loose.asymmetry = 1;
        loose.cornerThickening = 1;
        loose.seed = 99;
        const auto a = generate(complex, style).front(), b = generate(complex, loose).front();
        expect(a.footprint == b.footprint && a.floors == b.floors && a.solid == b.solid &&
                   a.boundaries == b.boundaries && a.openings == b.openings,
               "the footprint, floors, solid, openings and shared boundaries do not depend on the casting");
        expect(a.outline != b.outline && a.sides == b.sides,
               "the casting changes the outline, not its sides");
        using prkos::buildings::Style;
        for (const auto& [value, name] :
             {std::pair{&Style::cellDefinition, "cell definition"},
              std::pair{&Style::jointPinch, "joint pinch"}, std::pair{&Style::asymmetry, "asymmetry"}}) {
            auto other = style;
            other.*value = style.*value > .5 ? 0 : 1;
            const std::vector<Room> pair{{u"a", {0, 6, -4, 0}}, {u"b", {6, 14, -4, 0}}};
            const auto c = generate(pair, style).front(), d = generate(pair, other).front();
            expect(c.outline != d.outline && c.footprint == d.footprint && c.solid == d.solid,
                   std::string(name) + " changes the outline alone");
        }
        checkCast(complex, loose, "complex, loosely cast");
    }
    // Partitions and decks take their own thickness; the outer walls keep theirs.
    {
        auto thick = style;
        thick.partitionM = .8;
        const std::vector<Room> rooms{{u"a", {0, 6, -4, 0}}, {u"b", {6, 14, -4, 0}}};
        const auto b = generate(rooms, thick).front();
        expect(b.hollows[0].box[1].x == 6 - .4 && b.hollows[1].box[0].x == 6 + .4 &&
                   b.hollows[0].box[0].x == wall / 2,
               "a partition takes its own thickness");
        checkCast(rooms, thick, "thick partitions");
    }
    // Openings.
    using prkos::buildings::Opening;
    using prkos::buildings::OpeningKind;
    using prkos::buildings::Wall;
    const double p = style.partitionM;
    const auto find = [](const prkos::buildings::Building& b, OpeningKind kind, const prkos::Id& room,
                         Wall side = Wall::Left) -> const prkos::buildings::Cut* {
        for (const auto& c : b.openings) {
            if (c.opening.kind == kind && c.opening.room == room && c.opening.wall == side) {
                return &c;
            }
        }
        return nullptr;
    };
    const auto near = [](const Bounds& a, const Bounds& b) {
        return std::abs(a.left - b.left) < 1e-9 && std::abs(a.right - b.right) < 1e-9 &&
               std::abs(a.top - b.top) < 1e-9 && std::abs(a.bottom - b.bottom) < 1e-9;
    };
    // Rooms side by side open into each other through a passage from their floor up; the partition stays
    // above it as a lintel, and the floor runs on through it.
    {
        const std::vector<Room> rooms{{u"a", {0, 6, -4, 0}}, {u"b", {6, 14, -4, 0}}};
        const auto b = generate(rooms, style).front();
        const auto* passage = find(b, OpeningKind::Passage, u"a");
        expect(b.openings.size() == 1 && passage && passage->proposed && !passage->authored &&
                   passage->opening.other == u"b" &&
                   passage->box == Bounds{6 - p / 2, 6 + p / 2, -style.passageHeightM, 0} &&
                   passage->track == Bounds{6 - p / 2, 6 + p / 2, -4 + wall, 0},
               "rooms side by side open into each other through a passage from their floor up");
        expect(b.solid.size() == 2 && holes(b).size() == 1 && b.interior.size() == 1 &&
                   b.interior[0].rings.size() == 1 && b.interior[0].depthM == style.depthM,
               "the two rooms are one hole of the solid, with one rear wall behind");
        expect(b.floors.size() == 2 && b.floors[0].points.front().x == wall / 2 &&
                   b.floors[0].points.back().x == 6 && b.floors[1].points.front().x == 6 &&
                   b.floors[1].points.back().x == 14 - wall / 2,
               "the floor runs on through the passage, divided between the rooms at the partition");
        checkCast(rooms, style, "passage");
    }
    // Between floors at different heights a passage starts at the higher one: no steps, no ramp.
    {
        const std::vector<Room> rooms{{u"low", {0, 6, -5, 0}}, {u"high", {6, 14, -6, -1}}};
        const auto b = generate(rooms, style).front();
        const auto* passage = find(b, OpeningKind::Passage, u"low");
        expect(passage && passage->box.bottom == -1 && passage->box.top == -1 - style.passageHeightM,
               "a passage between floors at different heights starts at the higher floor");
        const auto high = std::ranges::find(b.floors, prkos::Id(u"high"), &prkos::Path::id);
        expect(high != b.floors.end() && high->points.front() == WorldPoint{6 - p / 2, -1},
               "the higher floor runs on into the passage");
        checkCast(rooms, style, "passage between floors");
    }
    // Where two rooms have too little height in common, no passage is proposed; one the designer adds
    // takes all the height they share.
    {
        const std::vector<Room> rooms{{u"a", {0, 6, -2, 0}}, {u"b", {6, 14, -2, 0}}};
        expect(generate(rooms, style).front().openings.empty(),
               "no passage where the rooms are too low for one");
        const Opening wanted{OpeningKind::Passage, u"a", u"b"};
        const auto b = generate(rooms, style, std::span{&wanted, 1}).front();
        expect(b.openings.size() == 1 && b.openings[0].authored && !b.openings[0].proposed &&
                   b.openings[0].box == Bounds{6 - p / 2, 6 + p / 2, -2 + wall, 0},
               "an authored passage is cut even so, through all the height the rooms share");
    }
    // The designer moves, resizes and closes proposals; an opening at a place that does not exist is
    // left out.
    {
        const std::vector<Room> rooms{{u"a", {0, 6, -5, 0}}, {u"b", {6, 14, -5, 0}}};
        Opening moved{OpeningKind::Passage, u"a", u"b"};
        moved.at = 1;
        moved.size = 1.5;
        auto b = generate(rooms, style, std::span{&moved, 1}).front();
        expect(b.openings.size() == 1 && b.openings[0].proposed && b.openings[0].authored &&
                   b.openings[0].box == Bounds{6 - p / 2, 6 + p / 2, -2.5, -1},
               "an authored passage moves and resizes the proposed one");
        moved.at = .2;
        moved.size = 3.1;
        b = generate(rooms, style, std::span{&moved, 1}).front();
        expect(b.openings[0].box.bottom == 0 && b.openings[0].opening.at == 0.,
               "a sill too low to stand drops to the floor: no sliver of structure is left");
        moved.size = 4.2;
        b = generate(rooms, style, std::span{&moved, 1}).front();
        expect(b.openings[0].box.top == -5 + wall,
               "a lintel too thin to stand goes: the passage takes the height");
        Opening shut{OpeningKind::Passage, u"a", u"b"};
        shut.closed = true;
        b = generate(rooms, style, std::span{&shut, 1}).front();
        expect(b.openings.size() == 1 && b.openings[0].opening.closed && b.solid.size() == 3 &&
                   holes(b).size() == 2,
               "a closed passage keeps the partition whole");
        auto off = style;
        off.autoPassages = false;
        expect(generate(rooms, off).front().openings.empty(), "without automatic passages none is proposed");
        const Opening nowhere{OpeningKind::Passage, u"b", u"a"};
        b = generate(rooms, style, std::span{&nowhere, 1}).front();
        expect(b.openings.size() == 1 && !b.openings[0].authored,
               "an opening where there is no partition is left out");
    }
    // A hatch through the deck between rooms one above the other, when asked for.
    {
        const std::vector<Room> rooms{{u"low", {0, 6, -4, 0}}, {u"high", {0, 6, -8, -4}}};
        expect(generate(rooms, style).front().openings.empty(), "hatches are not proposed by default");
        auto hatches = style;
        hatches.autoHatches = true;
        const auto b = generate(rooms, hatches).front();
        const auto* hatch = find(b, OpeningKind::Hatch, u"high");
        expect(hatch && hatch->opening.other == u"low" && near(hatch->box, {2.4, 3.6, -4, -4 + p}),
               "a hatch goes through the middle of the deck");
        expect(std::ranges::count(b.floors, prkos::Id(u"high"), &prkos::Path::id) == 2 &&
                   holes(b).size() == 1,
               "it parts the floor above and joins the two rooms");
        checkCast(rooms, hatches, "hatch");
    }
    // Entrances: where ground outside meets a room's floor, a level way in.
    {
        const std::vector<Room> rooms{{u"hut", {0, 6, -4, 0}}};
        const std::vector<prkos::Path> level{{u"path", {{-10, 0}, {-1, 0}}}};
        auto b = generate(rooms, style, {}, level).front();
        const auto* door = find(b, OpeningKind::Entrance, u"hut", Wall::Left);
        expect(b.openings.size() == 1 && door && door->proposed &&
                   door->box == Bounds{-wall / 2, wall / 2, -style.passageHeightM, 0},
               "ground level with a floor outside a wall leads in through an entrance at the floor");
        expect(b.solid.size() == 1 && b.floors.size() == 1 && b.floors[0].points.front().x == -wall / 2,
               "the room opens to the outside, its floor out to the outer face");
        expect(b.interior.size() == 1 && b.interior[0].rings.size() == 1 && b.section.size() == 1,
               "the room keeps its rear wall");
        checkCast(rooms, style, "entrance", level);
        const std::vector<prkos::Path> step{{u"path", {{7, 1}, {12, 1}}}}, drop{{u"path", {{7, 2}, {12, 2}}}};
        b = generate(rooms, style, {}, step).front();
        door = find(b, OpeningKind::Entrance, u"hut", Wall::Right);
        expect(
            b.openings.size() == 1 && door && door->proposed,
            "with no ground level with it, a room gets an entrance where ground lies a step below its floor");
        expect(generate(rooms, style, {}, drop).front().openings.empty(),
               "ground far below the floor gets none");
        // On uneven ground: half a metre over or under the floor is a step, on either side.
        for (const double y : {-.5, -.4, .4, .5}) {
            const std::vector<prkos::Path> rough{{u"path", {{-10, y}, {12, y}}}};
            b = generate(rooms, style, {}, rough).front();
            expect(b.openings.size() == 2 && find(b, OpeningKind::Entrance, u"hut", Wall::Left) &&
                       find(b, OpeningKind::Entrance, u"hut", Wall::Right),
                   "ground a step over or under a floor leads in on both sides");
        }
        const std::vector<prkos::Path> bank{{u"path", {{-10, -.6}, {12, -.6}}}};
        expect(generate(rooms, style, {}, bank).front().openings.empty(),
               "ground higher than a step does not");
        auto both = level;
        both.push_back(step[0]);
        b = generate(rooms, style, {}, both).front();
        expect(b.openings.size() == 1 && b.openings[0].opening.wall == Wall::Left,
               "a level entrance makes the one a step down unneeded");
        Opening shut{OpeningKind::Entrance, u"hut", {}, Wall::Left};
        shut.closed = true;
        b = generate(rooms, style, std::span{&shut, 1}, both).front();
        expect(b.openings.size() == 1 && b.openings[0].opening.closed && b.solid.size() == 2,
               "a closed entrance keeps the wall whole, and no other is proposed in its place");
        auto off = style;
        off.autoEntrances = false;
        expect(generate(rooms, off, {}, level).front().openings.empty(),
               "without automatic entrances none is proposed");
        const Opening skylight{OpeningKind::Entrance, u"hut", {}, Wall::Roof};
        b = generate(rooms, style, std::span{&skylight, 1}).front();
        const auto* roof = find(b, OpeningKind::Entrance, u"hut", Wall::Roof);
        expect(roof && !roof->proposed && near(roof->box, {2.4, 3.6, -4, -4 + wall}),
               "an entrance through the roof where the designer adds one");
        checkCast(rooms, style, "roof entrance");
    }
    // Every place an opening can go, for the designer to add one: a lone room's walls and roof; two rooms'
    // partition too.
    {
        const auto hut = prkos::buildings::openingPlaces(std::vector<Room>{{u"hut", {0, 6, -4, 0}}}, style);
        expect(hut.size() == 3 && hut[0].opening.wall == Wall::Left && hut[2].opening.wall == Wall::Roof &&
                   hut[0].track == Bounds{-wall / 2, wall / 2, -4 + wall, 0} && !hut[0].proposed &&
                   !hut[0].authored,
               "a lone room's walls and roof are places for openings");
        const auto pair = prkos::buildings::openingPlaces(
            std::vector<Room>{{u"a", {0, 6, -2, 0}}, {u"b", {6, 14, -2, 0}}}, style);
        expect(pair.size() == 5 && pair[0].opening.kind == OpeningKind::Passage,
               "the partition between two rooms is one, even where none is proposed");
    }
    // A room standing on the middle of a row opens onto the roofs beside it; the rooms of the row open
    // into each other.
    {
        const std::vector<Room> rooms{{u"west", {0, 8, -4, 0}},
                                      {u"middle", {8, 16, -4, 0}},
                                      {u"east", {16, 24, -4, 0}},
                                      {u"top", {4, 20, -8, -4}}};
        const auto b = generate(rooms, style).front();
        const auto* left = find(b, OpeningKind::Entrance, u"top", Wall::Left);
        const auto* right = find(b, OpeningKind::Entrance, u"top", Wall::Right);
        expect(left && right && left->proposed && right->proposed && left->box.bottom == -4,
               "a room opens onto the roofs beside it, at its floor");
        expect(std::ranges::count(b.openings, OpeningKind::Passage,
                                  [](const prkos::buildings::Cut& c) { return c.opening.kind; }) == 2,
               "the rooms of the row open into each other");
        checkCast(rooms, style, "row");
    }
    // Depth: rear walls first, faces running back, then the section and its bevel.
    {
        const auto built = generate(complex, style);
        const auto mesh = prkos::buildings::extrude(built, style, prkos::Perspective{});
        expect(!mesh.vertices.empty() && mesh.vertices.size() % 3 == 0, "the mesh is triangles");
        auto rank = [](prkos::buildings::Face f) {
            using F = prkos::buildings::Face;
            return f == F::Rear                                       ? 0
                   : f == F::Side || f == F::Inner || f == F::Support ? 1
                   : f == F::Front                                    ? 2
                                                                      : 3;
        };
        bool ordered = true, rear = false, inner = false;
        for (size_t i = 1; i < mesh.vertices.size(); ++i) {
            ordered &= rank(mesh.vertices[i - 1].face) <= rank(mesh.vertices[i].face);
        }
        for (const auto& v : mesh.vertices) {
            rear |= v.face == prkos::buildings::Face::Rear;
            inner |= v.face == prkos::buildings::Face::Inner;
        }
        expect(ordered && rear && inner, "rear walls, faces running back, section and bevel, in that order");
        const double lift = prkos::Perspective{}.rise * style.depthM;
        expect(std::abs(mesh.bounds.top - (built[0].bounds.top - lift + prkos::walkFrontM)) < 1e-4,
               "the back is drawn higher by the view's rise");
        const prkos::buildings::MeshVertex up{0, 0, 0, {0, -1, 0}, prkos::buildings::Face::Side};
        const prkos::buildings::MeshVertex down{0, 0, 0, {0, 1, 0}, prkos::buildings::Face::Side};
        const std::array<float, 3> sun{-.39f, -.84f, .37f};
        expect(prkos::buildings::lightness(up, sun) > prkos::buildings::lightness(down, sun),
               "a roof is lighter than an underside");
        // What a shadow leaves: the ambient part, all an underside gets. A hollow takes as much of it as of
        // the sun's light.
        const prkos::buildings::MeshVertex floor{0, 0, 2, {0, -1, 0}, prkos::buildings::Face::Inner};
        expect(prkos::buildings::lightness(down, sun) == prkos::buildings::ambientLight &&
                   prkos::buildings::openness(up) == 1 && prkos::buildings::openness(floor) < 1 &&
                   std::abs(prkos::buildings::lightness(floor, sun) -
                            prkos::buildings::openness(floor) * prkos::buildings::lightness(up, sun)) < 1e-6,
               "an underside gets the ambient light, and a hollow takes of both alike");
        // One material: where a floor turns into its cove and the cove into the rear wall, or the front's
        // rounding into the floor, the light does not change with the kind of surface.
        using prkos::buildings::Face;
        using prkos::buildings::MeshVertex;
        const auto same = [&](MeshVertex a, Face b) {
            auto other = a;
            other.face = b;
            return std::abs(prkos::buildings::lightness(a, sun) - prkos::buildings::lightness(other, sun)) <
                   1e-6;
        };
        expect(same({0, 0, 3.8f, {0, 0, 1}, Face::Inner}, Face::Rear) &&
                   same({0, 0, 0, {0, -1, 0}, Face::Bevel}, Face::Inner),
               "no edge of light where one kind of surface turns into another");
        const MeshVertex front{0, 0, .2f, {0, -1, 0}, Face::Inner}, deep{0, 0, 3, {0, -1, 0}, Face::Inner};
        expect(prkos::buildings::lightness(front, sun) > prkos::buildings::lightness(deep, sun),
               "inside, a floor is lit less the deeper it lies");
    }
    // No holes: wherever the eye looks at a building's cast face, over and beside its doorways too, the mesh
    // shows something of it.
    for (const double width : {3., 12., 20.}) {
        for (const double height : {2.6, 4., 6., 10., 16.}) {
            const std::vector<Room> rooms{{u"hall", {0, width, -height, 0}},
                                          {u"next", {width, width + 5, -3, 0}}};
            const std::vector<prkos::Path> ground{{u"w", {{-9, 0}, {-.3, 0}}},
                                                  {u"e", {{width + 5.3, 0}, {width + 14, 0}}}};
            const auto built = generate(rooms, style, {}, ground);
            const auto mesh = prkos::buildings::extrude(built, style, prkos::Perspective{});
            const auto& b = built.front();
            const auto name = std::to_string(width) + " x " + std::to_string(height) + " m";
            expect(b.openings.size() == 3, "a hall with two entrances and a passage, " + name);
            const double lift = prkos::Perspective{}.rise * style.depthM;
            for (const auto& cut : b.openings) {
                const auto& box = cut.box;
                const prkos::Bounds seen{box.left - .5, box.right + .5, box.top - 2 * lift, box.bottom};
                using Triangle = std::array<WorldPoint, 3>; // in the front plane
                std::vector<Triangle> triangles;
                for (size_t i = 0; i < mesh.vertices.size(); i += 3) {
                    Triangle t;
                    for (size_t k = 0; k < 3; ++k) {
                        t[k] = {mesh.vertices[i + k].x, mesh.vertices[i + k].y - prkos::walkFrontM};
                    }
                    const auto [left, right] = std::ranges::minmax(t, {}, &WorldPoint::x);
                    const auto [top, bottom] = std::ranges::minmax(t, {}, &WorldPoint::y);
                    if (left.x < seen.right && right.x > seen.left && top.y < seen.bottom &&
                        bottom.y > seen.top) {
                        triangles.push_back(t);
                    }
                }
                const auto shown = [&](WorldPoint eye) {
                    return std::ranges::any_of(triangles, [&](const Triangle& t) {
                        const auto side = [&](WorldPoint from, WorldPoint to) {
                            return (to.x - from.x) * (eye.y - from.y) - (to.y - from.y) * (eye.x - from.x);
                        };
                        const double s0 = side(t[0], t[1]), s1 = side(t[1], t[2]), s2 = side(t[2], t[0]);
                        return (s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0);
                    });
                };
                const double outward = cut.opening.kind == OpeningKind::Passage ? 0
                                       : cut.opening.wall == Wall::Left         ? -1
                                                                                : 1;
                int open = 0;
                for (double y = seen.top; y < seen.bottom; y += .031) {
                    for (double x = seen.left; x < seen.right; x += .023) {
                        const WorldPoint at{x, y};
                        // Out of doors beside the doorway, round the end of the wall over it too, the eye
                        // looks past the building.
                        const bool beside = y > box.top - style.openingRadiusM &&
                                            (x - (outward < 0 ? box.left : box.right)) * outward > 0;
                        const bool edge = std::ranges::any_of(
                            b.outline, [&](const Ring& ring) { return distanceToRing(at, ring) < .02; });
                        open += insideOutline(b, at) && !beside && !edge && !shown(at) ? 1 : 0;
                    }
                }
                expect(open == 0, "no hole over or beside a doorway, " + name + ": " + std::to_string(open) +
                                      " points at the one from " + std::to_string(box.left) + " m");
            }
        }
    }
    // Tunnels. A tunnel drawn along its floor: the line is where characters walk, the space above it
    // whichever way it was drawn.
    using prkos::buildings::Tunnel;
    using prkos::buildings::TunnelLine;
    {
        const Tunnel right{u"t", {{{-10, 0}}, {{10, 0}}}}, left{u"t", {{{10, 0}}, {{-10, 0}}}};
        for (const auto* t : {&right, &left}) {
            const auto built = generate({}, style, {}, {}, std::span{t, 1});
            expect(built.size() == 1 && built[0].rooms.empty() &&
                       built[0].tunnels == std::vector<prkos::Id>{u"t"},
                   "a tunnel on its own is a building of its own");
            const auto& b = built[0];
            expect(inTunnel(b, {0, -.1}) && inTunnel(b, {0, -2.3}) && !inTunnel(b, {0, .1}) &&
                       !inTunnel(b, {0, -2.5}),
                   "the space lies above the floor line, its clear width high, whichever way it is drawn");
            expect(inSolid(b, {0, .3}) && inSolid(b, {0, -2.7}) && !inSolid(b, {0, .6}) &&
                       !inSolid(b, {0, -3}),
                   "a wall's thickness of structure round it");
            expect(b.floors.size() == 1 && b.floors[0].id == u"t" &&
                       b.floors[0].points == Ring{{-10, 0}, {10, 0}},
                   "its floor is the drawn line, from end to end");
            expect(b.masksTerrain && b.interior.size() == 1 && b.interior[0].depthM == style.depthM,
                   "it cuts the terrain and closes its inside at the style's depth");
        }
        checkTunnels({}, std::span{&right, 1}, "corridor");
    }
    // A slope keeps its floor on the drawn line; a centre line widens to both sides.
    {
        const Tunnel slope{u"s", {{{-12, 0}}, {{-6, 2}}, {{0, 2}}}};
        const auto b = generate({}, style, {}, {}, std::span{&slope, 1}).front();
        expect(b.floors.size() == 1 && b.floors[0].points == Ring{{-12, 0}, {-6, 2}, {0, 2}},
               "a sloping floor is the drawn line");
        checkTunnels({}, std::span{&slope, 1}, "slope");
        Tunnel centre{u"c", {{{-10, 0}}, {{10, 0}}}};
        centre.line = TunnelLine::Centre;
        centre.clearWidthM = 3;
        const auto c = generate({}, style, {}, {}, std::span{&centre, 1}).front();
        expect(inTunnel(c, {0, -1.4}) && inTunnel(c, {0, 1.4}) && !inTunnel(c, {0, -1.6}) &&
                   !inTunnel(c, {0, 1.6}),
               "a centre line lies in the middle of the space");
        expect(c.floors.size() == 1 && c.floors[0].points == Ring{{-10, 1.5}, {10, 1.5}},
               "its floor lies half its width under the line");
        Tunnel wider = centre;
        wider.points[1].widthM = 5;
        const auto w = generate({}, style, {}, {}, std::span{&wider, 1}).front();
        expect(inTunnel(w, {9.9, -2.4}) && inTunnel(w, {9.9, 2.4}) && !inTunnel(w, {-9.9, -2.4}),
               "a point's own width widens the tunnel towards it, evenly");
    }
    // A corridor that turns into a shaft: the floor keeps its height up to the shaft, which is centred on
    // its line; where the shaft ends, the corridor goes on along its floor.
    {
        const Tunnel bend{u"b", {{{-12, 0}}, {{-6, 2}}, {{-3, 2}}, {{-3, 9}}, {{4, 9}}}};
        const auto b = generate({}, style, {}, {}, std::span{&bend, 1}).front();
        const double half = 2.4 / 2;
        expect(b.floors.size() == 2 && b.floors[0].points == Ring{{-12, 0}, {-6, 2}, {-3 - half, 2}} &&
                   b.floors[1].points == Ring{{-3 - half, 9}, {4, 9}},
               "the floor runs to the shaft, and on from its foot");
        expect(inTunnel(b, {-3 - half + .05, 5}) && inTunnel(b, {-3 + half - .05, 5}) &&
                   !inTunnel(b, {-3 + half + .05, 5}),
               "the shaft is its clear width round its axis");
        expect(inTunnel(b, {-3, 2 - 2.3}) && inTunnel(b, {-3 + half - .05, 2 - 2.3}),
               "the joint is open towards the shaft above the floor");
        checkTunnels({}, std::span{&bend, 1}, "corridor into a shaft");
    }
    // Tunnels that cross join their spaces: no wall inside the junction. With Auto connect off each keeps
    // its walls.
    {
        std::vector<Tunnel> crossing{{u"a", {{{-10, 0}}, {{10, 0}}}}, {u"b", {{{0, -8}}, {{0, 8}}}}};
        const auto joined = generate({}, style, {}, {}, crossing);
        expect(joined.size() == 1 && joined[0].tunnels.size() == 2 && joined[0].tunnelSpace.size() == 1,
               "crossing tunnels are one building with one space");
        expect(!inSolid(joined[0], {1.3, -1}) && !inSolid(joined[0], {0, -2.6}),
               "no wall stands inside the junction");
        checkTunnels({}, crossing, "junction");
        crossing[1].autoConnect = false;
        const auto apart = generate({}, style, {}, {}, crossing);
        expect(apart.size() == 1 && apart[0].tunnelSpace.size() == 2 && inSolid(apart[0], {1.4, -1}),
               "with Auto connect off the walls stay");
        checkTunnels({}, crossing, "crossing apart");
        const std::vector<Tunnel> branch{{u"a", {{{-10, 0}}, {{10, 0}}}},
                                         {u"b", {{{0, 0}}, {{6, 5}}, {{12, 5}}}}};
        const auto split = generate({}, style, {}, {}, branch).front();
        expect(split.tunnelSpace.size() == 1 && !inSolid(split, {3, 1.5}),
               "a branch opens from the tunnel it starts on");
        checkTunnels({}, branch, "branch");
    }
    // A tunnel that reaches a room is cast with it: an entrance where it passes the wall, from the floor
    // up where the floors meet, and one walking line through.
    {
        const std::vector<Room> rooms{{u"hall", {0, 12, -5, 0}}};
        const Tunnel tunnel{u"t", {{{-12, 0}}, {{2, 0}}}};
        const auto built = generate(rooms, style, {}, {}, std::span{&tunnel, 1});
        expect(built.size() == 1 && built[0].rooms.size() == 1 && built[0].tunnels.size() == 1,
               "a tunnel reaching a room is one building with it");
        const auto& b = built[0];
        const auto* door = find(b, OpeningKind::Entrance, u"hall", Wall::Left);
        expect(b.openings.size() == 1 && door && door->proposed && door->opening.other == u"t" &&
                   door->box == Bounds{-wall / 2, wall / 2, -2.4, 0},
               "an entrance from the tunnel, through the wall where it passes, without a sill");
        expect(!inSolid(b, {0, -1}) && inSolid(b, {0, -2.6}) && inSolid(b, {0, .2}),
               "the wall is open where the tunnel passes, closed above it");
        expect(b.floors.size() == 2 && b.floors[0].id == u"hall" &&
                   b.floors[0].points.front().x == -wall / 2 && b.floors[1].id == u"t" &&
                   b.floors[1].points == Ring{{-12, 0}, {-wall / 2, 0}},
               "the tunnel's floor runs on into the room's, without a step");
        checkTunnels(rooms, std::span{&tunnel, 1}, "tunnel into a room");
        // The designer closes it: the tunnel ends at the wall.
        prkos::buildings::Opening closed{OpeningKind::Entrance, u"hall", u"t", Wall::Left};
        closed.closed = true;
        const auto shut = generate(rooms, style, std::span{&closed, 1}, {}, std::span{&tunnel, 1}).front();
        expect(inSolid(shut, {0, -1}), "a closed entrance keeps the wall");
        // An entrance already open there lets the tunnel in: no second one.
        prkos::buildings::Opening door2{OpeningKind::Entrance, u"hall", {}, Wall::Left};
        const auto shared = generate(rooms, style, std::span{&door2, 1}, {}, std::span{&tunnel, 1}).front();
        const auto* own = find(shared, OpeningKind::Entrance, u"hall", Wall::Left);
        expect(own && own->opening.other.empty() && !own->opening.closed &&
                   std::ranges::none_of(shared.openings,
                                        [](const auto& c) { return c.proposed && !c.opening.other.empty(); }),
               "a tunnel uses the entrance already open where it passes");
        // A raised tunnel gets a sill; one through the floor slab, an opening in the floor.
        const Tunnel raised{u"r", {{{-12, -2}}, {{2, -2}}}};
        const auto sill = generate(rooms, style, {}, {}, std::span{&raised, 1}).front();
        const auto* high = find(sill, OpeningKind::Entrance, u"hall", Wall::Left);
        expect(high && high->opening.other == u"r" && high->box.bottom == -2 && high->box.top <= -4.4,
               "a raised tunnel enters over a sill at its own floor");
        const Tunnel down{u"d", {{{6, 0}}, {{6, 8}}, {{14, 8}}}};
        const auto shaft = generate(rooms, style, {}, {}, std::span{&down, 1}).front();
        const auto* hole = find(shaft, OpeningKind::Entrance, u"hall", Wall::Floor);
        expect(hole && hole->opening.other == u"d" && hole->box == Bounds{4.8, 7.2, 0, wall},
               "a shaft down from a room opens its floor slab");
        expect(shaft.floors.size() == 3 && shaft.floors[0].points.back().x == 4.8 &&
                   shaft.floors[1].points.front().x == 7.2,
               "the room's floor stops at the shaft");
        checkTunnels(rooms, std::span{&down, 1}, "shaft from a room");
        // A building dug into the rock, its only way out a tunnel down from one of two rooms that open into
        // each other: both keep their rear walls, and nothing of the tunnel's structure stands in the room.
        const std::vector<Room> dug{{u"big", {0, 29, -19.5, 0}}, {u"side", {29, 42.5, -6.5, 0}}};
        Tunnel chute{u"c", {{{32.8, 0}}, {{42.9, 4.5}}, {{56.9, 8}}}};
        chute.clearWidthM = 3;
        const auto buried = generate(dug, style, {}, {}, std::span{&chute, 1}).front();
        const auto closedBehind = [&](WorldPoint q) {
            return std::ranges::any_of(buried.interior, [&](const prkos::buildings::Interior& inside) {
                return inside.depthM == style.depthM &&
                       std::ranges::count_if(
                           inside.rings, [&](const Ring& ring) { return prkos::insidePolygon(q, ring); }) %
                               2 ==
                           1;
            });
        };
        expect(closedBehind({14, -10}) && closedBehind({38, -3}) && closedBehind({36, .1}) &&
                   closedBehind({46, 4}),
               "rooms whose only way out is a tunnel keep their rear walls, as the tunnel does");
        bool empty = true;
        for (double x = 30.5; x <= 41; x += .1) {
            for (double y = -5; y <= -.5; y += .1) {
                empty = empty && std::ranges::count_if(buried.section,
                                                       [&](const auto& part) {
                                                           return prkos::insidePolygon({x, y}, part.ring);
                                                       }) %
                                         2 ==
                                     0;
            }
        }
        expect(empty, "nothing of a tunnel's structure stands in the room it leaves");
        checkTunnels(dug, std::span{&chute, 1}, "chute from a buried building");
        // A tunnel sloping down onto the room's floor, past its roof (3 m clear, 4 m at its bend): its
        // walking line runs on level into the room and never under it, no opening is cut in the floor slab,
        // the slope's floor is carried through the wall, and nothing of the wall or of the corner between
        // the two entrances stands in the tunnel's space.
        Tunnel descent{u"s", {{{-12, -9.5}}, {{-6.25, -9.5}, 4.}, {{wall / 2, 0}}}};
        descent.clearWidthM = 3;
        const auto slope = generate(rooms, style, {}, {}, std::span{&descent, 1}).front();
        expect(find(slope, OpeningKind::Entrance, u"hall", Wall::Left) &&
                   find(slope, OpeningKind::Entrance, u"hall", Wall::Roof) &&
                   !find(slope, OpeningKind::Entrance, u"hall", Wall::Floor),
               "a slope onto the floor enters through the wall and the roof, not the floor");
        expect(std::ranges::all_of(slope.floors,
                                   [](const auto& f) {
                                       return std::ranges::all_of(f.points,
                                                                  [](WorldPoint q) { return q.y < 1e-9; });
                                   }) &&
                   std::ranges::any_of(slope.floors,
                                       [&](const auto& f) {
                                           return std::ranges::any_of(f.points, [&](WorldPoint q) {
                                               return std::abs(q.y) < 1e-9 && q.x <= wall / 2 + 1e-9;
                                           });
                                       }),
               "its walking line comes down onto the room's floor and runs on along it");
        expect(std::ranges::all_of(slope.floors,
                                   [&](const auto& f) {
                                       for (size_t k = 0; k + 1 < f.points.size(); ++k) {
                                           const WorldPoint m{(f.points[k].x + f.points[k + 1].x) / 2,
                                                              (f.points[k].y + f.points[k + 1].y) / 2 - .01};
                                           if (inSolid(slope, m)) {
                                               return false;
                                           }
                                       }
                                       return true;
                                   }),
               "no floor runs on under the slope's");
        const double atWall = -9.5 + 9.5 * (0 + 6.25) / (6.25 + wall / 2); // the slope's floor at x = 0
        expect(inSolid(slope, {0, atWall + .05}) && !inSolid(slope, {0, atWall - .05}),
               "the slope's floor is carried through the wall");
        bool clear = true;
        for (double x = -wall / 2; x <= wall / 2 + 1e-9; x += .05) {
            for (double y = -6; y < 0; y += .05) {
                const bool deep = inTunnel(slope, {x, y}) && inTunnel(slope, {x - .03, y - .03}) &&
                                  inTunnel(slope, {x + .03, y + .03});
                clear = clear && !(deep && inSolid(slope, {x, y}));
            }
        }
        expect(clear, "no wall stands in the tunnel's space where it enters");
        checkTunnels(rooms, std::span{&descent, 1}, "slope onto a room's floor");
        const auto places = prkos::buildings::openingPlaces(rooms, style, std::span{&down, 1});
        expect(std::ranges::any_of(
                   places,
                   [](const auto& c) { return c.opening.other == u"d" && c.opening.wall == Wall::Floor; }),
               "the designer can open where a tunnel passes");
    }
    // An end where ground meets its floor stays open; one deep in the ground is closed.
    {
        const Tunnel tunnel{u"t", {{{-10, 0}}, {{10, 0}}}};
        const std::vector<prkos::Path> ground{{u"g", {{-20, 0}, {-10, 0}}}};
        const auto b = generate({}, style, {}, ground, std::span{&tunnel, 1}).front();
        expect(!inSolid(b, {-10.2, -1}) && inSolid(b, {10.2, -1}),
               "open where ground meets it, closed at the other end");
        expect(inSolid(b, {-9.9, .2}) && !inSolid(b, {-10.1, .2}), "the open end is cut off square");
        checkTunnels({}, std::span{&tunnel, 1}, "open end", ground);
    }
    // A tunnel that does not cut the terrain, and one deeper than the style.
    {
        Tunnel tunnel{u"t", {{{-10, 0}}, {{10, 0}}}};
        tunnel.terrainMasking = false;
        tunnel.inherit = false;
        tunnel.depthM = 6;
        tunnel.wallM = .8;
        const auto built = generate({}, style, {}, {}, std::span{&tunnel, 1});
        const auto& b = built.front();
        expect(!b.masksTerrain && b.interior.size() == 1 && b.interior[0].depthM == 6,
               "a tunnel may leave the terrain whole and reach deeper");
        expect(inSolid(b, {0, .7}) && !inSolid(b, {0, .9}), "it takes its own wall thickness");
        const auto mesh = prkos::buildings::extrude(built, style, prkos::Perspective{});
        expect(std::ranges::any_of(mesh.vertices, [](const auto& v) { return std::abs(v.depth - 6) < 1e-6; }),
               "its rear wall and faces run back to its own depth");
        Tunnel bad = tunnel;
        bad.points.pop_back();
        bool threw = false;
        try {
            generate({}, style, {}, {}, std::span{&bad, 1});
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        expect(threw && !bad.valid() && tunnel.valid(), "a tunnel needs two points");
    }
    // The extruder keeps what it drew: only a building that changed is extruded again, and the meshes are
    // those of extrudeLayers() whatever it kept. Three buildings, one standing on a platform's support.
    {
        std::vector<Room> rooms{
            {u"left", {0, 6, -4, 0}}, {u"middle", {10, 15, -3, 0}}, {u"right", {20, 24, -5, 0}}};
        prkos::buildings::Platform deck{u"deck", {{26, -2}, {32, -2}}};
        const prkos::Perspective view;
        prkos::buildings::Extruder extruder;
        const auto same = [&](std::span<const prkos::buildings::Building> built,
                              const prkos::buildings::Style& s) {
            const auto kept = extruder.layers(built, s, view);
            const auto whole = prkos::buildings::extrudeLayers(built, s, view);
            return kept.front == whole.front && kept.behind == whole.behind && !whole.front.vertices.empty();
        };
        auto built = generate(rooms, style, {}, {}, {}, {&deck, 1});
        expect(same(built, style) && extruder.extruded() == built.size(), "an extruder draws all at first");
        expect(same(built, style) && extruder.extruded() == 0, "and nothing again for the same buildings");
        rooms[1].bounds.top -= 1;
        built = generate(rooms, style, {}, {}, {}, {&deck, 1});
        expect(same(built, style) && extruder.extruded() == 1, "only the building of a changed room again");
        std::ranges::reverse(built);
        expect(same(built, style) && extruder.extruded() == 0, "in any order");
        rooms.pop_back();
        built = generate(rooms, style, {}, {}, {}, {&deck, 1});
        expect(same(built, style) && extruder.extruded() == 0, "a building less is drawn without it");
        auto wider = style;
        wider.depthM += 1;
        expect(same(built, wider) && extruder.extruded() == built.size(), "another style draws all again");
        expect(same(built, style) && extruder.extruded() == built.size(), "and back");
        const auto none = extruder.layers({}, style, view);
        expect(none.front.vertices.empty() && none.behind.vertices.empty() && extruder.extruded() == 0,
               "no buildings draw nothing");
    }
    if (failures == 0) {
        std::puts("buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
