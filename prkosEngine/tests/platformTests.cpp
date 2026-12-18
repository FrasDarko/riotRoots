// Platforms in the buildings generator (prkos/procgen/buildings/buildings.hpp): the slab keeps its drawn
// line, joins what it reaches without a seam or a threshold, and gets the support its bearings call for.
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/geometry/worldScale.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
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
double nearest(const Building& b, WorldPoint p) {
    double best = 1e300;
    for (const auto& part : b.section) {
        for (const auto q : part.ring) {
            best = std::min(best, std::hypot(q.x - p.x, q.y - p.y));
        }
    }
    return best;
}
// The sharpest turn of the section's outline, degrees, at its points within `radius` of `at`.
double sharpest(const Building& b, WorldPoint at, double radius) {
    double most = 0;
    for (const auto& part : b.section) {
        const auto& r = part.ring;
        for (size_t k = 0; k < r.size(); ++k) {
            const auto p = r[(k + r.size() - 1) % r.size()], q = r[k], s = r[(k + 1) % r.size()];
            if (std::hypot(q.x - at.x, q.y - at.y) > radius) {
                continue;
            }
            const double ux = q.x - p.x, uy = q.y - p.y, vx = s.x - q.x, vy = s.y - q.y;
            most =
                std::max(most, std::abs(std::atan2(ux * vy - uy * vx, ux * vx + uy * vy)) * 180 / 3.14159265);
        }
    }
    return most;
}
bool solidAt(const Building& b, WorldPoint p) {
    std::vector<prkos::geometry::LabelledRing> region;
    for (const auto& r : b.solid) {
        region.push_back(prkos::geometry::labelled(r, 0));
    }
    return prkos::geometry::covers(region, p);
}
Platform platform(std::u16string id, std::vector<WorldPoint> points, double thickness = .4) {
    Platform p;
    p.id = std::move(id);
    p.points = std::move(points);
    p.thicknessM = thickness;
    return p;
}

void validity() {
    expect(platform(u"p", {{0, 0}, {10, 0}}).valid(), "a straight slab is valid");
    expect(platform(u"p", {{10, 0}, {4, -2}, {0, -2}}).valid(), "drawn right to left is valid");
    expect(!platform(u"p", {{0, 0}}).valid(), "one point is not a platform");
    expect(!platform(u"p", {{0, 0}, {5, 0}, {3, -1}}).valid(), "a line that turns back is not");
    expect(!platform(u"p", {{0, 0}, {1, -3}}).valid(), "a segment steeper than 70 degrees is not");
    auto thick = platform(u"p", {{0, 0}, {10, 0}});
    thick.thicknessM = 3;
    expect(!thick.valid(), "a thickness outside the range is not");
}

void freeSlab() {
    // Drawn right to left, with a bend: on its own, in the air, no support wanted.
    auto slab = platform(u"deck", {{12, -1}, {6, 0}, {0, 0}});
    slab.supports = SupportMode::None;
    const Style style;
    const auto built = generate({}, style, {}, {}, {}, std::span{&slab, 1});
    expect(built.size() == 1, "a platform on its own is a building");
    if (built.empty()) {
        return;
    }
    const auto& b = built.front();
    expect(b.platforms == std::vector<prkos::Id>{u"deck"} && b.rooms.empty(), "it holds the platform");
    expect(!b.masksTerrain, "a platform on its own lies behind the rock");
    expect(b.floors.size() == 1 && b.floors[0].id == u"deck" &&
               b.floors[0].points == Ring{{0, 0}, {6, 0}, {12, -1}},
           "its floor is the drawn line, exactly, left to right");
    for (const auto p : slab.points) {
        expect(nearest(b, p) < 1e-9, "every drawn point stays on the cast top");
    }
    expect(nearest(b, {0, .4}) > .03, "the lower corner of a free end is round");
    expect(solidAt(b, {3, .2}) && !solidAt(b, {3, -.05}) && !solidAt(b, {3, .45}), "the solid is the slab");
    expect(b.supports.empty() && b.unsupported.empty(), "None places no support");
    expect(!b.section.empty() && b.section[0].depth[0] == style.depthM, "it takes the style's depth");
}

void onGround() {
    const auto slab = platform(u"walk", {{0, 0}, {10, 0}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > .5; };
    const auto built = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.empty() && built[0].unsupported.empty(),
           "a slab lying on the ground all along needs no support");
}

void bridge() {
    // A canyon 96 m wide between straight cliffs, its floor deeper on the left.
    const auto slab = platform(u"bridge", {{-5, -.4}, {101, -.4}});
    Surroundings around;
    around.rock = [](WorldPoint p) {
        return p.y > 0 && (p.x < 0 || p.x > 96 || p.y > (p.x < 48 ? 40 : 12.5));
    };
    const auto start = std::chrono::steady_clock::now();
    const auto built = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("  96 m bridge with its surface: %.2f s\n", seconds);
    expect(built.size() == 1 && built[0].supports.size() == 1, "a span held at both ends gets one support");
    if (built.size() != 1 || built[0].supports.size() != 1) {
        return;
    }
    const auto& s = built[0].supports[0];
    expect(s.layout == SupportLayout::Bridge && s.platform == u"bridge", "a bridge");
    const auto& n = s.graph.nodes;
    expect(n.size() == 14, "seven nodes a side");
    if (n.size() == 14) {
        expect(near(n[0], {0, 14.4}, .1), "the left lower anchor on the face, 0.15 L down");
        expect(near(n[7], {96, 10}, .1), "the right one at 0.8 of the face exposed");
        expect(near(n[2], {0, 0}, .05) && near(n[9], {96, 0}, .05), "the span's ends at the cliffs' edges");
        expect(std::abs(n[4].y) < 1e-6 && std::abs(n[11].y) < 1e-6, "contacts on the underside");
        expect(n[4].x > 30 && n[4].x < 45 && n[11].x > 55 && n[11].x < 70, "the main ribs' contacts");
    }
    expect(s.outline.size() == 5, "the outline and its four openings");
    expect(!s.surface.empty(), "its surface is made");
    expect(s.depth.middleM > 3.13 && s.depth.middleM < 3.15, "its middle plane 3.14 m back");
    expect(!s.depth.bends.empty(), "its ribs bend where they come up to the slab");
    expect(built[0].unsupported.empty(), "nothing left free");
    expect(built[0].bounds.bottom > 14, "the bounds take in the support");

    // A draft keeps the outline and leaves out the surface; with the previous one the surface comes back.
    Surroundings draft = around;
    draft.draft = true;
    const auto sketched = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, draft);
    expect(sketched[0].supports.size() == 1 && sketched[0].supports[0].surface.empty() &&
               sketched[0].supports[0].outline == s.outline,
           "a draft has the outline, no surface");
    Surroundings again = around;
    again.previous = built;
    const auto reused = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, again);
    expect(reused[0].supports.size() == 1 && reused[0].supports[0].surface == s.surface,
           "the surface is reused");
    again.rockRevision = 1;
    const auto changed = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, again);
    expect(changed[0].supports[0].surface == s.surface,
           "solved again for another rock, the same rock gives the same");
}

void cantilever() {
    // A cliff face at x = 0; the slab reaches 20 m out of it.
    const auto slab = platform(u"ledge", {{-3, -2}, {20, -2}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.x < 0 && p.y > -10; };
    auto built = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1 &&
               built[0].supports[0].layout == SupportLayout::Cantilever,
           "a slab held at one end gets a cantilever");
    if (built.size() == 1 && built[0].supports.size() == 1) {
        const auto& n = built[0].supports[0].graph.nodes;
        expect(near(n[0], {0, -1.6 + 9.6}, .1), "its lower anchor on the face, 0.48 L down");
        expect(near(n[5], {.92 * 20, -1.6}, .05), "its last contact short of the free end");
    }
    // Mirrored: the cliff on the right.
    const auto mirrored = platform(u"ledge", {{-20, -2}, {3, -2}});
    around.rock = [](WorldPoint p) { return p.x > 0 && p.y > -10; };
    built = generate({}, Style{}, {}, {}, {}, std::span{&mirrored, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1 &&
               built[0].supports[0].layout == SupportLayout::Cantilever &&
               near(built[0].supports[0].graph.nodes[5], {-.92 * 20, -1.6}, .05),
           "a cantilever reaching left is mirrored");
    // Nothing deep enough under it to anchor a support: left free and marked.
    around.rock = [](WorldPoint p) { return p.x < 0 && p.y > -10 && p.y < -1.2; };
    const auto shallow = platform(u"ledge", {{-3, -2}, {20, -2}});
    built = generate({}, Style{}, {}, {}, {}, std::span{&shallow, 1}, around);
    expect(built.size() == 1 && built[0].supports.empty() && built[0].unsupported.size() == 1 &&
               built[0].unsupported[0].platform == u"ledge",
           "no anchor: the slab is kept and the support marked unresolved");
    // A ramp from the cliff's top down onto flat ground: held at both ends, but the ground it lands on
    // is no face to anchor a bridge's side in; the cliff carries it as a cantilever.
    around.rock = [](WorldPoint p) { return (p.x < 0 && p.y > .45) || p.y > 5; };
    const auto ramp = platform(u"ramp", {{-3, 0}, {8, 0}, {20, 5}});
    built = generate({}, Style{}, {}, {}, {}, std::span{&ramp, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1 &&
               built[0].supports[0].layout == SupportLayout::Cantilever && built[0].unsupported.empty(),
           "a ramp landing on flat ground hangs from the cliff, with no ribs along the ground");
}

void column() {
    // Two rooms standing on a slab high above the ground, nothing else near: one column carries both.
    const std::vector<Room> rooms{{u"left", {-13.4, -3.6, -8, 0}}, {u"right", {1.6, 9.8, -6.25, 0}}};
    const auto slab = platform(u"deck", {{-14.8, 0}, {17, 0}}, .5);
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 13; };
    const auto built = generate(rooms, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1, "the rooms and the slab are one building");
    if (built.size() != 1) {
        return;
    }
    const auto& b = built[0];
    expect(b.rooms.size() == 2 && b.platforms.size() == 1 && b.masksTerrain,
           "with its rooms, in front of the rock");
    expect(b.supports.size() == 1 && b.supports[0].layout == SupportLayout::Column, "one column");
    if (b.supports.size() == 1) {
        const auto& g = b.supports[0].graph;
        expect(std::abs(g.nodes[0].y - 13) < .01, "standing on the ground straight below");
        expect(g.contacts.size() == 8, "two contacts and two ends of the slab rib under each room");
        for (const auto c : g.contacts) {
            expect(std::abs(g.nodes[c].y - .42) < 1e-6, "contacts 0.08 m into the slab");
        }
        double right = -1e300;
        for (const auto& node : g.nodes) {
            right = std::max(right, node.x);
        }
        expect(right < 10.5, "no column under the slab reaching on past the right room");
    }
    // The floors: the rooms' own, and the slab where no room stands.
    bool outside = false, underRoom = false;
    for (const auto& f : b.floors) {
        if (f.id == u"deck") {
            outside = outside || (f.points.front().x <= -14.8 + 1e-9);
            for (const auto p : f.points) {
                underRoom = underRoom || (p.x > -13 && p.x < -4);
            }
        }
    }
    expect(outside && !underRoom, "the slab is a floor outside the rooms, the rooms' floors inside them");
}

void roomJoint() {
    // A slab out of a room's right wall at its floor, the room on rock: a cantilever, and no entrance.
    const std::vector<Room> rooms{{u"hall", {0, 10, -5, 0}}};
    const auto slab = platform(u"balcony", {{10.25, 0}, {20, 0}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.x < 10.25 && p.y > .5; };
    const auto built = generate(rooms, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].platforms.size() == 1, "the slab joins the room's building");
    if (built.size() != 1) {
        return;
    }
    const auto& b = built[0];
    expect(std::ranges::none_of(
               b.openings, [](const Cut& c) { return c.opening.wall == Wall::Right && !c.opening.closed; }),
           "touching a closed wall opens no entrance");
    // The room's cast foot curves in under its wall: the slab runs on into it, its top meeting the wall
    // sharp, on the drawn line, its underside flowing into the foot.
    bool corner = false;
    for (const auto& part : b.section) {
        for (const auto p : part.ring) {
            corner = corner || (std::abs(p.y) < 1e-9 && p.x > 9.8 && p.x < 10.3);
        }
    }
    expect(corner && nearest(b, {20, 0}) < 1e-9, "the top meets the wall on the drawn line");
    for (double x = 10.4; x < 19.8; x += .5) {
        expect(solidAt(b, {x, .02}) && !solidAt(b, {x, -.02}), "the top stays as drawn");
    }
    expect(sharpest(b, {10.05, .45}, .3) < 20, "the underside blends into the wall");
    expect(solidAt(b, {10.2, .3}) && solidAt(b, {10.3, .3}), "no seam: the slab and the wall are one solid");
    expect(b.supports.size() == 1 && b.supports[0].layout == SupportLayout::Cantilever,
           "a cantilever under it");
}

bool castAt(const Building& b, WorldPoint p) {
    std::vector<prkos::geometry::LabelledRing> region;
    for (const auto& part : b.section) {
        region.push_back(prkos::geometry::labelled(part.ring, 0));
    }
    return prkos::geometry::covers(region, p);
}

bool inCavity(const Building& b, WorldPoint p) {
    bool inside = false;
    for (const auto& in : b.interior) {
        for (const auto& r : in.rings) {
            inside = inside != prkos::insidePolygon(p, r);
        }
    }
    return inside;
}
// Every point of the supports' outlines, and along their edges every 5 cm.
std::vector<WorldPoint> supportPoints(const Building& b) {
    std::vector<WorldPoint> points;
    for (const auto& s : b.supports) {
        for (const auto& r : s.outline) {
            for (size_t k = 0; k < r.size(); ++k) {
                const auto a = r[k], c = r[(k + 1) % r.size()];
                const int n = std::max(1, int(std::ceil(std::hypot(c.x - a.x, c.y - a.y) / .05)));
                for (int i = 0; i < n; ++i) {
                    points.push_back({a.x + (c.x - a.x) * i / n, a.y + (c.y - a.y) * i / n});
                }
            }
        }
    }
    return points;
}
bool supportAt(const Building& b, WorldPoint p) {
    return std::ranges::any_of(b.supports, [&](const Support& s) {
        std::vector<prkos::geometry::LabelledRing> region;
        for (const auto& r : s.outline) {
            region.push_back(prkos::geometry::labelled(r, 0));
        }
        return prkos::geometry::covers(region, p);
    });
}
// Where the cast section's face lies at height y, coming from the right at x.
double faceAt(const Building& b, double x, double y) {
    while (x > -50 && !castAt(b, {x, y})) {
        x -= .01;
    }
    return x;
}

void roundedCornerJoint() {
    // A slab out of the rounded top corner of a tall room, over a lower room beside it: the corner is
    // rounded away under the drawn end, so the slab runs on into the roof and fills the notch below it.
    const std::vector<Room> rooms{{u"tall", {-10, 0, -9, 0}}, {u"low", {0, 7, -3.6, 0}}};
    auto slab = platform(u"ledge", {{.25, -9}, {6.25, -9}, {13.25, -10}});
    slab.supports = SupportMode::None;
    const auto built = generate(rooms, Style{}, {}, {}, {}, std::span{&slab, 1});
    expect(built.size() == 1 && built[0].platforms.size() == 1, "the slab joins the rooms' building");
    if (built.size() != 1) {
        return;
    }
    const auto& b = built[0];
    for (const double x : {.1, -.3, -.8}) {
        expect(castAt(b, {x, -8.8}), "no end of the slab shows in the rounded corner: " + std::to_string(x));
    }
    expect(castAt(b, {0, -8.2}) && castAt(b, {.15, -7.9}), "the notch under the drawn end is filled");
    expect(sharpest(b, {.25, -8.6}, .6) < 20, "the slab's underside meets the wall in one joint");
    expect(!castAt(b, {-3, -6}) && !castAt(b, {3.5, -2}), "the rooms stay hollow");
    expect(nearest(b, {13.25, -10}) < 1e-9 && solidAt(b, {3, -8.98}) && !solidAt(b, {3, -9.02}),
           "the top stays as drawn");
    for (const auto& f : b.floors) {
        if (f.id == u"ledge") {
            expect(f.points.front() == WorldPoint{.25, -9}, "the floor starts on the drawn point");
        }
    }
}

// Whether any of a support's triangles lies in its building's cast section, more than 3 cm in (the
// surface ends where the section begins to within a cell of its grid).
bool surfaceInSection(const Building& b) {
    std::vector<prkos::geometry::LabelledRing> region;
    for (const auto& part : b.section) {
        region.push_back(prkos::geometry::labelled(part.ring, 0));
    }
    for (const auto& s : b.supports) {
        for (size_t t = 0; t + 2 < s.surface.size(); t += 3) {
            const WorldPoint c{(s.surface[t].x + s.surface[t + 1].x + s.surface[t + 2].x) / 3,
                               (s.surface[t].y + s.surface[t + 1].y + s.surface[t + 2].y) / 3};
            int inside = 0;
            for (int k = 0; k < 8; ++k) {
                const double a = k * 3.14159265 / 4;
                inside += prkos::geometry::covers(region, {c.x + .03 * std::cos(a), c.y + .03 * std::sin(a)});
            }
            if (inside == 8) {
                return true;
            }
        }
    }
    return false;
}

void wallAnchor() {
    // A slab 27.5 m out of a tall room's outer wall, 20 m above the ground: the cantilever is seated in the
    // wall as it is cast, which leaves 0.5 m of it between the face and the room.
    const Room tall{u"tall", {-10, 0, -26, 0}};
    auto slab = platform(u"ledge", {{.25, -20}, {27.75, -20}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 0; };
    const auto built = generate(std::span{&tall, 1}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1 &&
               built[0].supports[0].layout == SupportLayout::Cantilever && built[0].unsupported.empty(),
           "a cantilever seated in the wall");
    if (built.size() != 1 || built[0].supports.size() != 1) {
        return;
    }
    const auto& b = built[0];
    expect(std::ranges::none_of(supportPoints(b), [&](WorldPoint p) { return inCavity(b, p); }),
           "nothing of the support reaches into the room");
    for (const auto& node : b.supports[0].graph.nodes) {
        expect(node.y > -20 && node.y < -6, "no end runs on down the wall below the lower anchor");
    }
    // Along the wall, between the ribs that leave it, the openings reach the face: no strip of the
    // support runs along it.
    for (const double y : {-16.3, -9.7}) {
        const double face = faceAt(b, 3, y);
        expect(!supportAt(b, {face + .05, y}), "the face closes the opening at " + std::to_string(y));
    }
    auto bare = slab;
    bare.supports = SupportMode::None;
    const auto without = generate(std::span{&tall, 1}, Style{}, {}, {}, {}, std::span{&bare, 1}, around);
    expect(without.size() == 1 && without[0].section == b.section && without[0].interior == b.interior,
           "the room and its wall are the same with the support and without");
}

void lowerRoofAnchor() {
    // A slab out of a tall room's rounded top corner, over a lower room whose roof lies 5 m under the
    // joint: the wall turns into the roof above the depth the span asks for, so the lower rib finds the
    // roof's cove itself and is seated in it; nothing of the support lies on the roof or in the rooms.
    const std::vector<Room> rooms{{u"tall", {-10, 0, -9, 0}}, {u"low", {0, 7, -3.6, 0}}};
    const auto slab = platform(u"ledge", {{.25, -9}, {6.25, -9}, {13.25, -10}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 0; };
    const auto built = generate(rooms, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1 &&
               built[0].supports[0].layout == SupportLayout::Cantilever && built[0].unsupported.empty(),
           "a cantilever over the lower roof");
    if (built.size() != 1 || built[0].supports.size() != 1) {
        return;
    }
    const auto& b = built[0];
    const auto& s = b.supports[0];
    expect(std::ranges::none_of(supportPoints(b), [&](WorldPoint p) { return inCavity(b, p); }),
           "nothing of the support reaches into the rooms");
    expect(!s.surface.empty() && !surfaceInSection(b), "what the building hides of the support is left out");
    const auto blends = [&](double k) {
        return std::ranges::any_of(s.depth.joints,
                                   [&](const SupportJoint& j) { return std::abs(j.blendM - k) < 1e-9; });
    };
    expect(blends(.30) && blends(.40) && blends(.35),
           "the support is blended in depth into its slab, the wall and the lower roof");
    const auto lowest = *std::ranges::max_element(s.graph.nodes, {}, &WorldPoint::y);
    expect(lowest.y > -4 && lowest.y < -3.2 && lowest.x > 1 && lowest.x < 3.5 && castAt(b, lowest),
           "the lower rib is seated where the cove meets the roof");
    expect(std::ranges::none_of(supportPoints(b), [](WorldPoint p) { return p.x > 3.8 && p.y > -4.3; }),
           "no rib or cap lies on the roof beyond the joint");
    auto bare = slab;
    bare.supports = SupportMode::None;
    const auto without = generate(rooms, Style{}, {}, {}, {}, std::span{&bare, 1}, around);
    expect(without.size() == 1 && without[0].section == b.section && without[0].openings == b.openings,
           "the rooms, their walls and openings are the same with the support and without");
    // The lower room moved out of the rib's way, and back: the anchor is found again, as it was.
    auto moved = rooms;
    moved[1].bounds = {12, 19, -3.6, 0};
    const auto away = generate(moved, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    Surroundings again = around;
    again.previous = away;
    const auto back = generate(rooms, Style{}, {}, {}, {}, std::span{&slab, 1}, again);
    expect(back.size() == 1 && back[0].supports == b.supports, "moved away and back, the same support");
}

void depthContact() {
    // A slab reaching 6 m back from a room only 3.8 m deep: its support would stand behind the room, so the
    // room's wall holds none; a tunnel of the slab's own depth would.
    const Room tall{u"tall", {-10, 0, -26, 0}};
    auto slab = platform(u"ledge", {{.25, -20}, {27.75, -20}});
    slab.inherit = false;
    slab.depthM = 6;
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 0; };
    const auto built = generate(std::span{&tall, 1}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.empty() && !built[0].unsupported.empty(),
           "a support behind the room is not seated in its wall");
}

void materialFrame() {
    // One frame for the material of the room, its slab and its support: the building's first room's
    // corner. Lengthening the slab leaves it and the room's pattern where they were; moving everything
    // moves it along, so the pattern moves with the building.
    const Room tall{u"tall", {-10, 0, -26, 0}};
    auto slab = platform(u"ledge", {{.25, -20}, {27.75, -20}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 0; };
    const Style style;
    const auto built = generate(std::span{&tall, 1}, style, {}, {}, {}, std::span{&slab, 1}, around);
    auto longer = slab;
    longer.points.back().x = 31;
    const auto lengthened = generate(std::span{&tall, 1}, style, {}, {}, {}, std::span{&longer, 1}, around);
    auto moved = tall;
    moved.bounds = {-7, 3, -28, -2};
    auto slid = slab;
    for (auto& p : slid.points) {
        p = {p.x + 3, p.y - 2};
    }
    Surroundings below = around;
    below.rock = [](WorldPoint p) { return p.y > -2; };
    const auto shifted = generate(std::span{&moved, 1}, style, {}, {}, {}, std::span{&slid, 1}, below);
    if (built.size() != 1 || lengthened.size() != 1 || shifted.size() != 1) {
        expect(false, "one building each time");
        return;
    }
    expect(built[0].origin.x == -10 && built[0].origin.y == -26 && lengthened[0].origin.x == -10 &&
               lengthened[0].origin.y == -26 && shifted[0].origin.x == -7 && shifted[0].origin.y == -28,
           "the material's frame starts at the first room's corner and moves only with the building");
    const prkos::Perspective view;
    const auto a = extrude(built, style, view), b = extrude(lengthened, style, view),
               c = extrude(shifted, style, view);
    // The room's left wall, far from the slab: the same material positions however long the slab is,
    // and wherever the building stands.
    const auto wall = [&](const Mesh& m, double right) {
        std::vector<std::array<float, 3>> found;
        for (const auto& v : m.vertices) {
            if (v.x < right && v.face == Face::Front) {
                found.push_back(materialPosition(m, v));
            }
        }
        std::ranges::sort(found);
        return found;
    };
    const auto wa = wall(a, -9.4), wb = wall(b, -9.4), wc = wall(c, -6.4);
    bool same = !wa.empty() && wa == wb && wa.size() == wc.size();
    for (size_t k = 0; same && k < wa.size(); ++k) {
        for (size_t i = 0; i < 3; ++i) {
            same = same && std::abs(wa[k][i] - wc[k][i]) < 1e-3;
        }
    }
    expect(same, "the room's wall keeps its material positions");
    // The support's surface lies in the same frame: its position there is its own, less the origin.
    bool frame = false;
    for (const auto& v : a.vertices) {
        if (v.face == Face::Support) {
            const auto p = materialPosition(a, v);
            const auto& s = built[0].supports[0].surface;
            frame = std::ranges::any_of(s, [&](const SurfaceVertex& q) {
                return std::abs(q.x + 10 - p[0]) < 1e-4 && std::abs(q.y + 26 - p[1]) < 1e-3 &&
                       std::abs(q.depth - p[2]) < 1e-6;
            });
            break;
        }
    }
    expect(frame, "a support's drawn vertex gives back where it lies in the building's frame");
}

void thinRock() {
    // A cliff only half a metre thick: the end G would show behind it, so it is left out.
    const auto slab = platform(u"ledge", {{-.4, -2}, {20, -2}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.x < 0 && p.x > -.5 && p.y > -10; };
    const auto built = generate({}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    expect(built.size() == 1 && built[0].supports.size() == 1, "a cantilever on the thin cliff");
    if (built.size() == 1 && built[0].supports.size() == 1) {
        const auto& n = built[0].supports[0].graph.nodes;
        expect(n.size() == 7 && std::ranges::none_of(n, [](WorldPoint p) { return p.x < -.05; }),
               "no end G behind the face");
    }
}

void tunnelMouth() {
    // A ramp up to a tunnel's open end, its top level with the tunnel's floor.
    Tunnel tunnel{u"bore", {{{0, 0}}, {{10, 0}}}};
    const auto ramp = platform(u"ramp", {{10, 0}, {20, 2}});
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 2.5; };
    auto shaped = ramp;
    shaped.supports = SupportMode::None;
    const auto built = generate({}, Style{}, {}, {}, std::span{&tunnel, 1}, std::span{&shaped, 1}, around);
    expect(built.size() == 1 && built[0].tunnels.size() == 1 && built[0].platforms.size() == 1,
           "the ramp joins the tunnel");
    if (built.size() != 1) {
        return;
    }
    const auto& b = built[0];
    for (double x = 9.2; x <= 10.8; x += .2) {
        const double y = x < 10 ? 0. : (x - 10) * .2;
        expect(solidAt(b, {x, y + .02}) && !solidAt(b, {x, y - .02}),
               "one floor through the mouth, no threshold");
    }
    bool ramped = false, bored = false;
    for (const auto& f : b.floors) {
        ramped = ramped || (f.id == u"ramp" && f.points.front() == WorldPoint{10, 0} &&
                            f.points.back() == WorldPoint{20, 2});
        bored = bored || (f.id == u"bore" && std::abs(f.points.back().x - 10) < 1e-6);
    }
    expect(ramped && bored, "the tunnel's floor runs to its end and the ramp's from there");
}

void windows() {
    Room hall{u"hall", {0, 10, -5, 0}};
    hall.windows.push_back({{2, 5, -4, -1}, .5});
    hall.windows.push_back({{-3, -1, -4, -1}, .5}); // outside the room: nothing
    const auto built = generate(std::span{&hall, 1}, Style{});
    expect(built.size() == 1 && built[0].windows.size() == 1, "a window inside its room's rear wall");
    if (built.size() == 1 && built[0].windows.size() == 1) {
        const auto& w = built[0].windows[0];
        double left = 1e300, right = -1e300;
        for (const auto p : w) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
        }
        expect(std::abs(left - 2) < 1e-9 && std::abs(right - 5) < 1e-9, "as wide as drawn");
        expect(std::ranges::none_of(w, [](WorldPoint p) { return near(p, {2, -4}, .1); }),
               "its corners round");
    }
}
bool covered(const Mesh& mesh, Face face, float x, float y) {
    for (size_t t = 0; t + 2 < mesh.vertices.size(); t += 3) {
        const auto &a = mesh.vertices[t], &b = mesh.vertices[t + 1], &c = mesh.vertices[t + 2];
        if (a.face != face) {
            continue;
        }
        const auto side = [&](const MeshVertex& p, const MeshVertex& q) {
            return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
        };
        const float d0 = side(a, b), d1 = side(b, c), d2 = side(c, a);
        if ((d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0)) {
            return true;
        }
    }
    return false;
}

void drawn() {
    Room hall{u"hall", {0, 10, -5, 0}};
    hall.windows.push_back({{2, 5, -4, -1}, .5});
    const auto slab = platform(u"deck", {{-2, 0}, {14, 0}}, .5);
    Surroundings around;
    around.rock = [](WorldPoint p) { return p.y > 12; };
    Style style;
    const prkos::Perspective view;
    const auto built = generate(std::span{&hall, 1}, style, {}, {}, {}, std::span{&slab, 1}, around);
    const auto mesh = extrude(built, style, view);
    expect(std::ranges::any_of(mesh.vertices, [](const MeshVertex& v) { return v.face == Face::Support; }),
           "the support is drawn");
    // The window: the rear wall leaves it open, so what lies behind shows.
    const float lift = float(view.rise * style.depthM - prkos::walkFrontM);
    expect(!covered(mesh, Face::Rear, 3.5f, -2.5f - lift) && covered(mesh, Face::Rear, 7.5f, -2.5f - lift),
           "the rear wall is open through the window only");
    // Profile E curves the edges back; flat, a bevel lies in the front plane.
    const auto curved = std::ranges::any_of(
        mesh.vertices, [](const MeshVertex& v) { return v.face == Face::Bevel && v.depth > .05f; });
    style.rounded = false;
    const auto flat = extrude(built, style, view);
    expect(curved &&
               std::ranges::all_of(flat.vertices,
                                   [](const MeshVertex& v) { return v.face != Face::Bevel || v.depth == 0; }),
           "profile E rounds the edges back in depth, the flat style bevels them");
    expect(std::ranges::any_of(flat.vertices, [](const MeshVertex& v) { return v.face == Face::Support; }),
           "supports are drawn in either style");
    // A draft draws the outline flat at the support's middle plane.
    around.draft = true;
    const auto sketched = generate(std::span{&hall, 1}, Style{}, {}, {}, {}, std::span{&slab, 1}, around);
    const auto sketch = extrude(sketched, Style{}, view);
    expect(
        std::ranges::any_of(sketch.vertices, [](const MeshVertex& v) { return v.face == Face::Support; }) &&
            std::ranges::all_of(sketch.vertices,
                                [&](const MeshVertex& v) {
                                    return v.face != Face::Support ||
                                           v.depth == float(sketched[0].supports[0].depth.middleM);
                                }),
        "a draft draws the support's outline flat");
}
} // namespace

int main() {
    validity();
    freeSlab();
    onGround();
    bridge();
    cantilever();
    column();
    roomJoint();
    roundedCornerJoint();
    wallAnchor();
    lowerRoofAnchor();
    depthContact();
    materialFrame();
    thinRock();
    tunnelMouth();
    windows();
    drawn();
    if (failures) {
        std::printf("platforms: %d checks failed\n", failures);
        return 1;
    }
    std::printf("platforms: all checks passed\n");
    return 0;
}
