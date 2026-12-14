/// @file
/// @brief Solid ground as neutral generation input: a hand-built GroundSurvey carries, digs in and
/// invalidates rooms and decks without any terrain generator.
#include "riot/level/constructionIslands.hpp"
#include "riot/level/spatialSurvey.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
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
    require(std::ranges::any_of(islands.architectureSites().begin()->second.plan->buildings.front().shell,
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
                bank.contains({0, 6.5}) && bank.contains({-5, 5}),
            "The cut does not match the room with its walls and floor slab");
    require(dug.solids.at(u"remote") == remote.solids.at(u"remote"), "Digging replaced an untouched solid");
    require(dug.walks.size() == 2 && dug.walks[0].points.back().x < -4.4 &&
                dug.walks[1].points.front().x > 4.4,
            "The walk line was not cut at the sides of the room");
    const auto& site = islands.architectureSites().begin()->second;
    const auto& roots = site.plan->buildings.front().roots;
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

    // A room entirely inside the rock leaves a cavity and is still carried by its floor.
    islands.update(roomAt(4, 8), ground);
    require(built(islands) && decided(islands, "room-excavation") &&
                islands.ground().solids.at(u"bank")->holes.size() == 1,
            "A buried room did not leave a cavity in the rock");
    const auto& shell = islands.architectureSites().begin()->second.plan->buildings.front().shell;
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
int main() {
    try {
        rooms();
        entrances();
        decks();
        unevenGround();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
