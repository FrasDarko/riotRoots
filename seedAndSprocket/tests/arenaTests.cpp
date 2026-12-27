// game.arena.<case>: a Foundry level's ground as the arena characters play in (seedAndSprocket/arena).
//   holes      a region with a hole is empty in the hole and solid round it, whichever way the hole winds;
//              regions overlapping a hole fill it
//   edges      walls left and right of the arena, open sky above, an open pit below
//   outline    the rock's outline as played: a wall's chips and small ledges are gone, a floor keeps its
//              steps, a cave's floor counts as one, whichever way the ring winds
//   spawns     the start rules: a given point dropped onto the ground, the start of the first walkable line,
//              the centre of the top edge; the Crawler on the same ground beside the batter
//   chosen     a point chosen while playing: the point itself in the air, the nearest place with room beside
//              a wall and under a ceiling, the ground above from deep in the rock, nothing over a pit
//   level      <level.json>...: on a level's real ground the bitmap agrees with `BuiltGround::solid` at
//              sample points further from an edge than the outline is made plain by, and along the
//              terrain's walk lines within 8 cm; prints the time and the memory it took
//   session    <level.json>: a batter dropped on the level stands on it, and runs right when asked
//   built      set-in-rock: the rock a building set into it takes is open, its walls are solid; a batter
//              in the room dug into the cliff stands on its floor and runs through the tunnel into the hall
//   buildings  the same buildings without the cliff: the level reaches under their lowest floor, and a batter
//              with no other ground starts on one of them
//   round      a batter run off a rounded roof follows its curve down, on it and never in it, and against the
//              wall inside she stops in the cove
//   practice   the mechanics room is what its moves need
//   rooms      three-rooms: the second room is a narrower tower, the third twice the first; a batter runs to
//   it
//              through the tunnel and back, gets onto its low platforms by jumps, and onto its high ones,
//              over her double jump, only with the walls; each room starts with its orbs, never has more, and
//              keeps them in
// Usage: arena_tests <case> <assets folder> [level names in levels/examples]
#include "arena/levelArena.hpp"
#include "arena/outline.hpp"
#include "enemies/levelRooms.hpp"
#include "enemies/pollenOrb.hpp"
#include "play/defaultMovement.hpp"
#include "play/session.hpp"
#include "prkos/input/controls.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace seedAndSprocket;
namespace fs = std::filesystem;

namespace {

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

prkos::GroundSurvey block(prkos::Ring exterior, std::vector<prkos::Ring> holes = {},
                          const char16_t* id = u"a") {
    prkos::GroundSurvey ground;
    ground.solids[id] =
        std::make_shared<const prkos::SolidRegion>(prkos::solidRegion(std::move(exterior), std::move(holes)));
    return ground;
}

// The ground alone, with no buildings set into it.
prkos::BuiltGround rockOnly(const prkos::GroundSurvey& ground) {
    return prkos::BuiltGround(ground, {});
}

// Level metres from the arena's units: a 20 x 10 m arena whose top left is (0, 0).
constexpr prkos::Bounds twenty{0, 20, 0, 10};

void holes() {
    // A slab from y = 6 down, with a room cut into it (a hole), once wound each way.
    for (const bool reversed : {false, true}) {
        prkos::Ring room{{4, 7}, {10, 7}, {10, 9}, {4, 9}};
        if (reversed) {
            std::reverse(room.begin(), room.end());
        }
        const prkos::GroundSurvey ground = block({{0, 6}, {20, 6}, {20, 10}, {0, 10}}, {room});
        const arena::LevelArena level(rockOnly(ground), twenty);
        const auto at = [&](double xM, double yM) { return level.solid(xM * 25, yM * 25); };
        require(!at(10, 3), "air above the slab is empty");
        require(at(2, 8), "the slab is solid left of the room");
        require(at(15, 8), "the slab is solid right of the room");
        require(at(7, 6.5), "the slab is solid over the room");
        require(!at(7, 8), "the room is empty");
        require(at(7, 9.5), "the slab is solid under the room");
    }
    // Another region standing in the room fills it again (the union of the regions).
    prkos::GroundSurvey both =
        block({{0, 6}, {20, 6}, {20, 10}, {0, 10}}, {{{4, 7}, {10, 7}, {10, 9}, {4, 9}}});
    both.solids[u"b"] =
        std::make_shared<const prkos::SolidRegion>(prkos::solidRegion({{6, 8}, {8, 8}, {8, 9}, {6, 9}}));
    const arena::LevelArena level(rockOnly(both), twenty);
    require(level.solid(7 * 25, 8.5 * 25), "a region in the room fills it");
    require(!level.solid(5 * 25, 8.5 * 25), "the rest of the room stays empty");
    std::puts("  holes: ok");
}

void edges() {
    const arena::LevelArena level(rockOnly(block({{0, 6}, {20, 6}, {20, 10}, {0, 10}})), twenty);
    const play::Arena& arena = level.arena();
    require(arena.width == 500 && arena.height == 250, "20 x 10 m is 500 x 250 units");
    require(level.originM().x == 0 && level.originM().y == 0, "the origin is the rectangle's top left");
    require(arena.solid(-1, 10) && arena.solid(-1, 300), "a wall left of the arena");
    require(arena.solid(501, 10), "a wall right of the arena");
    require(!arena.solid(100, -5), "open sky above");
    require(!arena.solid(100, 260), "an open pit below");
    // A rectangle of another place: the origin moves, the units follow.
    const arena::LevelArena shifted(rockOnly(block({{100, 56}, {120, 56}, {120, 60}, {100, 60}})),
                                    {100, 120, 50, 60});
    require(shifted.originM().x == 100 && shifted.originM().y == 50,
            "the origin is where the rectangle starts");
    require(shifted.solid(10 * 25, 7 * 25) && !shifted.solid(10 * 25, 3 * 25), "units are metres from it");
    const prkos::math::Vec2 units = shifted.toUnits({105, 52});
    require(units.x == 125 && units.y == 50, "toUnits");
    const prkos::WorldPoint metres = shifted.toMetres({125, 50});
    require(metres.x == 105 && metres.y == 52, "toMetres");
    bool refused = false;
    try {
        arena::LevelArena(rockOnly(block({{0, 0}, {1, 0}, {1, 1}})), {0, 0, 0, 5});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "an empty rectangle is refused");
    std::puts("  edges: ok");
}

void outline() {
    // A floor with a step of 10 cm, then a wall down with a chip of 12 cm every half metre and a ledge of 40
    // cm halfway.
    prkos::Ring rock{{0, 2}, {3, 2}, {3, 2.1}, {6, 2.1}};
    for (int i = 1; i < 10; ++i) {
        rock.push_back({6 + (i % 2 ? .12 : 0), 2.1 + i * .5});
    }
    rock.insert(rock.end(), {{6, 7.1}, {6.15, 7.1}, {6.15, 12}, {0, 12}});
    for (const bool reversed : {false, true}) {
        prkos::Ring ring = rock;
        if (reversed) {
            std::reverse(ring.begin(), ring.end());
        }
        const prkos::Ring plain = arena::playOutline(ring, arena::Encloses::Rock);
        const auto has = [&](prkos::WorldPoint p) {
            return std::find(plain.begin(), plain.end(), p) != plain.end();
        };
        require(plain.size() <= 7,
                "the wall's chips are gone, " + std::to_string(plain.size()) + " points left");
        require(has({3, 2}) && has({3, 2.1}) && has({6, 2.1}), "the floor keeps its step and its edge");
        // The same ring round air is a cave: what faced up is its ceiling, and its floor is flat.
        const prkos::Ring cave = arena::playOutline(ring, arena::Encloses::Air);
        require(std::find(cave.begin(), cave.end(), prkos::WorldPoint{3, 2.1}) == cave.end(),
                "a step in a ceiling is none");
    }
    std::puts("  outline: ok");
}

void spawns() {
    // A flat floor at y = 6 m (150 units), with a walkable line on top from x = 2 m to x = 18 m.
    prkos::GroundSurvey ground = block({{0, 6}, {20, 6}, {20, 10}, {0, 10}});
    ground.walks.push_back({u"top", {{2, 6}, {18, 6}}});
    const auto standsOnFloor = [](const prkos::math::Vec2& at) { return std::abs(at.y - 149) < 0.6; };
    {
        const arena::LevelArena level(rockOnly(ground), twenty, {.batters = 2, .crawlers = 1});
        const auto& spawns = level.arena().spawns;
        require(spawns.batters.size() == 2 && spawns.crawlers.size() == 1, "a spawn for each character");
        require(standsOnFloor(spawns.batters[0]), "the batter stands one unit above the floor");
        require(std::abs(spawns.batters[0].x - 3 * 25) < 1,
                "the first batter is a metre in on the walkable line");
        require(standsOnFloor(spawns.batters[1]) && spawns.batters[1].x != spawns.batters[0].x,
                "the second batter stands beside her");
        const prkos::math::Vec2 crawler = spawns.crawlers[0];
        require(standsOnFloor(crawler), "the Crawler is on the same ground");
        require(std::abs(crawler.x - spawns.batters[0].x - 3 * 25) < 1, "three metres beside her");
    }
    {
        const arena::LevelArena level(rockOnly(ground), twenty, {.spawnM = prkos::WorldPoint{12, 2}});
        const auto at = level.arena().spawns.batters[0];
        require(std::abs(at.x - 300) < 1e-9 && standsOnFloor(at),
                "a point in the air is dropped onto the floor");
    }
    {
        const arena::LevelArena level(rockOnly(ground), twenty, {.spawnM = prkos::WorldPoint{12, 8}});
        require(standsOnFloor(level.arena().spawns.batters[0]), "a point in the ground is lifted out of it");
    }
    {
        prkos::GroundSurvey bare = block({{0, 6}, {20, 6}, {20, 10}, {0, 10}});
        const arena::LevelArena level(rockOnly(bare), twenty);
        const auto at = level.arena().spawns.batters[0];
        require(std::abs(at.x - 250) < 1e-9 && standsOnFloor(at),
                "without a walkable line: the centre, dropped");
    }
    {
        // Next to a wall: the Crawler goes to the other side when there is no ground the same height.
        prkos::GroundSurvey ledge = block({{0, 6}, {8, 6}, {8, 10}, {0, 10}});
        ledge.walks.push_back({u"top", {{6, 6}, {7.9, 6}}});
        const arena::LevelArena level(rockOnly(ledge), twenty);
        const auto& s = level.arena().spawns;
        require(s.crawlers[0].x < s.batters[0].x, "the Crawler stands on the ground there is, left of her");
        require(std::abs(s.crawlers[0].y - s.batters[0].y) < 0.6, "on the same ground");
    }
    std::puts("  spawns: ok");
}

void chosen() {
    // Ground from y = 8 m for the left 14 m, a pit right of it; a cliff 4 m wide on its left, and a ceiling
    // over x 8 to 10 m that leaves 2 m.
    prkos::GroundSurvey ground = block({{0, 1}, {4, 1}, {4, 8}, {14, 8}, {14, 18}, {0, 18}});
    ground.solids[u"ceiling"] =
        std::make_shared<const prkos::SolidRegion>(prkos::solidRegion({{8, 5}, {10, 5}, {10, 6}, {8, 6}}));
    const arena::LevelArena level(rockOnly(ground), {0, 20, 0, 20});
    const prkos::math::Vec2 box{18, 44};
    const auto at = [&](double xM, double yM) {
        const auto units = level.spawnAt({xM, yM}, box);
        require(units.has_value(), "a place for (" + std::to_string(xM) + ", " + std::to_string(yM) + ") m");
        require(!prkos::platformer::boxHits(level.arena().solid, *units, box.x, box.y),
                "she has room where she is put");
        return level.toMetres(*units);
    };
    const auto near = [](prkos::WorldPoint a, prkos::WorldPoint b, double within) {
        return std::hypot(a.x - b.x, a.y - b.y) <= within;
    };
    require(near(at(6, 4), {6, 4}, 1e-9), "in the air: just there");
    require(near(at(6, 8.1), {6, 8}, .12), "a little in the floor: on it");
    require(near(at(4.1, 6), {4.36, 6}, .12), "too close to the wall: beside it, at the same height");
    require(near(at(3, 6), {4.36, 6}, .12), "in the wall: out of it, not up it");
    require(near(at(9, 7.6), {9, 7.8}, .25), "head in the ceiling: down under it");
    require(near(at(7, 15), {7, 8}, .12), "deep in the rock: on the ground above");
    require(!level.spawnAt({17, 5}, box), "over the pit: nowhere");
    require(!level.spawnAt({-9, 5}, box), "outside the level: nowhere");
    std::puts("  chosen: ok");
}

// A level's ground as the game makes it.
struct LoadedLevel {
    prkos::LevelDocument document;
    std::shared_ptr<const prkos::LevelTerrain> terrain;
    std::vector<prkos::buildings::Building> buildings;
    std::optional<prkos::BuiltGround> ground;
    prkos::Bounds bounds{};

    explicit LoadedLevel(const fs::path& file) : LoadedLevel(prkos::LevelDocument::load(file)) {}
    explicit LoadedLevel(prkos::LevelDocument given) : document(std::move(given)) {
        if (document.terrain) {
            terrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                             document.perspective, document.contentBounds());
        }
        buildings = prkos::castBuildings(document, terrain);
        ground.emplace(terrain ? terrain->ground : prkos::GroundSurvey{}, buildings);
        bounds = arena::levelExtent(document, buildings);
    }
};

void level(const fs::path& assets, const std::vector<std::string>& names) {
    for (const std::string& name : names) {
        const LoadedLevel loaded(assets / "levels/examples" / (name + ".json"));
        const prkos::BuiltGround& ground = *loaded.ground;
        const arena::LevelArena arena(ground, loaded.bounds);
        // Sample points at random; skip those so near an edge that the plain outline may lie on their other
        // side (and a cell is judged by its centre).
        constexpr double near = arena::outlineToleranceM + 0.015;
        std::size_t checked = 0, solid = 0;
        const double width = loaded.bounds.right - loaded.bounds.left,
                     height = loaded.bounds.bottom - loaded.bounds.top;
        std::uint64_t seed = 12345;
        const auto random = [&]() {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return static_cast<double>(seed >> 11) / 9007199254740992.0;
        };
        for (int i = 0; i < 40000; ++i) {
            const prkos::WorldPoint p{loaded.bounds.left + random() * width,
                                      loaded.bounds.top + random() * height};
            const auto inside = [&](prkos::WorldPoint q) { return ground.solid(q); };
            const bool here = inside(p);
            bool steady = true;
            for (int k = 0; k < 32 && steady; ++k) {
                // (all round it at two distances: a corner points in any direction)
                const double angle = k * std::numbers::pi / 8, r = k < 16 ? near : near / 2;
                steady = inside({p.x + r * std::cos(angle), p.y + r * std::sin(angle)}) == here;
            }
            if (!steady) {
                continue;
            }
            const prkos::math::Vec2 units = arena.toUnits(p);
            require(arena.solid(units.x, units.y) == here,
                    name + ": the arena and the ground disagree at (" + std::to_string(p.x) + ", " +
                        std::to_string(p.y) + ") m: the ground says " + (here ? "solid" : "empty"));
            ++checked;
            solid += here ? 1 : 0;
        }
        require(checked > 20000, name + ": enough sample points were away from an edge");
        // The floors stay where they are drawn.
        std::size_t stations = 0;
        for (const prkos::Path& walk : ground.walks) {
            for (std::size_t i = 0; i + 1 < walk.points.size(); ++i) {
                const prkos::WorldPoint a = walk.points[i], b = walk.points[i + 1];
                if (b.x - a.x < 0.3 || std::abs(b.y - a.y) > 0.5 * (b.x - a.x)) {
                    continue; // a riser, a steep bit
                }
                const prkos::WorldPoint middle{(a.x + b.x) / 2, (a.y + b.y) / 2};
                if (!ground.solid({middle.x, middle.y + 0.1}) || ground.solid({middle.x, middle.y - 0.1})) {
                    continue; // a drawn line off the ground
                }
                const prkos::math::Vec2 below = arena.toUnits({middle.x, middle.y + 0.08}),
                                        above = arena.toUnits({middle.x, middle.y - 0.08});
                require(arena.solid(below.x, below.y) && !arena.solid(above.x, above.y),
                        name + ": the floor at (" + std::to_string(middle.x) + ", " +
                            std::to_string(middle.y) + ") m is where it is drawn");
                ++stations;
            }
        }
        std::printf("  %s: %zu points agree (%zu solid), %zu on floors; %d x %d cells, %.2f MiB, %.1f ms\n",
                    name.c_str(), checked, solid, stations, arena.columns(), arena.rows(),
                    static_cast<double>(arena.bytes()) / 1048576.0, arena.buildMs());
    }
}

void session(const fs::path& assets, const std::string& name) {
    const LoadedLevel loaded(assets / "levels/examples" / (name + ".json"));
    const arena::LevelArena arena(*loaded.ground, loaded.bounds);
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds = play::loadSeedKinds(assets / "seeds/kinds.json", behaviours);
    play::SessionTuning tuning;
    play::Session session(arena.arena(), tuning, kinds, behaviours,
                          {.batters = 1, .crawlers = 1, .sources = 1});
    prkos::input::Controls keys(session.actions().set);
    prkos::input::ActionScript script;
    script.hold(session.actions().right, 1.5, 1.5);
    prkos::input::Controls scripted(session.actions().set);
    const double startY = session.batter(0).body.position.y;
    double highest = startY, lowest = startY;
    const double startX = session.batter(0).drawnPosition.x;
    for (int frame = 0; frame < 60 * 3; ++frame) {
        const prkos::input::ActionFrame input = scripted.update(script.valuesAt(frame / 60.0));
        session.step(1.0 / 60, std::span(&input, 1));
        const double y = session.batter(0).body.position.y;
        if (frame < 90) { // standing; later she runs, maybe off the edge of the ground
            highest = std::min(highest, y);
            lowest = std::max(lowest, y);
            // (she is drawn on the ground under her middle, evened out; the box rests on the highest near it)
            const prkos::math::Vec2 drawn = session.batter(0).drawnPosition;
            require(!arena.arena().solid(drawn.x, drawn.y - 2), name + ": she is drawn in the ground");
        }
        if (frame == 59) {
            require(std::abs(session.batter(0).drawnPosition.x - startX) < 5,
                    name + ": she stands when nothing is asked");
        }
    }
    require(lowest - startY < 3,
            name + ": she did not sink into the ground (from y " + std::to_string(startY) + " to " +
                std::to_string(lowest) + ", spawn " + std::to_string(arena.arena().spawns.batters[0].x) +
                ", " + std::to_string(arena.arena().spawns.batters[0].y) + ", arena " +
                std::to_string(arena.arena().width) + " x " + std::to_string(arena.arena().height) + ")");
    require(session.batter(0).drawnPosition.x != startX, name + ": she moved when asked to");
    std::printf("  session on %s: she stood, then ran from x %.0f to %.0f units, y while standing between "
                "%.1f and %.1f\n",
                name.c_str(), startX, session.batter(0).drawnPosition.x, highest, lowest);
}

void built(const fs::path& assets) {
    // A cliff with a room dug into its foot (the vault, x 28 to 36 m, floor 21.5 m), a tunnel from it into a
    // hall half in the cliff (x 40 to 52 m), all three floors at one height.
    const LoadedLevel loaded(assets / "levels/examples/set-in-rock.json");
    const arena::LevelArena arena(*loaded.ground, loaded.bounds, {.spawnM = prkos::WorldPoint{31, 20}});
    const arena::LevelArena whole(rockOnly(loaded.terrain->ground), loaded.bounds);
    const auto at = [](const arena::LevelArena& a, double xM, double yM) {
        const prkos::math::Vec2 units = a.toUnits({xM, yM});
        return a.solid(units.x, units.y);
    };
    require(at(whole, 32, 19.5), "without the buildings the room dug into the cliff is rock");
    require(!at(arena, 32, 19.5), "the room dug into the cliff is open");
    require(!at(arena, 38, 20.5), "the tunnel from it to the hall is open");
    require(!at(arena, 42, 15), "the hall, half in the cliff, is open");
    require(at(arena, 39.75, 15), "the hall's wall in the cliff is solid");
    require(at(arena, 32, 21.7), "the room's floor is solid");
    require(at(arena, 10, 18), "the rock no building takes stays solid");

    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds = play::loadSeedKinds(assets / "seeds/kinds.json", behaviours);
    play::SessionTuning tuning;
    play::Session session(arena.arena(), tuning, kinds, behaviours,
                          {.batters = 1, .crawlers = 1, .sources = 1});
    const prkos::WorldPoint start = arena.toMetres(session.batter(0).drawnPosition);
    require(std::abs(start.y - 21.5) < 0.1 && start.x > 28 && start.x < 36,
            "she starts on the floor of the room dug into the cliff, at (" + std::to_string(start.x) + ", " +
                std::to_string(start.y) + ") m");
    prkos::input::ActionScript script;
    script.hold(session.actions().right, 0.5, 4);
    prkos::input::Controls scripted(session.actions().set);
    double lowest = start.y, highest = start.y;
    for (int frame = 0; frame < 60 * 4; ++frame) {
        const prkos::input::ActionFrame input = scripted.update(script.valuesAt(frame / 60.0));
        session.step(1.0 / 60, std::span(&input, 1));
        const double y = arena.toMetres(session.batter(0).drawnPosition).y;
        lowest = std::max(lowest, y);
        highest = std::min(highest, y);
    }
    const prkos::WorldPoint end = arena.toMetres(session.batter(0).drawnPosition);
    require(end.x > 41, "she ran through the tunnel into the hall, to x " + std::to_string(end.x) + " m");
    require(lowest - start.y < 0.1 && start.y - highest < 0.5, "she ran on one floor, between y " +
                                                                   std::to_string(highest) + " and " +
                                                                   std::to_string(lowest) + " m");
    std::printf("  built: she ran from (%.2f, %.2f) to (%.2f, %.2f) m, y between %.2f and %.2f\n", start.x,
                start.y, end.x, end.y, highest, lowest);
}

void buildingsAlone(const fs::path& assets) {
    auto document = prkos::LevelDocument::load(assets / "levels/examples/set-in-rock.json");
    document.terrain.reset();
    const LoadedLevel loaded(document);
    const auto drawn = loaded.document.contentBounds().value();
    require(std::abs(drawn.bottom - 21.5) < 1e-9 && loaded.bounds.bottom > drawn.bottom + 0.1,
            "the level reaches under the lowest floor drawn, to y " + std::to_string(loaded.bounds.bottom));
    const arena::LevelArena arena(*loaded.ground, loaded.bounds);
    for (const prkos::Path& floor : loaded.ground->walks) {
        const prkos::WorldPoint a = floor.points.front(), b = floor.points.back();
        const prkos::math::Vec2 under = arena.toUnits({(a.x + b.x) / 2, (a.y + b.y) / 2 + 0.05});
        require(floor.points.size() > 2 || arena.solid(under.x, under.y),
                "the floor at (" + std::to_string((a.x + b.x) / 2) + ", " + std::to_string((a.y + b.y) / 2) +
                    ") m is solid");
    }
    const prkos::math::Vec2 feet = arena.arena().spawns.batters[0];
    require(!arena.solid(feet.x, feet.y) && arena.solid(feet.x, feet.y + 2),
            "she starts standing on a building's floor, at (" + std::to_string(arena.toMetres(feet).x) +
                ", " + std::to_string(arena.toMetres(feet).y) + ") m");
    std::puts("  buildings alone: ok");
}

// A hall with rounded corners, nothing else: her feet are where its outline is drawn.
void round(const fs::path& assets) {
    prkos::LevelDocument document;
    document.buildingRooms = {{u"hall", {0, 14, -7, 0}}};
    const LoadedLevel loaded(std::move(document));
    const arena::LevelArena arena(*loaded.ground, loaded.bounds);
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds = play::loadSeedKinds(assets / "seeds/kinds.json", behaviours);
    const play::SessionTuning tuning;
    const prkos::math::Vec2 box{tuning.batter.model.params.width, tuning.batter.model.params.height};
    // Runs from a place to the right; how far down or up the ground took her.
    const auto run = [&](prkos::WorldPoint from, double seconds) {
        play::Session session(arena.arena(), tuning, kinds, behaviours,
                              {.batters = 0, .crawlers = 0, .sources = 0, .experiment = true});
        session.addBatter(arena.toUnits(from));
        play::CharacterButtons asked;
        session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                          [&](const play::CommandMoment&) { return asked; });
        const auto& body = session.batter(0).body;
        double stood = 0, lowest = -1e9, highest = 1e9;
        for (int k = 0; k < 60 + int(seconds * 120); ++k) {
            asked.right = k >= 60;
            session.step(1.0 / 120, {});
            require(!prkos::platformer::boxHits(arena.arena().solid, body.position, box.x, box.y),
                    "she is never inside the building");
            const double y = arena.toMetres(body.position).y;
            if (k == 59) {
                require(body.onGround, "she stands before she runs");
                stood = y;
            }
            if (k >= 60 && body.onGround) {
                bool touches = false;
                for (double x = -box.x / 2; x <= box.x / 2; x += 1) {
                    for (const double under : {0.5, 1.0, 1.5, 2.0}) {
                        touches |= arena.solid(body.position.x + x, body.position.y + under);
                    }
                }
                require(touches, "on the ground she touches it");
                lowest = std::max(lowest, y);
                highest = std::min(highest, y);
            }
        }
        return std::pair{lowest - stood, stood - highest};
    };
    const auto [down, over] = run({9, -7.6}, 1.2);
    require(down > 0.4, "the round corner takes her down before she falls, " + std::to_string(down) + " m");
    require(over < 0.1, "nothing on the roof lifts her");
    const auto [under, up] = run({9, -0.1}, 1.5);
    require(under < 0.05 && up < 0.45, "inside she stays on the floor, or stands up in the cove at the wall");
    std::printf("  round: %.2f m down along the roof's corner, %.2f m up at the wall inside\n", down, up);
}

/// The mechanics room is what its moves need: measured in the arena, with her standing height as the measure.
void practiceRoom(const fs::path& assets) {
    const LoadedLevel loaded(assets / "levels/demos/mechanics-room.json");
    const arena::LevelArena level(*loaded.ground, loaded.bounds);
    const play::Arena& ground = level.arena();
    const double her = prkos::platformer::Params{}.height / play::unitsPerMetre;
    /// Metres from a free place to the first solid one that way.
    const auto way = [&](prkos::WorldPoint from, double dx, double dy) {
        double far = 0;
        for (; far < 60; far += .02) {
            const auto at = level.toUnits({from.x + dx * far, from.y + dy * far});
            if (ground.solid(at.x, at.y)) {
                break;
            }
        }
        return far;
    };
    for (const double y : {-5., -9., -14., -20.}) {
        const double wide = way({30, y}, -1, 0) + way({30, y}, 1, 0);
        std::printf("  shaft at %.0f m: %.2f m, %.2f of her\n", y, wide, wide / her);
        require(std::abs(wide / her - 4) < .3, "the shaft is four of her wide");
    }
    const double corridor = way({42, -1}, 0, -1) + way({42, -1}, 0, 1);
    std::printf("  corridor: %.2f m high, %.2f of her\n", corridor, corridor / her);
    require(corridor / her > 1.2 && corridor / her < 1.9, "the corridor is narrow");
    const double low = way({71, -1}, 0, -1) + way({71, -1}, 0, 1);
    require(low / her > 1.05 && low / her < 1.5, "she fits under the low ceiling, standing");
    std::printf("  low ceiling: %.2f m, %.2f of her\n", low, low / her);
    const double ledge = 9 - way({70, -9}, 0, 1) + way({62, -1}, 0, 1) - 1;
    std::printf("  ledge: %.2f m up, %.2f of her\n", ledge, ledge / her);
    require(ledge / her > 4, "the ledge is higher than four of her");
    // (its face to the right leans over the ground)
    const double lean =
        std::atan2(4., way({58.5, -1}, -1, 0) - way({58.5, -5}, -1, 0)) * 180 / std::numbers::pi;
    std::printf("  slanted wall: %.0f degrees\n", lean);
    require(lean > 55 && lean < 75, "one wall is slanted");
}

/// @brief One jump of a batter: where she leaves the ground, by which wall she goes up, if any, and onto
/// what.
struct Hop {
    double from;                ///< Level metres, along.
    prkos::WorldPoint onto;     ///< On top of a platform.
    std::optional<double> wall; ///< Where it stands, along.
};

/// The room under the ground is reached and left on foot; its low platforms by jumps alone, its high ones by
/// walls: a batter does each, and they are higher over the low ones than she jumps twice.
void threeRooms(const fs::path& assets) {
    const LoadedLevel loaded(assets / "levels/demos/three-rooms.json");
    const auto& document = loaded.document;
    const arena::LevelArena level(*loaded.ground, loaded.bounds);
    require(document.buildingRooms.size() == 3, "three rooms");
    const auto &hall = document.buildingRooms[0], &tower = document.buildingRooms[1],
               &below = document.buildingRooms[2];
    const auto wide = [](const auto& room) { return room.bounds.right - room.bounds.left; };
    const auto area = [&](const auto& room) { return wide(room) * (room.bounds.bottom - room.bounds.top); };
    const auto before = prkos::LevelDocument::load(assets / "levels/demos/mechanics-room.json");
    require(hall.bounds == before.buildingRooms[0].bounds, "the first is the mechanics room's");
    require(wide(tower) < .9 * wide(before.buildingRooms[1]) && !tower.windows.empty() &&
                tower.windows[0].kind == hall.windows.at(0).kind,
            "the second is narrower than the mechanics room's, with the first one's window");
    require(std::abs(area(below) / area(hall) - 2) < .05, "the third is twice the first");
    require(below.bounds.top > -4 && loaded.document.buildingTunnels.size() == 1, "it lies in the rock");

    // ---- on foot and by jumps
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds = play::loadSeedKinds(assets / "seeds/kinds.json", behaviours);
    play::SessionTuning tuning;
    play::loadMovement(tuning, assets / "movement");
    play::Session session(level.arena(), tuning, kinds, behaviours,
                          {.batters = 0, .crawlers = 0, .sources = 0, .experiment = true});
    session.addBatter(level.toUnits({tower.bounds.left + 2, -.1}));
    play::CharacterButtons asked;
    session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                      [&](const play::CommandMoment&) { return asked; });
    const auto& body = session.batter(0).body;
    const auto here = [&] { return level.toMetres(body.position); };
    /// Runs until she is there, or for ten seconds.
    const auto run = [&](double toX) {
        for (int k = 0; k < 1200 && std::abs(here().x - toX) > .15; ++k) {
            asked = {.left = here().x > toX, .right = here().x < toX};
            session.step(1. / 120, {});
        }
        asked = {};
        return std::abs(here().x - toX) <= .15;
    };
    session.moveSpawn({play::CharacterKind::Batter, 0}, level.toUnits({-6, -.2}));
    require(run(5), "she runs in from outside: a lintel is no steep rock, the step under it no obstacle");
    require(run(-6) && run(5), "and out, and in again");
    // On the ledge of the cliff before the hall: a chipped wall with a slope a metre up is no step.
    session.moveSpawn({play::CharacterKind::Batter, 0}, level.toUnits({-15.3, 13.9}));
    asked = {};
    for (int k = 0; k < 120; ++k) {
        session.step(1. / 120, {});
    }
    require(body.onGround && here().y > 13.8, "she stands on the ledge of the cliff");
    asked = {.right = true};
    for (int k = 0; k < 240; ++k) {
        session.step(1. / 120, {});
        require(k < 120 || (body.onGround && here().y > 13.8), "she stays on it, run against the wall");
    }
    session.moveSpawn({play::CharacterKind::Batter, 0}, level.toUnits({5, -.2}));
    require(run(below.bounds.left + 3) && here().y > below.bounds.bottom - .5, "she runs down the tunnel");
    require(run(tower.bounds.left + 3) && here().y > -.5 && here().y < .1, "and up again");
    require(run(below.bounds.left + 3), "and down");

    /// As a player would: she runs, jumps, goes up the wall, and jumps once more where she falls short.
    const auto hops = [&](const Hop& hop) {
        if (!run(hop.from)) {
            return false;
        }
        int pause = 0;
        for (int k = 0; k < 120 * 6; ++k, --pause) {
            const auto at = here();
            if (k > 20 && body.onGround) {
                asked = {};
                return std::abs(at.y - hop.onto.y) < .1 && std::abs(at.x - hop.onto.x) < 1.6;
            }
            const bool rising = hop.wall && at.y > hop.onto.y + .6;
            const double to = rising ? *hop.wall : hop.onto.x;
            asked = {.left = at.x > to + .1, .right = at.x < to - .1, .jumpHeld = true};
            const bool again = body.velocity.y > 0 && (rising ? body.wallInReach != 0
                                                              : body.jumpsMade == 1 && at.y > hop.onto.y - 1);
            asked.jumpPressed = k == 0 || (again && pause <= 0);
            if (asked.jumpPressed) {
                pause = 12;
            }
            session.step(1. / 120, {});
        }
        return false;
    };
    const auto top = [&](const char16_t* id) {
        const auto& p = *std::ranges::find(document.buildingPlatforms, std::u16string(id),
                                           &prkos::buildings::Platform::id);
        return prkos::WorldPoint{(p.points.front().x + p.points.back().x) / 2, p.points.front().y};
    };
    const auto lowStep = top(u"low-step"), middle = top(u"middle"), rightStep = top(u"right-step"),
               leftHigh = top(u"left-high"), highest = top(u"top"), rightHigh = top(u"right-high");
    const auto jumps = prkos::platformer::jumpSummary(tuning.batter.model);
    const double twice = jumps.heldApexMetres + jumps.doubleApexMetres;
    for (const auto& high : {leftHigh, highest, rightHigh}) {
        for (const auto& low : {lowStep, middle, rightStep}) {
            require(low.y - high.y > twice + .2, "a high platform is within two jumps of a low one");
        }
    }
    const double left = below.bounds.left, right = below.bounds.right;
    require(hops({lowStep.x - 3, lowStep, {}}), "onto the low step");
    require(hops({lowStep.x + 1.2, middle, {}}), "onto the middle one");
    require(hops({middle.x + 1, rightStep, {}}), "onto the right step");
    require(hops({rightStep.x + .7, rightHigh, right}), "by the right wall onto the right high one");
    require(hops({rightHigh.x - 1, highest, {}}), "onto the highest");
    require(hops({highest.x - 1, leftHigh, {}}), "down onto the left high one");
    require(hops({leftHigh.x + 1, lowStep, {}}), "down to the low step");
    require(hops({lowStep.x - 1.2, leftHigh, left}), "by the left wall onto the left high one");

    // ---- its orbs
    const auto rooms = enemies::levelRooms(document.buildingRooms, document.buildingTunnels,
                                           document.buildingStyle, level.originM());
    require(rooms.size() == 4 && !rooms[3].way.empty(), "the tunnel is the fourth of its rooms");
    enemies::Enemies foes(level.arena(), rooms);
    enemies::fillRooms(foes, level.toUnits({3, -1}), 1);
    const auto count = [&] {
        std::array<int, 4> in{};
        for (const auto& orb : foes.all()) { // (where two spaces meet, the room has the place)
            require(orb.room >= 0 && foes.roomAt(orb.position) == orb.room, "one is out");
            ++in[std::size_t(orb.room)];
        }
        return in;
    };
    require(count() == std::array{5, 7, 13, 6}, "each room is full at the start");
    const enemies::Room passage = rooms[3]; // (a copy, as the practice has it)
    enemies::PollenPlacement more = enemies::inRoom;
    more.count = 8;
    const auto homes =
        enemies::pollenHomesIn(foes.wallsIn(passage), passage, level.toUnits({3, -1}), 1, more);
    require(homes.size() == 8, "there is room for two more in the tunnel");
    for (const auto home : homes) {
        require(foes.roomAt(home) == 3, "and they are in it, not in the rooms it joins");
    }
    play::Strikeables things;
    std::vector<play::PlayEvent> hits;
    const auto flight = tuning.flight.rules(tuning.batter.model.params);
    for (int k = 0; k < 120 * 60; ++k) {
        hits.clear();
        if (k % 240 == 0 && !foes.all().empty()) { // (sent every way, doors and the tunnel too)
            const auto& orb = foes.all()[std::size_t(k / 240 * 7) % foes.all().size()];
            const double way = k / 240 * 2.4;
            hits.push_back({.kind = play::PlayEvent::Kind::ThingStruck,
                            .thing = orb.thing,
                            .point = orb.position,
                            .velocity = prkos::math::Vec2{std::cos(way), std::sin(way)} * 528.});
        }
        foes.beginFrame();
        foes.step(1. / 120, things, hits, flight, {.meanSeconds = 4});
        const auto in = count();
        require(in[0] <= 5 && in[1] <= 7 && in[2] <= 13 && in[3] <= 6, "more in a room than its number");
    }
    std::puts("  three rooms: ok");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 3) {
        std::fprintf(stderr, "usage: arena_tests <case> <assets folder> [levels]\n");
        return 2;
    }
    const std::string which = argv[1];
    const fs::path assets = argv[2];
    const std::vector<std::string> names(argv + 3, argv + argc);
    if (which == "holes") {
        holes();
    } else if (which == "edges") {
        edges();
    } else if (which == "outline") {
        outline();
    } else if (which == "spawns") {
        spawns();
    } else if (which == "chosen") {
        chosen();
    } else if (which == "level") {
        level(assets, names);
    } else if (which == "session" && !names.empty()) {
        session(assets, names[0]);
    } else if (which == "built") {
        built(assets);
    } else if (which == "buildings") {
        buildingsAlone(assets);
    } else if (which == "round") {
        round(assets);
    } else if (which == "practice") {
        practiceRoom(assets);
    } else if (which == "rooms") {
        threeRooms(assets);
    } else {
        std::fprintf(
            stderr,
            "usage: arena_tests holes|edges|outline|spawns|chosen|level|session|built|buildings|round|"
            "practice|rooms <assets folder> [levels]\n");
        return 2;
    }
    std::printf("game.arena.%s: passed\n", which.c_str());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.arena FAILED: %s\n", error.what());
    return 1;
}
