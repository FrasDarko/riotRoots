/// @file
/// @brief Solid ground as neutral generation input: a hand-built GroundSurvey carries, digs in and
/// invalidates rooms and decks without any terrain generator.
#include "riot/core/localSeed.hpp"
#include "riot/level/constructionIslands.hpp"
#include "riot/level/spatialSurvey.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <ranges>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace riot;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
/// A 20 m bank whose flat top is walkable at Y = 3 m.
GroundSurvey bank() {
    GroundSurvey ground;
    ground.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}}));
    ground.walks.push_back({u"bank-top", {{-10, 3}, {10, 3}}});
    return ground;
}
LevelDocument roomAt(double top, double bottom) {
    LevelDocument document;
    architecture::Region room{u"room", {-4, 4, top, bottom}, "hall", "auto", {}, true, false, {}};
    room.envelope.emplace();
    document.regions.push_back(std::move(room));
    return document;
}
bool built(const ConstructionIslands& islands) {
    return std::ranges::any_of(islands.architectureSites(), [](const auto& site) {
        return std::ranges::any_of(site.second.plan->buildings,
                                   [](const auto& building) { return building.owner == u"room"; });
    });
}
// The building generated for the authored room (tunnels dug for it are buildings too).
const architecture::Building& roomBuilding(const ConstructionIslands& islands) {
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            if (building.owner == u"room") {
                return building;
            }
        }
    }
    throw std::runtime_error("The room was not built");
}
bool decided(const ConstructionIslands& islands, std::string_view reason) {
    return std::ranges::any_of(islands.architectureSites(), [&](const auto& site) {
        return std::ranges::any_of(site.second.plan->decisions, [&](const auto& decision) {
            return decision.owner == u"room" && decision.reason == reason;
        });
    });
}
void rooms() {
    const auto ground = bank();
    ConstructionIslands islands;

    // The same room is carried by the walk and has nothing to stand on without it.
    const auto standing = roomAt(-3, 3);
    islands.update(standing);
    require(!built(islands), "A room without any footing was built");
    islands.update(standing, ground);
    require(built(islands) && !decided(islands, "room-rock-conflict"),
            "A room standing on walkable ground was not carried");
    const auto carried = islands.architectureSites().begin()->second.plan;

    // Unchanged ground is part of the cache key: nothing is regenerated.
    auto stats = islands.update(standing, ground);
    require(stats.changedSites.empty() && islands.architectureSites().begin()->second.plan == carried,
            "Unchanged ground rebuilt a site");

    // A new solid object is a new revision, even for one unrelated to this site's bearing.
    auto revised = ground;
    revised.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-10, 3}, {10, 3}, {10, 12}, {-10, 12}}));
    stats = islands.update(standing, revised);
    require(stats.changedSites.size() == 1 && islands.architectureSites().begin()->second.plan != carried &&
                islands.ground().solids.at(u"bank") == revised.solids.at(u"bank"),
            "Changed ground did not regenerate the affected site");

    // Removing the ground removes the support again.
    stats = islands.update(standing);
    require(!built(islands) && stats.changedSites.size() == 1, "Removed ground left a carried room");

    // A room standing on the ground is not dug in: the bank keeps its identity and its walk.
    islands.update(standing, ground);
    require(islands.ground().solids.at(u"bank") == ground.solids.at(u"bank") &&
                islands.ground().walks == ground.walks && !decided(islands, "room-excavation"),
            "A room standing on the ground was dug in");
    require(std::ranges::any_of(roomBuilding(islands).shell,
                                [](const auto& piece) {
                                    return piece.role == architecture::RoomRole::Back && !piece.holes.empty();
                                }),
            "A hall standing in the open lost its rear window");

    // A room drawn into the solid is dug in: the bank loses the room's box, walls and floor slab
    // included, and the rock under the slab carries the room.
    auto remote = ground;
    remote.solids[u"remote"] =
        std::make_shared<const SolidRegion>(solidRegion({{20, 3}, {30, 3}, {30, 9}, {20, 9}}));
    const auto sunk = roomAt(1, 6);
    islands.update(sunk, remote);
    require(built(islands) && decided(islands, "room-excavation") && !decided(islands, "room-rock-conflict"),
            "A room drawn into solid ground was not dug in");
    const auto& dug = islands.ground();
    const auto& bank = *dug.solids.at(u"bank");
    require(!bank.contains({0, 4}) && !bank.contains({0, 6.1}) && !bank.contains({-4.3, 5}) &&
                bank.contains({0, 6.5}) && bank.contains({-5, 7}) && bank.contains({5, 7}),
            "The cut does not match the room with its walls and floor slab");
    require(dug.solids.at(u"remote") == remote.solids.at(u"remote"), "Digging replaced an untouched solid");
    require(dug.walks.size() == 2 && dug.walks[0].points.back().x < -4.4 &&
                dug.walks[1].points.front().x > 4.4,
            "The walk line was not cut at the sides of the room");
    const auto& roots = roomBuilding(islands).roots;
    require(roots.size() >= 2 && std::ranges::all_of(roots,
                                                     [](const auto& root) {
                                                         return root.id == u"bank" &&
                                                                std::abs(root.position.y - 6.272) < .01;
                                                     }),
            "The dug room does not stand on the rock under its floor slab");

    // The same room on the same ground reuses the cut and the site.
    const auto cutBank = dug.solids.at(u"bank");
    stats = islands.update(sunk, remote);
    require(stats.changedSites.empty() && islands.ground().solids.at(u"bank") == cutBank,
            "Unchanged rooms dug the ground again");

    // A room entirely inside the rock leaves a cavity under a roof of rock and is still carried.
    islands.update(roomAt(4, 8), ground);
    const auto& cave = *islands.ground().solids.at(u"bank");
    require(built(islands) && decided(islands, "room-excavation") && !cave.contains({0, 6}) &&
                cave.contains({0, 3.5}),
            "A buried room did not leave a cavity in the rock");
    const auto& shell = roomBuilding(islands).shell;
    require(std::ranges::all_of(shell,
                                [](const auto& piece) {
                                    return piece.role != architecture::RoomRole::Back || piece.holes.empty();
                                }),
            "A room buried in rock opened a rear window into it");
}
void decks() {
    const auto ground = bank();
    LevelDocument document;
    document.authored.paths = {{u"deck", {{-3, -1}, {3, -1}}}};
    ConstructionIslands islands;
    islands.update(document);
    require(islands.assemblies().at(u"deck").world->built.empty(), "A deck without a mount was built");

    islands.update(document, ground);
    const auto& seated = islands.assemblies().at(u"deck");
    require(seated.world->built == std::vector<Id>{u"deck"}, "Walkable ground did not seat the deck");
    for (const auto& node : seated.world->graph.nodes) {
        require(node.anchorId.empty() || node.position.y == 3, "A bearing left the walkable top");
    }
    const auto first = seated.world;
    require(islands.update(document, ground).generated == 0 &&
                islands.assemblies().at(u"deck").world == first,
            "Unchanged ground rebuilt a structure");
    require(document.authored.anchors.empty(), "Derived seats leaked into the authored document");

    // A deck drawn inside the solid stays an authored draft with a reason.
    document.authored.paths.push_back({u"buried", {{20, 5}, {28, 5}}});
    document.authored.anchors.push_back({u"mount", {24, 10}});
    auto far = ground;
    far.solids[u"outcrop"] =
        std::make_shared<const SolidRegion>(solidRegion({{18, 4}, {30, 4}, {30, 9}, {18, 9}}));
    islands.update(document, far);
    const auto& world = *islands.assemblies().at(u"buried").world;
    const auto decision = std::ranges::find(world.decisions, Id{u"buried"}, &organic::Decision::pathId);
    require(decision != world.decisions.end() && decision->rejection == "ground-obstruction",
            "A deck inside solid ground was accepted");
    require(islands.assemblies().at(u"deck").world == first, "Remote ground rebuilt an unrelated deck");

    // The survey measures the same ground as natural boundaries.
    require(!SpatialSurvey::measure(document, islands).naturalFaces.empty(),
            "The spatial survey ignored solid ground");
}
// Columns find the ground themselves: on uneven rock with no walk lines, and on the first ground
// below the deck rather than on ground hidden under a ledge.
void unevenGround() {
    LevelDocument document;
    document.authored.paths = {{u"deck", {{-3, -1}, {3, -1}}}};
    ConstructionIslands islands;

    // Rolling rock whose top rises by decimetres under the broad foot of every column.
    Ring rolling;
    for (int i = -40; i <= 40; ++i) {
        const double x = i * .25;
        rolling.push_back({x, 3. - .3 * std::sin(std::numbers::pi * x / 2)});
    }
    rolling.push_back({10, 9});
    rolling.push_back({-10, 9});
    GroundSurvey rock;
    rock.solids[u"rolling"] = std::make_shared<const SolidRegion>(solidRegion(rolling));
    islands.update(document, rock);
    require(islands.assemblies().at(u"deck").world->built == std::vector<Id>{u"deck"},
            "Uneven ground without walk lines did not carry the deck");

    // A ledge between the deck and the ground: the columns stand on the ledge.
    GroundSurvey ledge;
    ledge.solids[u"ground"] =
        std::make_shared<const SolidRegion>(solidRegion({{-10, 10}, {10, 10}, {10, 14}, {-10, 14}}));
    ledge.solids[u"ledge"] =
        std::make_shared<const SolidRegion>(solidRegion({{-6, 3}, {6, 3}, {6, 4}, {-6, 4}}));
    islands.update(document, ledge);
    const auto& above = *islands.assemblies().at(u"deck").world;
    require(above.built == std::vector<Id>{u"deck"}, "A ledge did not carry the deck above it");
    for (const auto& node : above.graph.nodes) {
        require(node.anchorId.empty() || node.position.y == 3, "A column passed through the ledge");
    }

    // A deck below the ledge stands on the ground beneath it.
    document.authored.paths = {{u"deck", {{-3, 6}, {3, 6}}}};
    islands.update(document, ledge);
    const auto& below = *islands.assemblies().at(u"deck").world;
    require(below.built == std::vector<Id>{u"deck"}, "The ground under a ledge did not carry the deck");
    for (const auto& node : below.graph.nodes) {
        require(node.anchorId.empty() || node.position.y == 10, "A column did not reach the ground");
    }
}
} // namespace

// Exterior doors of the one room in the islands' plans, by side.
std::vector<std::string> doors(const ConstructionIslands& islands) {
    std::vector<std::string> sides;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& opening : building.openings) {
                if (opening.peer == u"exterior" && !opening.window) {
                    sides.push_back(opening.boundary);
                }
            }
        }
    }
    std::ranges::sort(sides);
    return sides;
}
// Every room gets a way in: a door wherever level ground meets a side, else one door where the
// step down outside is least. A room the designer closed on both sides says why it has none.
void entrances() {
    ConstructionIslands islands;
    islands.update(roomAt(-3, 3), bank());
    require(doors(islands) == std::vector<std::string>{"left", "right"},
            "A room on level ground did not open on both sides");
    // Each door is fitted: a drive housing and a threshold across the wall, which are only seen, and
    // two sliding leaves that close the doorway between them and slide wholly out of it.
    const auto& building = roomBuilding(islands);
    for (const std::string side : {"left", "right"}) {
        for (const auto* part : {"-door-head", "-door-sill"}) {
            require(std::ranges::count_if(building.shell,
                                          [&](const auto& piece) {
                                              return piece.boundary == side + part &&
                                                     !piece.properties.physical;
                                          }) == 1,
                    "A door is missing its housing or threshold");
        }
        const auto door = std::ranges::find(building.doors, side, &architecture::SlidingDoor::boundary);
        require(door != building.doors.end() && door->leaves.size() == 2, "A door has no pair of leaves");
        const auto& aperture = door->aperture;
        auto extent = [](const Ring& ring) {
            const auto [left, right] = std::ranges::minmax(ring | std::views::transform(&WorldPoint::x));
            const auto [top, bottom] = std::ranges::minmax(ring | std::views::transform(&WorldPoint::y));
            return Bounds{left, right, top, bottom};
        };
        const auto upper = extent(door->leaves[0].outline), lower = extent(door->leaves[1].outline);
        require(std::abs(upper.top - aperture.top) < 1e-9 &&
                    std::abs(lower.bottom - aperture.bottom) < 1e-9 && upper.bottom > lower.top,
                "Closed leaves do not meet in an overlapping seam across the doorway");
        require(upper.bottom + door->leaves[0].travel.y <= aperture.top + 1e-9 &&
                    lower.top + door->leaves[1].travel.y >= aperture.bottom - 1e-9,
                "An open leaf still shows in the doorway");
        require(upper.left > aperture.left && upper.right < aperture.right &&
                    aperture.bottom > building.bounds.top,
                "A leaf is not inside its frame");
    }

    // A pillar just wider than the room, rising three metres above the surrounding ground.
    GroundSurvey pillar;
    pillar.solids[u"pillar"] = std::make_shared<const SolidRegion>(
        solidRegion({{-20, 6}, {-4.5, 6}, {-4.5, 3}, {4.5, 3}, {4.5, 6}, {20, 6}, {20, 9}, {-20, 9}}));
    pillar.walks = {{u"low-west", {{-20, 6}, {-4.5, 6}}},
                    {u"pillar-top", {{-4.5, 3}, {4.5, 3}}},
                    {u"low-east", {{4.5, 6}, {20, 6}}}};
    islands.update(roomAt(-3, 3), pillar);
    require(built(islands) && doors(islands).size() == 1, "A room above lower ground did not get one door");

    auto closed = roomAt(-3, 3);
    closed.regions.front().envelope->boundaries["left"].opening = "closed";
    closed.regions.front().envelope->boundaries["right"].opening = "closed";
    islands.update(closed, bank());
    require(built(islands) && doors(islands).empty() && decided(islands, "room-no-entrance"),
            "A room closed on both sides did not explain its missing entrance");
}
// Every line a runner can stand on: the dug ground, and the walks of rooms, landings and tunnels.
std::vector<Ring> walkLines(const ConstructionIslands& islands) {
    std::vector<Ring> lines;
    for (const auto& walk : islands.ground().walks) {
        lines.push_back(walk.points);
    }
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& piece : building.shell) {
                if (piece.properties.traversable && piece.walk.size() > 1) {
                    lines.push_back(piece.walk);
                }
            }
        }
    }
    return lines;
}
// Whether a runner starting at (from, y) reaches `to` on foot: at every 2 cm there is a line to
// stand on, and none of them meets the next one with a step of more than 5 cm.
bool walkable(const ConstructionIslands& islands, double from, double y, double to) {
    const auto lines = walkLines(islands);
    const double direction = to > from ? 1. : -1.;
    for (double x = from; direction * (to - x) >= 0.; x += direction * .02) {
        std::optional<double> next;
        for (const auto& line : lines) {
            const auto height = sampleSurface(line, x);
            if (height && std::abs(*height - y) <= .05 &&
                (!next || std::abs(*height - y) < std::abs(*next - y))) {
                next = height;
            }
        }
        if (!next) {
            std::fprintf(stderr, "no footing at x %.2f near y %.2f\n", x, y);
            return false;
        }
        y = *next;
    }
    return true;
}
LevelDocument roomsAt(std::initializer_list<std::pair<const char16_t*, Bounds>> rooms) {
    LevelDocument document;
    for (const auto& [id, bounds] : rooms) {
        architecture::Region room{id, bounds, "room", "auto", {}, true, false, {}};
        room.envelope.emplace();
        document.regions.push_back(std::move(room));
    }
    return document;
}
bool decidedFor(const ConstructionIslands& islands, const Id& owner, std::string_view reason) {
    return std::ranges::any_of(islands.architectureSites(), [&](const auto& site) {
        return std::ranges::any_of(site.second.plan->decisions, [&](const auto& decision) {
            return decision.owner == owner && decision.reason == reason;
        });
    });
}
bool builtFor(const ConstructionIslands& islands, const Id& owner) {
    return std::ranges::any_of(islands.architectureSites(), [&](const auto& site) {
        return std::ranges::any_of(site.second.plan->buildings,
                                   [&](const auto& building) { return building.owner == owner; });
    });
}
// Rooms deep in the rock are reached through tunnels: rooms facing each other are joined, and the
// group gets one way out to the air.
void tunnels() {
    ConstructionIslands islands;
    // Closed in on every side: an end of the bank, six metres away, is the nearest air.
    islands.update(roomAt(4, 8), bank());
    const Id west = compositeId({u"tunnel", u"room", u"left"}),
             east = compositeId({u"tunnel", u"room", u"right"});
    require(builtFor(islands, u"room") && builtFor(islands, west) != builtFor(islands, east) &&
                !decided(islands, "room-no-entrance"),
            "A room closed in by rock was not given one tunnel out");
    require(!islands.ground().solids.at(u"bank")->contains({builtFor(islands, west) ? -8. : 8., 7}),
            "The tunnel out was not dug through the rock");

    // Two rooms in the same rock are joined, and the pair gets one way out.
    auto pair = roomsAt({{u"east", {2, 7, 4, 8}}, {u"west", {-8, -3, 4, 8}}});
    islands.update(pair, bank());
    const Id joint = compositeId({u"tunnel", u"east", u"west"});
    require(builtFor(islands, joint) && builtFor(islands, u"east") && builtFor(islands, u"west"),
            "Two rooms in the same rock were not joined");
    require(!decidedFor(islands, u"east", "room-no-entrance") &&
                !decidedFor(islands, u"west", "room-no-entrance"),
            "Two joined rooms in the rock have no way out");
    require(pair.regions.size() == 2, "Tunnels leaked into the authored document");

    // A closed side is never tunnelled through.
    auto sealed = roomAt(4, 8);
    sealed.regions.front().envelope->boundaries["left"].opening = "closed";
    sealed.regions.front().envelope->boundaries["right"].opening = "closed";
    islands.update(sealed, bank());
    require(!builtFor(islands, west) && !builtFor(islands, east) && decided(islands, "room-no-entrance"),
            "A tunnel was dug through a side the designer closed");
}
// A runner crosses every door and tunnel on foot: no gap at a threshold, no pit at a tunnel's
// mouth, no step anywhere.
void smoothPassages() {
    ConstructionIslands islands;
    // A room sunk 20 cm into a bank: both landings slope from its floor up to the ground outside.
    islands.update(roomAt(-.5, 3.2), bank());
    require(doors(islands) == std::vector<std::string>{"left", "right"}, "A sunken room lost a door");
    require(walkable(islands, -8., 3., 8.), "A runner cannot cross a sunken room from side to side");
    for (const std::string side : {"left", "right"}) {
        const auto& shell = roomBuilding(islands).shell;
        const auto landing = std::ranges::find_if(
            shell, [&](const auto& piece) { return piece.boundary == side + "-landing"; });
        require(landing != shell.end() && landing->properties.physical && landing->properties.traversable &&
                    std::abs(std::ranges::min(landing->walk, {}, &WorldPoint::y).y - 3.) < 1e-6,
                "A door's landing does not slope up to the ground outside");
    }
    // Two rooms side by side, one a metre lower: a ramp runs from the door down into the lower one.
    GroundSurvey terrace;
    terrace.solids[u"terrace"] = std::make_shared<const SolidRegion>(
        solidRegion({{-10, 3}, {0, 3}, {0, 4}, {10, 4}, {10, 9}, {-10, 9}}));
    terrace.walks.push_back({u"upper", {{-10, 3}, {0, 3}}});
    terrace.walks.push_back({u"lower", {{0, 4}, {10, 4}}});
    islands.update(roomsAt({{u"high", {-6, 0, 0, 3}}, {u"low", {0, 6, 0, 4}}}), terrace);
    require(walkable(islands, -3., 3., 3.), "A runner cannot walk from a room down into its lower neighbour");
    // A room deep in a wide bank climbs out through a tunnel that comes up onto the bank's top.
    GroundSurvey wide;
    wide.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-30, 3}, {30, 3}, {30, 9}, {-30, 9}}));
    wide.walks.push_back({u"bank-top", {{-30, 3}, {30, 3}}});
    islands.update(roomAt(4, 8), wide);
    const Id west = compositeId({u"tunnel", u"room", u"left"});
    require(builtFor(islands, west), "A room deep in rock was not given a tunnel up to the surface");
    require(walkable(islands, 0., 8., -24.), "A runner cannot climb out of the rock through the tunnel");
}
std::vector<architecture::RoomTop> topsOf(const architecture::Building& building, std::string_view boundary) {
    std::vector<architecture::RoomTop> tops;
    for (const auto& piece : building.shell) {
        if (piece.boundary == boundary) {
            tops.insert(tops.end(), piece.tops.begin(), piece.tops.end());
        }
    }
    return tops;
}
// A room reaches back from the gameplay plane, the way the terrain does: a hall more than a narrow
// room. The faces running back from its upper edges are floor inside it and roof in the open, are
// absent under rock, and are only as deep as a doorway where they carry the way through one.
void depthFaces() {
    ConstructionIslands islands;
    islands.update(roomAt(-.5, 3.2), bank()); // sunk a little into the bank, with a landing at each door
    const auto& sunk = roomBuilding(islands);
    require(sunk.wallDepth > 2.5 && sunk.wallDepth <= 4., "An eight metre hall is not deep enough");
    const auto floor = topsOf(sunk, "floor");
    require(!floor.empty() &&
                std::ranges::all_of(
                    floor, [&](const auto& top) { return top.inside && top.depthM <= sunk.wallDepth; }),
            "The floor of a room has no face running back inside it");
    require(std::ranges::any_of(floor, [&](const auto& top) { return top.depthM == sunk.wallDepth; }),
            "The floor does not reach the room's rear wall");
    const auto roof = topsOf(sunk, "roof");
    require(!roof.empty() && std::ranges::none_of(roof, &architecture::RoomTop::inside),
            "The roof of a room in the open has no face running back above it");
    require(sunk.doors.size() == 2, "The sunken room lost a door");
    for (const auto& door : sunk.doors) {
        const auto landing =
            std::ranges::find(sunk.shell, door.boundary + "-landing", &architecture::RoomPiece::boundary);
        require(door.depthM > 1. && door.depthM < sunk.wallDepth && landing != sunk.shell.end() &&
                    !landing->tops.empty() &&
                    std::ranges::all_of(
                        landing->tops, [&](const auto& top) { return top.depthM == door.depthM; }),
                "A landing is not as deep as the doorway it leads through");
    }

    const double hall = sunk.wallDepth;   // the plan is replaced by the next update
    islands.update(roomAt(4, 8), bank()); // deep in the rock
    const auto& buried = roomBuilding(islands);
    require(topsOf(buried, "roof").empty(), "A roof under rock shows a face running back");
    require(!topsOf(buried, "floor").empty(), "A buried room lost the face of its floor");

    auto narrow = roomsAt({{u"room", {-1.5, 1.5, -3, 3}}});
    islands.update(narrow, bank());
    require(roomBuilding(islands).wallDepth < hall, "A narrow room is as deep as a hall");
}
// A room raised a little above the ground keeps its whole floor: the ground under it is no step a
// runner could take, so it does not replace the slab.
void raisedFloor() {
    ConstructionIslands islands;
    islands.update(roomAt(-5, 1.2), bank());
    std::vector<std::pair<double, double>> spans;
    for (const auto& piece : roomBuilding(islands).shell) {
        if (piece.boundary == "floor") {
            const auto [low, high] = std::ranges::minmax(piece.outline, {}, &WorldPoint::x);
            spans.emplace_back(low.x, high.x);
        }
    }
    std::ranges::sort(spans);
    double reach = -4.;
    for (const auto& [low, high] : spans) {
        if (low <= reach + .01) {
            reach = std::max(reach, high);
        }
    }
    require(reach >= 4., "The ground under a raised room cut a hole in its floor");
}
// A room raised over the ground stands on props that branch like deck columns: a column inside each
// corner, its arms spreading in under the floor and out under the wall, its foot on the ground.
// Close over the ground, a narrow pedestal under the wall carries the room instead.
void props() {
    ConstructionIslands islands;
    for (const auto& [top, bottom] : {std::pair{-5., 1.2}, std::pair{-4.2, 2.4}}) {
        islands.update(roomAt(top, bottom), bank());
        const bool pedestal = bottom > 2.;
        int count = 0;
        for (const auto& piece : roomBuilding(islands).shell) {
            if (!piece.boundary.ends_with("-bearing")) {
                continue;
            }
            ++count;
            const double inward = piece.boundary == "left-bearing" ? 1. : -1., corner = -4. * inward;
            const auto [left, right] = std::ranges::minmax(piece.outline, {}, &WorldPoint::x);
            const auto [high, low] = std::ranges::minmax(piece.outline, {}, &WorldPoint::y);
            const double outer = inward > 0 ? left.x : right.x, inner = inward > 0 ? right.x : left.x;
            require(high.y < bottom + .2 && low.y > 2.99 && low.y < 3.1,
                    "A prop does not reach from inside the slab to the ground");
            if (pedestal) {
                require(right.x - left.x < 1.2 && (outer - corner) * inward < -.3,
                        "A room close over the ground does not stand on a pedestal under its wall");
            } else {
                require((outer - corner) * inward < -.3 && (inner - corner) * inward > 2.,
                        "A prop does not branch in under the floor and out under the wall");
                // Its trunk forks into limbs: a little under the slab they are separate branches.
                std::vector<double> crossings;
                auto cross = [&](const Ring& ring) {
                    for (size_t i = 0; i < ring.size(); ++i) {
                        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
                        const double y = high.y + .55;
                        if ((a.y < y) != (b.y < y)) {
                            crossings.push_back(a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y));
                        }
                    }
                };
                cross(piece.outline);
                for (const auto& hole : piece.holes) {
                    cross(hole);
                }
                require(crossings.size() >= 6, "A prop's trunk does not fork into at least three limbs");
            }
        }
        require(count == 2, "A raised room does not stand on a prop at each side");
    }
}
// A free-standing room is cast like a pod: its walls bow out, its roof rises to a crown and the
// underside of its floor bellies, while everything a character meets inside stays where it was.
void swelling() {
    ConstructionIslands cast, plain;
    auto document = roomAt(-5, 1.2);
    cast.update(document, bank());
    document.regions.front().envelope->organicContours = false;
    plain.update(document, bank());
    auto extent = [](const architecture::Building& building, std::string_view boundary) {
        Bounds box{INFINITY, -INFINITY, INFINITY, -INFINITY};
        for (const auto& piece : building.shell) {
            if (piece.boundary == boundary) {
                for (const auto p : piece.outline) {
                    box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                           std::max(box.bottom, p.y)};
                }
            }
        }
        return box;
    };
    const auto& a = roomBuilding(plain);
    const auto& b = roomBuilding(cast);
    require(extent(b, "left").left < extent(a, "left").left - .1 &&
                extent(b, "right").right > extent(a, "right").right + .1,
            "The walls of a free-standing room do not bow out");
    require(extent(b, "roof").top < extent(a, "roof").top - .15, "Its roof does not rise to a crown");
    require(extent(b, "floor").bottom > extent(a, "floor").bottom + .05, "Its floor does not belly");
    const double middle = (-5 + 1.2) / 2;
    auto wallAt = [&](WorldPoint p) {
        return std::ranges::any_of(b.shell, [&](const auto& piece) {
            return (piece.boundary == "left" || piece.boundary == "right") && insidePolygon(p, piece.outline);
        });
    };
    require(wallAt({-4.02, middle}) && !wallAt({-3.98, middle}) && wallAt({4.02, middle}) &&
                !wallAt({3.98, middle}),
            "The inner faces of its walls moved");
    for (const auto& piece : b.shell) {
        if (piece.boundary == "floor") {
            require(std::ranges::none_of(piece.outline, [](auto p) { return p.y < 1.2 - 1e-9; }),
                    "Its floor rose above the walking line");
        }
    }
}
int main() {
    try {
        depthFaces();
        swelling();
        raisedFloor();
        props();
        rooms();
        entrances();
        tunnels();
        smoothPassages();
        decks();
        unevenGround();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
