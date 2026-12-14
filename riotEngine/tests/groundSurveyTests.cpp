/// @file
/// @brief Solid ground as neutral generation input: a hand-built GroundSurvey refuses, carries and
/// invalidates rooms and decks without any terrain generator.
#include "riot/level/constructionIslands.hpp"
#include "riot/level/spatialSurvey.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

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

    // A room drawn into the solid is refused and explains why.
    islands.update(roomAt(1, 6), ground);
    require(!built(islands) && decided(islands, "room-rock-conflict"),
            "A room overlapping solid ground was accepted");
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
} // namespace

int main() {
    try {
        rooms();
        decks();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
