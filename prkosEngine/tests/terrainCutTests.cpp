// Buildings set into the rock (prkos/procgen/buildings: Building::cut and taken, terrainCut.hpp, and
// prkos/level/builtGround.hpp): what each element takes of the rock, only where it asks to; the contact at
// the edge of the envelope, never into a passage; what supports, tunnel ends and entrances make of the
// rock that is left; the collision that results. The terrain is a pure function here, as the level's is.
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/level/builtGround.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include <algorithm>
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
bool covers(std::span<const Ring> rings, WorldPoint p) {
    std::vector<prkos::geometry::LabelledRing> region;
    for (const auto& ring : rings) {
        region.push_back(prkos::geometry::labelled(ring, 0));
    }
    return prkos::geometry::covers(region, p);
}
bool cuts(const Building& b, WorldPoint p) {
    return std::ranges::any_of(b.cut, [&](const CutPart& part) { return covers(part.rings, p); });
}
Surroundings rockWhere(std::function<bool(WorldPoint)> rock) {
    Surroundings around;
    around.rock = std::move(rock);
    around.rockRevision = 1;
    return around;
}

// A room dug into the rock takes its whole envelope, inside and all; with masking off it takes nothing.
void roomInRock() {
    const Style style;
    Room hall{u"hall", {0, 12, -6, 0}};
    const auto built = generate(std::span{&hall, 1}, style);
    expect(built.size() == 1 && built[0].masksTerrain && built[0].cut.size() == 1, "a room cuts the terrain");
    if (built.empty() || built[0].cut.empty()) {
        return;
    }
    const auto& b = built[0];
    expect(b.cut[0].depthM == style.depthM, "as far back as the room reaches");
    expect(cuts(b, {6, -3}) && cuts(b, {-.2, -3}) && cuts(b, {6, .2}), "its inside, walls and floor slab");
    expect(!cuts(b, {-1.2, -3}) && !cuts(b, {6, -7.5}), "nothing well outside its envelope");
    hall.terrainMasking = false;
    const auto kept = generate(std::span{&hall, 1}, style);
    expect(kept.size() == 1 && !kept[0].masksTerrain && kept[0].cut.empty(),
           "with masking off the rock stays whole over it");

    // Two rooms side by side, one keeping the rock: only the other's part is cut.
    std::vector<Room> pair{{u"dug", {0, 8, -4, 0}}, {u"kept", {8, 16, -4, 0}}};
    pair[1].terrainMasking = false;
    const auto mixed = generate(pair, style);
    expect(mixed.size() == 1 && cuts(mixed[0], {4, -2}) && !cuts(mixed[0], {12, -2}),
           "a building takes the rock only where its elements ask to");
}

// The rock covers the outer edge of the shell, never the inside: the field.
void contact() {
    const Style style;
    const Room hall{u"hall", {0, 12, -6, 0}};
    const auto built = generate(std::span{&hall, 1}, style);
    const auto field = cutField(built, style);
    expect(!field.empty() && field.perMetre == 16, "a field over the cut, 16 texels a metre");
    if (field.empty()) {
        return;
    }
    // The left wall's outer face is cast about where the footprint has it, x = -0.25.
    double outer = -1;
    for (double x = -1; x < 1; x += .005) {
        if (cuts(built[0], {x, -3})) {
            outer = x;
            break;
        }
    }
    expect(field.distanceAt({6, -3}) < -.2, "inside the room the rock is cut");
    expect(field.distanceAt({outer + .1, -3}) > 0, "the outer edge of the wall stays in the rock");
    expect(field.distanceAt({outer + style.contactM + .06, -3}) < 0, "past the contact the wall is cut free");
    expect(field.distanceAt({-3, -3}) > 0 && field.distanceAt({6, -9}) > 0, "the rock round it stays");
    const auto texel = [&](WorldPoint p) {
        const int i = int(std::lround((p.x - field.origin.x) * field.perMetre)),
                  j = int(std::lround((p.y - field.origin.y) * field.perMetre));
        return i < 0 || j < 0 || i >= field.width || j >= field.height
                   ? -1.f
                   : field.depth[size_t(j) * size_t(field.width) + size_t(i)];
    };
    expect(texel({6, -3}) == float(style.depthM) && texel({outer - .3, -3}) == 0,
           "the cut reaches the room's depth, and only where it is cut");

    // A slab sunk into the ground: a thin contact, a quarter of its thickness, so that its middle shows.
    const Platform lying{.id = u"lying", .points = {{-5, -.1}, {5, -.1}}};
    const auto slab = generate({}, style, {}, {}, {}, std::span{&lying, 1});
    const auto sunk = cutField(slab, style);
    expect(slab.size() == 1 && slab[0].cut.size() == 1 && slab[0].cut[0].contactM == .1 &&
               sunk.distanceAt({0, .1}) < 0 && sunk.distanceAt({0, -.05}) > 0 &&
               sunk.distanceAt({0, .25}) > 0,
           "a slab's contact is a quarter of its thickness: its middle is cut free");

    // A thin tunnel wall: the contact gives way to its space, clearM from it.
    auto thin = style;
    thin.contactM = .5;
    Tunnel tube{u"tube", {{{-10, -2}}, {{-2, -2}}}};
    tube.inherit = false;
    tube.wallM = .2;
    const auto tunnel = generate({}, thin, {}, {}, std::span{&tube, 1});
    const auto tight = cutField(tunnel, thin);
    expect(!tight.empty() && tight.distanceAt({-6, -2 - 2.4 - .02}) < 0 &&
               tight.distanceAt({-6, -2 - 2.4 - clearM - .03}) > 0,
           "the contact never reaches into the passage, nor more than clearM short of it");
}

// The rock covers the edge only where it lies against it: a slab laid level with the top of a cliff shows
// none of the cliff's surface along its top, while the cliff covers its underside and its end.
void bareEdges() {
    const Style style;
    const Platform ledge{.id = u"ledge", .points = {{-3, 0}, {8, 0}}};
    const auto cliff = rockWhere([](WorldPoint p) { return p.x < 0 && p.y > 0; });
    const auto built = generate({}, style, {}, {}, {}, std::span{&ledge, 1}, cliff);
    expect(built.size() == 1 && built[0].cut.size() == 1 && built[0].cut[0].covered &&
               !built[0].cut[0].covered->empty(),
           "the stretches the rock lies against are found");
    if (built.empty() || built[0].cut.empty()) {
        return;
    }
    const auto field = cutField(built, style);
    const double contact = built[0].cut[0].contactM;
    double top = 1, bottom = -1;
    for (double y = -.5; y < 1; y += .005) {
        if (cuts(built[0], {-1.5, y})) {
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    expect(field.distanceAt({-1.5, top + contact / 2}) < 0, "along the top the rock is cut right up to it");
    expect(field.distanceAt({-1.5, bottom - contact / 2}) > 0, "the cliff covers its underside");
    expect(field.distanceAt({-3 + contact / 4, (top + bottom) / 2}) > 0, "and its end in the cliff");
    expect(field.distanceAt({5, bottom - contact / 2}) < 0, "over the open air nothing covers it");
    // Without the rock known, the rock covers every edge as before.
    const auto unknown = generate({}, style, {}, {}, {}, std::span{&ledge, 1});
    expect(!unknown.empty() && !unknown[0].cut.empty() && !unknown[0].cut[0].covered &&
               cutField(unknown, style).distanceAt({-1.5, top + contact / 2}) > 0,
           "with no rock given, a contact all round");
}

// What stands on the ends of a bridge between two ledges goes: the edge of a ledge a little higher than it,
// and a stump at its start. A ledge that goes on past the end stays, and so does a cliff the slab runs into.
void landings() {
    const Style style;
    const Platform bridge{.id = u"bridge", .points = {{0, 0}, {20, 0}}};
    // Left: a ledge level with the bridge, a stump 1.2 m high on its edge. Right: a ledge .3 m higher.
    const auto ledges = rockWhere([](WorldPoint p) {
        return (p.x < .4 && p.y > 0) || (p.x > -.5 && p.x < .4 && p.y > -1.2) || (p.x > 18 && p.y > -.3);
    });
    const auto built = generate({}, style, {}, {}, {}, std::span{&bridge, 1}, ledges);
    expect(built.size() == 1 && built[0].cut.size() == 1, "a bridge is one building with one cut");
    if (built.empty() || built[0].cut.empty()) {
        return;
    }
    const auto& b = built[0];
    expect(cuts(b, {.2, -.6}) && cuts(b, {-.4, -.6}),
           "the stump on the start of the bridge goes, the part past the end with it");
    expect(!cuts(b, {-1, .2}), "the ledge under the stump stays");
    expect(cuts(b, {18.2, -.15}) && cuts(b, {19.8, -.15}),
           "the edge of a higher ledge on the end of the bridge goes");
    expect(!cuts(b, {20.6, -.15}), "past the end the ledge goes on");
    const auto field = cutField(built, style);
    expect(field.distanceAt({19, -.02}) < 0 && field.distanceAt({19, .02}) < 0,
           "no strip of rock is left along the top of the slab");
    expect(!cuts(b, {10, -.3}), "nothing is taken over the open span");

    // A ledge that rises over the slab only some way in from its end; one the slab is laid level with.
    const auto rising = rockWhere([](WorldPoint p) { return p.x < 1 && p.y > (p.x < .4 ? .03 : -.25); });
    const auto over = generate({}, style, {}, {}, {}, std::span{&bridge, 1}, rising);
    expect(!over.empty() && cuts(over[0], {.7, -.1}), "rock that rises over the slab past its end goes too");
    // The slab falls away from the ledge: past the ledge's edge its plates stand further over the slab.
    const Platform falling{.id = u"falling", .points = {{0, 0}, {20, 5}}};
    const auto level = rockWhere([](WorldPoint p) { return p.x < 1 && p.y > -.25; });
    const auto past = generate({}, style, {}, {}, {}, std::span{&falling, 1}, level);
    expect(!past.empty() && cuts(past[0], {1.5, -.6}) && !cuts(past[0], {3, -.6}),
           "cleared as high past the ledge's edge as over it, and no further than its plates reach");
    const auto flat = rockWhere([](WorldPoint p) { return p.x < 1 && p.y > .03; });
    const auto laid = generate({}, style, {}, {}, {}, std::span{&bridge, 1}, flat);
    expect(!laid.empty() && !cuts(laid[0], {.7, -.1}), "over a ledge level with the slab nothing is taken");

    const auto cliff = rockWhere([](WorldPoint p) { return p.x < 1 || (p.x > 19 && p.y > -5); });
    const auto set = generate({}, style, {}, {}, {}, std::span{&bridge, 1}, cliff);
    expect(!set.empty() && !cuts(set[0], {.5, -.5}) && !cuts(set[0], {19.5, -.5}),
           "no passage is dug into a cliff the slab runs into");
    auto keeps = bridge;
    keeps.terrainMasking = false;
    const auto whole = generate({}, style, {}, {}, {}, std::span{&keeps, 1}, ledges);
    expect(!whole.empty() && whole[0].cut.empty(), "a platform that keeps the rock takes nothing of it");
}

// A room's cut holds its structure where the cast face rounds off a corner that an entrance leaves square:
// the end of the floor slab under an entrance at the corner.
void structureInCut() {
    const Style style;
    const Room shed{u"shed", {0, 6, -3, 0}};
    const std::vector<prkos::Path> ground{{u"street", {{-10, 0}, {0, 0}}}};
    const auto built = generate(std::span{&shed, 1}, style, {}, ground);
    expect(built.size() == 1 && !built[0].outline.empty(), "one building");
    if (built.empty() || built[0].outline.empty()) {
        return;
    }
    const auto& b = built[0];
    const WorldPoint slabEnd{-style.wallM / 2 + .05, style.wallM / 2};
    expect(std::ranges::any_of(b.openings, [](const Cut& c) { return c.opening.wall == Wall::Left; }) &&
               !prkos::insidePolygon(slabEnd, b.outline[0]) && cuts(b, slabEnd),
           "the end of the floor slab, outside the face's rounding, is cut out of the rock");
}

// Supports stand on the rock the buildings leave. A gallery in a hall dug into the rock is no longer
// carried by the rock cut out of the hall: it asks for a support, and as the hall's inside stays free the
// place is reported; with the rock kept, the rock carries it. A slab that lies on the ground gets no
// supports, its own cut notwithstanding; a cantilever out of a cliff is anchored in the cliff as before.
void supportsOnWhatIsLeft() {
    const Style style;
    const auto needs = [](const std::vector<Building>& built) {
        size_t n = 0;
        for (const auto& b : built) {
            n += b.supports.size() + b.unsupported.size();
        }
        return n;
    };
    const Room hall{u"hall", {0, 20, -10, 0}};
    Platform gallery{.id = u"gallery", .points = {{.2, -5}, {9, -5}}};
    const auto deep = rockWhere([](WorldPoint p) { return p.y > -20; });
    const auto dug = generate(std::span{&hall, 1}, style, {}, {}, {}, std::span{&gallery, 1}, deep);
    expect(needs(dug) > 0 && dug[0].supports.empty(),
           "the cut-out rock carries nothing; the hall stays free");
    auto keep = hall;
    keep.terrainMasking = false;
    const auto inRock = generate(std::span{&keep, 1}, style, {}, {}, {}, std::span{&gallery, 1}, deep);
    expect(needs(inRock) == 0, "with the rock kept, the rock carries it");

    Platform lying{.id = u"lying", .points = {{-5, -.1}, {5, -.1}}};
    const auto ground = rockWhere([](WorldPoint p) { return p.y > 0; });
    const auto onGround = generate({}, style, {}, {}, {}, std::span{&lying, 1}, ground);
    expect(onGround.size() == 1 && onGround[0].masksTerrain && needs(onGround) == 0,
           "a slab sunk into the ground takes its place and needs nothing under it");

    Platform out{.id = u"out", .points = {{-.5, -6}, {8, -6}}};
    const auto cliff = rockWhere([](WorldPoint p) { return p.x < 0 && p.y > -10; });
    const auto set = generate({}, style, {}, {}, {}, std::span{&out, 1}, cliff);
    out.terrainMasking = false;
    const auto laid = generate({}, style, {}, {}, {}, std::span{&out, 1}, cliff);
    expect(set.size() == 1 && set[0].supports.size() == 1 && laid[0].supports.size() == 1 &&
               set[0].supports[0].outline == laid[0].supports[0].outline,
           "a cantilever out of a cliff is anchored in the cliff, set into it or not");
    // The same scene gives the same supports, whether their surfaces are reused or solved again.
    auto again = cliff;
    again.previous = set;
    out.terrainMasking = true;
    expect(generate({}, style, {}, {}, {}, std::span{&out, 1}, again) == set, "reused, the same supports");
}

// The ends of a tunnel through a cliff: blind in solid rock, open where it leaves the rock.
void tunnelEnds() {
    const Style style;
    const Tunnel through{u"through", {{{-10, -5}}, {{12, -5}}}};
    const auto cliff = rockWhere([](WorldPoint p) { return p.x < 10 || p.y > 0; });
    const auto built = generate({}, style, {}, {}, std::span{&through, 1}, {}, cliff);
    expect(built.size() == 1, "one tunnel");
    if (built.empty()) {
        return;
    }
    const auto solid = [&](const Building& b, WorldPoint p) { return covers(b.solid, p); };
    expect(!solid(built[0], {12.25, -6.2}), "out of the cliff into the open air: open, cut off square");
    expect(solid(built[0], {-10.25, -6.2}), "in solid rock: blind");
    const auto free = generate({}, style, {}, {}, std::span{&through, 1});
    expect(solid(free[0], {12.25, -6.2}), "without rock and with no ground at it, closed as before");
    // Ground meets the floor, but the rock has been laid over it: the end stays blind.
    const std::vector<prkos::Path> ground{{u"path", {{12, -5}, {20, -5}}}};
    const auto buried = rockWhere([](WorldPoint p) { return p.x < 30 || p.y > 0; });
    const auto underRock = generate({}, style, {}, ground, std::span{&through, 1}, {}, buried);
    const auto inAir = generate({}, style, {}, ground, std::span{&through, 1});
    expect(!solid(inAir[0], {12.25, -6.2}) && solid(underRock[0], {12.25, -6.2}),
           "an end ground meets is open, unless rock fills the space past it");
}

// An entrance is not proposed into the rock; an authored one there stays and is marked blocked.
void buriedEntrance() {
    const Style style;
    const Room shed{u"shed", {0, 6, -3, 0}};
    const std::vector<prkos::Path> ground{{u"street", {{-10, 0}, {0, 0}}}};
    const auto open = rockWhere([](WorldPoint p) { return p.y > 0; });
    const auto left = [](const Building& b) {
        return std::ranges::find_if(b.openings, [](const Cut& c) {
            return c.opening.kind == OpeningKind::Entrance && c.opening.wall == Wall::Left;
        });
    };
    const auto street = generate(std::span{&shed, 1}, style, {}, ground, {}, {}, open);
    expect(left(street[0]) != street[0].openings.end() && !left(street[0])->blocked,
           "ground at the floor outside: an entrance");
    const auto filled = rockWhere([](WorldPoint p) { return p.y > 0 || (p.x < -.3 && p.y > -6); });
    const auto buried = generate(std::span{&shed, 1}, style, {}, ground, {}, {}, filled);
    expect(left(buried[0]) == buried[0].openings.end(), "rock laid against the wall: none is proposed");
    const Opening door{OpeningKind::Entrance, u"shed", {}, Wall::Left};
    const auto kept = generate(std::span{&shed, 1}, style, std::span{&door, 1}, ground, {}, {}, filled);
    expect(left(kept[0]) != kept[0].openings.end() && left(kept[0])->blocked && left(kept[0])->authored,
           "an authored one stays, blocked");
}

// The collision: the terrain's walk line is cut where a room takes the rock; the room's floors and the
// rock round it stay; a room that keeps the rock leaves it whole.
void collision() {
    const Style style;
    prkos::GroundSurvey terrain;
    terrain.solids[u"rock"] = std::make_shared<const prkos::SolidRegion>(
        prkos::solidRegion({{-20, 0}, {40, 0}, {40, 30}, {-20, 30}}));
    terrain.walks.push_back({u"top", {{-20, 0}, {40, 0}}});
    Room cellar{u"cellar", {5, 15, -2, 3}};
    const auto built = generate(std::span{&cellar, 1}, style);
    const prkos::BuiltGround ground(terrain, built);
    const auto pieces = std::ranges::count_if(
        ground.walks, [](const prkos::Path& w) { return w.id == u"top" || w.id == u"top#2"; });
    expect(pieces == 2, "the rock's top is cut where the room takes it");
    expect(std::ranges::any_of(ground.walks, [](const prkos::Path& w) { return w.id == u"cellar"; }),
           "the room's floor is walked on");
    expect(!ground.solid({10, 1}) && ground.solid({10, 5}) && ground.solid({2, 1}),
           "inside the room free, the rock under and beside it solid");
    expect(ground.solid({5, 1}), "the room's wall is solid");
    cellar.terrainMasking = false;
    const auto behind = generate(std::span{&cellar, 1}, style);
    const prkos::BuiltGround whole(terrain, behind);
    expect(whole.solid({10, 1}) &&
               std::ranges::count_if(whole.walks, [](const prkos::Path& w) { return w.id == u"top"; }) == 1,
           "a room that keeps the rock makes no passable space in it");
}

// The collision of a building is its mass as it is cast and drawn: round where it is round.
void castCollision() {
    const Style style;
    const Room hall{u"hall", {0, 12, -6, 0}};
    const Platform balcony{.id = u"balcony", .points = {{12.25, -3}, {17, -3}}};
    const auto built = generate(std::span{&hall, 1}, style, {}, {}, {}, std::span{&balcony, 1});
    expect(built.size() == 1, "one building");
    const prkos::BuiltGround ground({}, built);
    const auto& b = built.front();
    std::vector<Ring> cast;
    for (const auto& part : b.section) {
        cast.push_back(part.ring);
    }
    int apart = 0, rounded = 0;
    for (double x = -1; x < 18; x += .05) {
        for (double y = -7; y < 1; y += .05) {
            apart += ground.solid({x, y}) != covers(cast, {x, y});
            rounded += ground.solid({x, y}) != covers(b.solid, {x, y});
        }
    }
    expect(apart == 0, "solid where the cast is, free where it is not");
    expect(rounded > 400, "which is more than a square metre from the shape before casting");
    expect(covers(b.solid, {-.15, -5.9}) && !ground.solid({-.15, -5.9}) && ground.solid({6, -5.9}),
           "the corner of the roof is round, its middle where it was");
    expect(!covers(b.solid, {.3, -.05}) && ground.solid({.3, -.05}) && !ground.solid({2, -.05}),
           "the floor meets the wall in a cove");
    expect(!covers(b.solid, {12.4, -3.1}) && ground.solid({12.4, -3.1}) && !ground.solid({15, -3.1}),
           "and so does the balcony outside");

    // In the rock: up to the round corner it stays solid, with no gap beside the shell.
    prkos::GroundSurvey terrain;
    terrain.solids[u"rock"] = std::make_shared<const prkos::SolidRegion>(
        prkos::solidRegion({{-20, -20}, {40, -20}, {40, 20}, {-20, 20}}));
    const prkos::BuiltGround dug(terrain, generate(std::span{&hall, 1}, style));
    expect(dug.solid({-.15, -5.9}) && dug.solid({-.2, -6.1}) && !dug.solid({6, -3}),
           "the rock fills the corner the cast rounds off");
}

// A field kept between calls: only a building whose cut changed is sampled again, and the field is the one
// cutField() samples, while rooms move, appear and go, and when the spacing steps coarser under them all.
void keptField() {
    const Style style;
    std::vector<Room> rooms{{u"a", {0, 6, -4, 0}}, {u"b", {10, 15, -5, 0}}, {u"c", {20, 26, -3, 0}}};
    prkos::buildings::CutFieldCache cache;
    const auto same = [&](const std::vector<Room>& now, const Style& s, size_t maxTexels = size_t{1} << 21) {
        const auto built = generate(now, s);
        const auto kept = cache.field(built, s, 16, maxTexels);
        return !kept.empty() && kept == cutField(built, s, 16, maxTexels);
    };
    expect(same(rooms, style) && cache.sampled() == 3, "a kept field samples every building at first");
    expect(same(rooms, style) && cache.sampled() == 0, "and none again for the same buildings");
    rooms[1].bounds.right += 1;
    expect(same(rooms, style) && cache.sampled() == 1, "only a changed one");
    rooms.push_back({u"d", {30, 34, -4, 0}});
    expect(same(rooms, style) && cache.sampled() == 1, "and one more past the right of the others");
    rooms[2].terrainMasking = false;
    expect(same(rooms, style) && cache.sampled() == 0, "one that keeps the rock leaves the field");
    rooms[0].bounds.left -= 2;
    rooms[0].bounds.top -= 3;
    expect(same(rooms, style) && cache.sampled() == 1, "one past the top and the left of all the others");
    auto thicker = style;
    thicker.contactM += .2;
    expect(same(rooms, thicker) && cache.sampled() == 3, "a wider contact band samples all again");

    // A cap the field does not fit at 16 texels a metre: the spacing steps coarser, all are sampled again.
    const size_t cap = size_t{1} << 16;
    expect(same(rooms, thicker, cap) && cache.sampled() == 3, "a coarser spacing samples all again");
    const auto coarse = cache.field(generate(rooms, thicker), thicker, 16, cap);
    const double steps = 8 * 16 / coarse.perMetre - 8;
    expect(coarse.perMetre < 16 && std::abs(steps - std::round(steps)) < 1e-9 &&
               size_t(coarse.width) * size_t(coarse.height) <= cap,
           "in steps of 16 * 8 / (8 + k), within the cap");
    const auto finer =
        cutField(generate(rooms, thicker), thicker, 16 * 8 / (8 + std::round(steps) - 1), cap * 4);
    expect(size_t(finer.width) * size_t(finer.height) > cap, "and no finer step fits");
    expect(std::abs(coarse.origin.x * coarse.perMetre - std::round(coarse.origin.x * coarse.perMetre)) <
                   1e-6 &&
               std::abs(coarse.origin.y * coarse.perMetre - std::round(coarse.origin.y * coarse.perMetre)) <
                   1e-6,
           "on the level's lattice");
    expect(cache.field({}, style).empty() && cache.sampled() == 0, "no buildings: no field");
}
} // namespace

int main() {
    keptField();
    roomInRock();
    contact();
    bareEdges();
    landings();
    structureInCut();
    supportsOnWhatIsLeft();
    tunnelEnds();
    buriedEntrance();
    collision();
    castCollision();
    if (failures) {
        std::printf("terrain cut: %d checks failed\n", failures);
        return 1;
    }
    std::printf("terrain cut: all checks passed\n");
    return 0;
}
