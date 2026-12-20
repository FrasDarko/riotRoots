// What a thing of a level is follows from the level alone: not from the place it has in the file, from what
// was made before it, or from what happened to it in between. On an example level, with one of its rooms
// moved about:
//
//     identity_tests <level> <room>
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/procgen/terrainContact/terrainContact.hpp"
#include "prkos/runtime/buildingScene.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {
using namespace prkos;
using buildings::Building;
using terrainContact::TerrainContact;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/// Everything derived of a level, made afresh or, as an editor does, with what there was before.
struct Derived {
    LevelDocument document;
    std::shared_ptr<const LevelTerrain> terrain;
    std::vector<Building> built;
    BuiltGround ground;
    std::shared_ptr<const TerrainContact> contact;

    explicit Derived(LevelDocument level, const Derived* before = nullptr)
        : document(std::move(level)),
          terrain(generateTerrain(*document.terrain, TerrainDetail::Full,
                                  before ? before->terrain.get() : nullptr, document.perspective,
                                  document.contentBounds())),
          built(castBuildings(document, terrain, keeping(before))), ground(terrain->ground, built),
          contact(terrainContact::build({.scene = &terrain->scene,
                                         .frontZ = terrain->frontZ,
                                         .buildings = built,
                                         .walks = ground.walks,
                                         .previous = before ? before->contact.get() : nullptr})) {}

private:
    static buildings::Surroundings keeping(const Derived* before) {
        buildings::Surroundings around;
        if (before) {
            around.previous = before->built;
        }
        return around;
    }
};

// ---- the same thing, whatever its place in a list ------------------------------------------------------
std::set<Id> nameOf(const Building& building) {
    std::set<Id> name(building.rooms.begin(), building.rooms.end());
    name.insert(building.tunnels.begin(), building.tunnels.end());
    name.insert(building.platforms.begin(), building.platforms.end());
    return name;
}
std::map<std::set<Id>, const Building*> byName(const std::vector<Building>& built) {
    std::map<std::set<Id>, const Building*> named;
    for (const auto& building : built) {
        require(named.emplace(nameOf(building), &building).second, "two buildings have the same parts");
    }
    return named;
}
/// A ring from its first point on, whichever it is given from, without the points along its straight edges:
/// where two parts meet, which of them came first decides whether the seam leaves one.
Ring turned(const Ring& given) {
    Ring ring;
    for (size_t k = 0; k < given.size(); ++k) {
        const WorldPoint last = given[(k + given.size() - 1) % given.size()], at = given[k],
                         next = given[(k + 1) % given.size()];
        if ((at.x - last.x) * (next.y - at.y) - (at.y - last.y) * (next.x - at.x) != 0) {
            ring.push_back(at);
        }
    }
    const auto first = std::ranges::min_element(
        ring, [](WorldPoint a, WorldPoint b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    std::ranges::rotate(ring, first);
    return ring;
}
bool sameRing(const Ring& a, const Ring& b) {
    return turned(a) == turned(b);
}
bool sameRings(const std::vector<Ring>& a, const std::vector<Ring>& b) {
    return std::ranges::is_permutation(a, b, sameRing);
}
/// Less what is no more than a place in a list or a mark for what may be kept.
bool sameSupport(buildings::Support a, buildings::Support b) {
    const bool joined = sameRings(a.depth.joined, b.depth.joined);
    for (auto* support : {&a, &b}) {
        support->standsOn.reset();
        support->rockRevision = 0;
        support->depth.joined.clear();
    }
    return joined && a == b;
}
/// @return What of two buildings differs, or nothing.
std::string difference(const Building& a, const Building& b) {
    using std::ranges::is_permutation;
    const std::pair<const char*, bool> parts[]{
        {"footprint", sameRings(a.footprint, b.footprint)},
        {"solid", sameRings(a.solid, b.solid)},
        {"space of the tunnels", sameRings(a.tunnelSpace, b.tunnelSpace)},
        {"what it takes of the rock", sameRings(a.taken, b.taken)},
        {"hollows", is_permutation(a.hollows, b.hollows)},
        {"floors", is_permutation(a.floors, b.floors)},
        {"windows", is_permutation(a.windows, b.windows)},
        {"supports", is_permutation(a.supports, b.supports, sameSupport)},
        {"bounds", a.bounds == b.bounds},
    };
    std::string names;
    for (const auto& [name, same] : parts) {
        if (!same) {
            names += (names.empty() ? "" : ", ") + std::string(name);
        }
    }
    return names;
}
std::string text(const std::set<Id>& name) {
    std::string out;
    for (const auto& id : name) {
        for (const char16_t c : id) {
            out += char(c);
        }
        out += ' ';
    }
    return out;
}
void sameThings(const Derived& a, const Derived& b, const std::string& when) {
    const auto first = byName(a.built), second = byName(b.built);
    require(first.size() == second.size(), when + ": another number of buildings");
    for (const auto& [name, building] : first) {
        const auto other = second.find(name);
        require(other != second.end(), when + ": no building of " + text(name));
        const auto wrong = difference(*building, *other->second);
        require(wrong.empty(), when + ": another " + wrong + " of " + text(name));
    }
    require(std::ranges::is_permutation(a.ground.walks, b.ground.walks), when + ": other ways to walk");
}
constexpr auto equal = [](const auto& p, const auto& q) { return p && q ? *p == *q : !p && !q; };
bool sameOnRock(const TerrainContact& a, const TerrainContact& b) {
    return a.layer && b.layer && std::ranges::equal(a.layer->blocks, b.layer->blocks, equal);
}
/// Also what lies on the buildings.
bool sameTraces(const TerrainContact& a, const TerrainContact& b) {
    return sameOnRock(a, b) && std::ranges::equal(a.shell, b.shell, equal);
}
/// Every triangle that is drawn of the buildings, as a number, in no order.
std::vector<std::uint64_t> drawnOf(const Derived& level) {
    const auto scene =
        paint::prepareBuildingScene(level.document, level.built, level.terrain.get(), level.ground.walks);
    std::vector<std::uint64_t> all;
    using Triangle = std::array<paint::BuildingVertex, 3>;
    static_assert(std::is_trivially_copyable_v<Triangle>);
    for (const auto& list : {scene.front, scene.behind}) {
        for (size_t k = 0; list && k + 2 < list->size(); k += 3) {
            std::array<unsigned char, sizeof(Triangle)> bytes;
            std::memcpy(bytes.data(), list->data() + k, bytes.size());
            std::uint64_t hash = 14695981039346656037ull;
            for (const auto byte : bytes) {
                hash = (hash ^ byte) * 1099511628211ull;
            }
            all.push_back(hash);
        }
    }
    std::ranges::sort(all);
    return all;
}

// ---- the place in the file -----------------------------------------------------------------------------
void orderSaysNothing(const Derived& level) {
    auto document = level.document;
    std::ranges::reverse(document.buildingRooms);
    std::ranges::reverse(document.buildingTunnels);
    std::ranges::reverse(document.buildingPlatforms);
    std::ranges::reverse(document.buildingOpenings);
    const Derived turned(document);
    sameThings(level, turned, "listed the other way round");
    require(sameOnRock(*level.contact, *turned.contact),
            "listed the other way round: other traces on the rock");
    const auto drawn = drawnOf(level);
    require(!drawn.empty() && drawn == drawnOf(turned),
            "listed the other way round: other triangles are drawn");
}

void aFileKeepsEverything(const Derived& level, const Id& room) {
    const auto read = LevelDocument::parse(level.document.serialize());
    const Derived again(read);
    require(again.built == level.built && sameTraces(*again.contact, *level.contact),
            "a level written and read is another one");
    // What is taken out of a level may be named in a save: nothing new may go by its name.
    auto less = read;
    const auto added = less.allocateId("room");
    less.buildingRooms.push_back({.id = added, .bounds = {500, 510, 0, 4}});
    std::erase_if(less.buildingRooms, [&](const auto& r) { return r.id == added || r.id == room; });
    auto later = LevelDocument::parse(less.serialize());
    const auto next = later.allocateId("room");
    require(next != added && next != room, "the name of a room that was taken out is given again");
}

// ---- one room moved about --------------------------------------------------------------------------------
/// Further from a building than this nothing of it changes the traces on the rock.
constexpr double farM = 2 * terrainContact::haloM;

void changedQuickly(const Derived& level, const Id& room) {
    const auto with = [&](auto&& change) {
        auto document = level.document;
        const auto it = std::ranges::find(document.buildingRooms, room, &buildings::Room::id);
        require(it != document.buildingRooms.end(), "the level has no such room");
        change(document, it);
        return document;
    };
    const auto moved = [&](double dx) {
        return with([&](LevelDocument&, auto it) {
            const auto move = [&](Bounds& b) {
                b.left += dx;
                b.right += dx;
            };
            move(it->bounds);
            for (auto& window : it->windows) {
                move(window.bounds);
            }
        });
    };
    const auto removed = with([](LevelDocument& document, auto it) { document.buildingRooms.erase(it); });
    // Within a block of the traces (4 m), over its border, into what stands beside it, away, and back.
    const std::pair<const char*, LevelDocument> steps[]{
        {"moved by half a metre", moved(-.5)},
        {"moved on over a block's border", moved(-4.5)},
        {"moved into what is beside it", moved(-9)},
        {"moved back a little", moved(-4.5)},
        {"taken out", removed},
        {"put back", level.document},
    };
    const auto was = std::ranges::find(level.document.buildingRooms, room, &buildings::Room::id)->bounds;
    auto kept = std::make_unique<Derived>(level.document);
    for (const auto& [when, document] : steps) {
        auto next = std::make_unique<Derived>(document, kept.get());
        const Derived afresh(document);
        const std::string name = when;
        require(next->terrain->piecesBuilt == 0, name + ": the rock was generated again");
        require(next->built == afresh.built, name + ": another building than made afresh");
        require(next->ground.walks == afresh.ground.walks, name + ": other ways to walk than made afresh");
        require(sameTraces(*next->contact, *afresh.contact), name + ": other traces than made afresh");
        // What lies far from every building that changed is not made again: it is the very same.
        std::vector<Bounds> changed;
        for (const auto* built : {&kept->built, &next->built}) {
            const auto& other = built == &kept->built ? next->built : kept->built;
            for (const auto& building : *built) {
                if (std::ranges::find(other, building) == other.end()) {
                    changed.push_back(building.bounds);
                }
            }
        }
        size_t same = 0, far = 0;
        for (const auto& block : kept->contact->layer->blocks) {
            const double size = terrain::contact::blockM, left = block->x * size, top = block->y * size;
            if (std::ranges::none_of(changed, [&](const Bounds& b) {
                    return left < b.right + farM && left + size > b.left - farM && top < b.bottom + farM &&
                           top + size > b.top - farM;
                })) {
                ++far;
                same += next->contact->layer->at(block->x, block->y) == block.get();
            }
        }
        require(same == far, name + ": " + std::to_string(far - same) + " of " + std::to_string(far) +
                                 " blocks of traces far from it were made again");
        require(far > 0 || level.built.size() < 3, name + ": nothing of the level is far from it");
        if (document.buildingRooms.size() < level.document.buildingRooms.size()) {
            const WorldPoint inside{(was.left + was.right) / 2, (was.top + was.bottom) / 2};
            require(level.ground.takes(inside) && !next->ground.takes(inside) &&
                        next->ground.solid(inside) == next->terrain->solid(inside),
                    "the rock of a room that was taken out is whole again");
            require(
                std::ranges::none_of(next->ground.walks, [&](const Path& walk) { return walk.id == room; }),
                "nobody walks in a room that was taken out");
        }
        kept = std::move(next);
    }
    require(kept->built == level.built && sameTraces(*kept->contact, *level.contact) &&
                kept->ground.walks == level.ground.walks,
            "a room that was moved about and put back is not what it was");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "usage: identity_tests <level> <room>");
        const Derived level(LevelDocument::load(argv[1]));
        const std::string name = argv[2];
        const Id room(name.begin(), name.end());
        orderSaysNothing(level);
        aFileKeepsEverything(level, room);
        changedQuickly(level, room);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
    return 0;
}
