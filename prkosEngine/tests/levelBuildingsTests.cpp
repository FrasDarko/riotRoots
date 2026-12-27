// The level document keeps the rooms, tunnels and platforms of cast buildings, their style, their material
// and the designer's openings (buildingsV1), and what a later version may hold beside them. Cast on the
// level's terrain, a room opens onto whatever the terrain lets characters walk on.
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
int failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}
bool rejected(const std::string& json) {
    try {
        prkos::LevelDocument::parse(json);
        return false;
    } catch (const std::invalid_argument&) {
        return true;
    }
}
// How many entrances from outside a room with its floor at `floor` gets, standing alone on the terrain.
size_t entrances(prkos::LevelDocument doc, const std::shared_ptr<const prkos::LevelTerrain>& terrain,
                 double middle, double floor) {
    doc.buildingRooms = {{u"room-1", {middle - 3, middle + 3, floor - 4, floor}}};
    const auto built = prkos::castBuildings(doc, terrain);
    return size_t(std::ranges::count_if(built.at(0).openings, [](const prkos::buildings::Cut& c) {
        return c.proposed && !c.opening.closed && c.opening.kind == prkos::buildings::OpeningKind::Entrance;
    }));
}
// A hill of one line on flat ground, solid throughout. The ground beside it has no line of its own.
void roomsOnTerrain() {
    prkos::LevelDocument doc;
    doc.terrain.emplace();
    doc.terrain->seed = 37;
    doc.terrain->groundY = 10;
    doc.terrain->curves = {{u"hill", {{2, 6}, {22, 6}}}};
    for (const auto* open : {"arches", "legs", "holeDensity"}) {
        doc.terrain->setParameter(open, 0);
    }
    const auto terrain = prkos::generateTerrain(*doc.terrain, prkos::TerrainDetail::Full, nullptr,
                                                doc.perspective, prkos::Bounds{-30, 60, -10, 10});
    expect(prkos::buildingGround(terrain.get()) == terrain->ground.walks &&
               prkos::buildingGround(nullptr).empty(),
           "buildings meet the ground the terrain was generated with, not the lines it was drawn with");
    expect(entrances(doc, terrain, 45, 10) == 2, "a room on the flat ground opens on both sides");
    expect(entrances(doc, terrain, 45, 10.5) == 2 && entrances(doc, terrain, 45, 9.5) == 2,
           "and so does one set a step into it or over it");
    expect(entrances(doc, terrain, 12, 6) == 2, "a room on the hill opens on both sides");
    expect(entrances(doc, terrain, 45, 5) == 0, "one high over the ground does not open");
    expect(entrances(doc, terrain, 12, 9) == 0, "nor one inside the rock");
}
} // namespace

// Windows by kind: only what differs from the kind's own sizes is written, and what no window has is refused.
void windowsSaved(const std::string& head) {
    using namespace prkos::buildings;
    prkos::LevelDocument doc = prkos::LevelDocument::parse(head + R"("buildingsV1": {"rooms": []}})");
    Room hall{u"hall", {0, 30, -8, 0}};
    for (const auto kind : {WindowKind::Plain, WindowKind::Mosaic, WindowKind::Honeycomb,
                            WindowKind::BranchNetwork, WindowKind::LongSpan, WindowKind::Clerestory}) {
        hall.windows.push_back(windowOf(kind, {1, 29, -7, -1}));
    }
    hall.windows.push_back(windowOf(WindowKind::Honeycomb, {1, 29, -7, -1}, true));
    auto& mosaic = hall.windows[1];
    mosaic.cells = 24;
    mosaic.variety = .5;
    mosaic.organic = 1.5;
    mosaic.gapM = .25;
    mosaic.frameM = .12;
    mosaic.seed = 4000000000;
    hall.windows[2].ribM = .3;
    hall.windows[3].radiusM = .6;
    doc.buildingRooms = {hall};
    Tunnel tunnel{u"bore", {{{30, 0}}, {{40, 0}}}};
    tunnel.windows = {windowOf(WindowKind::Vent, {32, 38, -2, 0})};
    doc.buildingTunnels = {tunnel};
    Platform deck{u"deck", {{0, -4}, {12, -4}}};
    deck.supports = SupportMode::Indoors;
    doc.buildingPlatforms = {deck};
    const auto text = doc.serialize();
    const auto again = prkos::LevelDocument::parse(text);
    expect(again.buildingRooms == doc.buildingRooms && again.buildingTunnels == doc.buildingTunnels &&
               again.buildingPlatforms == doc.buildingPlatforms,
           "windows of every kind, a tunnel's vents and indoor supports survive saving");
    size_t variety = 0;
    for (size_t at = text.find("\"variety\""); at != std::string::npos;
         at = text.find("\"variety\"", at + 1)) {
        ++variety;
    }
    expect(variety == 1 && text.find("frames") == std::string::npos,
           "only what differs from the kind's own sizes is written, and nothing of what is cast");
    const auto refused = [&](const std::string& window) {
        return rejected(head + R"("buildingsV1": {"rooms": [{"id": "a", "left": 0, "right": 9, "top": -5,
            "bottom": 0, "windows": [{"left": 1, "right": 8, "top": -4, "bottom": -1)" +
                        window + "}]}]}}");
    };
    expect(!refused(R"(, "kind": "mosaic", "cells": 12)"), "a mosaic is read");
    expect(!refused(R"(, "kind": "honeycomb", "roof": true)") && refused(R"(, "roof": "yes")"),
           "whether it is in the roof is true or false");
    expect(refused(R"(, "kind": "rose")") && refused(R"(, "kind": 2)") &&
               refused(R"(, "kind": "mosaic", "gapM": 3)") && refused(R"(, "kind": "mosaic", "cells": -1)") &&
               refused(R"(, "kind": "mosaic", "cells": 2.5)") && refused(R"(, "kind": "vent", "seed": -4)") &&
               refused(R"(, "ribM": "thin")"),
           "an unknown kind, or a value of another kind or outside its range, is refused");
}
// The rock behind the plane: a wall of rock that stands back from the front closes a window there, and what
// lies further back than it asks for does not.
void rockBehindWalls() {
    prkos::LevelDocument doc;
    doc.terrain.emplace();
    doc.terrain->seed = 37;
    doc.terrain->groundY = 10;
    doc.terrain->curves = {{u"hill", {{2, 2}, {30, 2}}}};
    for (const auto* open : {"arches", "legs", "holeDensity"}) {
        doc.terrain->setParameter(open, 0);
    }
    const auto terrain = prkos::generateTerrain(*doc.terrain, prkos::TerrainDetail::Full, nullptr,
                                                doc.perspective, prkos::Bounds{-30, 60, -10, 10});
    const auto around = prkos::rockAround(terrain);
    expect(around.rock && around.rockBehind && around.rock({5, 6}) == terrain->solid({5, 6}) &&
               !around.rock({45, 5}) && !around.rockBehind({45, 5}, 3, 5),
           "over the open ground there is no rock, in the plane or behind it");
    expect(!around.rockBehind({5, 6}, 1000, 1001), "nor a thousand metres back");
    const auto none = prkos::rockAround(nullptr);
    expect(!none.rock && !none.rockBehind, "no terrain, no rock");
    // Through castBuildings: the same room has windows over the ground and none inside the hill.
    const auto openings = [&](double left) {
        auto level = doc;
        level.buildingRooms = {{u"room", {left, left + 8, 5, 10}}};
        level.buildingRooms[0].windows = {
            prkos::buildings::windowOf(prkos::buildings::WindowKind::Mosaic, {left, left + 8, 5, 10})};
        return prkos::castBuildings(level, terrain).at(0).windows.at(0).frames.size();
    };
    expect(openings(45) > 3 && openings(12) == 0, "a level's rock closes the windows inside it");
}

int main() {
    roomsOnTerrain();
    rockBehindWalls();
    const std::string head = R"({"version": 3, "units": "m", "nextObjectId": 4,)";
    windowsSaved(head);
    const auto doc = prkos::LevelDocument::parse(head + R"("buildingsV1": {
        "rooms": [{"id": "room-1", "left": 0, "right": 8, "top": -4, "bottom": 0,
                   "windows": [{"left": 1, "right": 3, "top": -3, "bottom": -1, "radiusM": 0.4}]},
                  {"id": "room-2", "left": 8, "right": 12, "top": -3, "bottom": 0}],
        "style": {"wallM": 0.6, "jointPinch": 0.8, "seed": 7, "partitionM": 0.3, "autoHatches": true,
                  "autoEntrances": false, "rounded": false, "ribM": 0.4},
        "openings": [{"kind": "passage", "room": "room-1", "other": "room-2", "at": 0.5, "size": 1.8},
                     {"kind": "entrance", "room": "room-1", "wall": "roof"},
                     {"kind": "entrance", "room": "room-2", "wall": "right", "closed": true},
                     {"kind": "entrance", "room": "room-1", "other": "tunnel-3", "wall": "floor", "closed": true}],
        "tunnels": [{"id": "tunnel-3", "points": [{"x": 4, "y": 0}, {"x": 4, "y": 6, "widthM": 3},
                                                  {"x": 14, "y": 6}],
                     "line": "centre", "clearWidthM": 2, "autoConnect": false, "inherit": false,
                     "depthM": 5}],
        "platforms": [{"id": "deck-1", "points": [{"x": 12, "y": 0}, {"x": 20, "y": -1}],
                       "thicknessM": 0.5, "supports": "none"}]}})");
    expect(doc.buildingRooms.size() == 2 && doc.buildingRooms[1].id == u"room-2" &&
               doc.buildingRooms[1].bounds == prkos::Bounds{8, 12, -3, 0},
           "building rooms are read");
    expect(doc.buildingRooms[0].windows.size() == 1 &&
               doc.buildingRooms[0].windows[0].bounds == prkos::Bounds{1, 3, -3, -1} &&
               doc.buildingRooms[0].windows[0].kind == prkos::buildings::WindowKind::Plain &&
               doc.buildingRooms[0].windows[0].radiusM == .4 && doc.buildingRooms[1].windows.empty(),
           "a room keeps its windows; one without a kind is plain");
    const prkos::buildings::Style defaults;
    expect(doc.buildingStyle.wallM == .6 && doc.buildingStyle.jointPinch == .8 &&
               doc.buildingStyle.seed == 7 && doc.buildingStyle.coveM == defaults.coveM &&
               doc.buildingStyle.cellDefinition == defaults.cellDefinition &&
               doc.buildingStyle.partitionM == .3 && doc.buildingStyle.autoHatches &&
               !doc.buildingStyle.autoEntrances && doc.buildingStyle.autoPassages &&
               !doc.buildingStyle.rounded && doc.buildingStyle.ribM == .4 &&
               doc.buildingStyle.jambM == defaults.jambM,
           "a style keeps its defaults where the file says nothing");
    using prkos::buildings::OpeningKind;
    using prkos::buildings::Wall;
    const auto& openings = doc.buildingOpenings;
    expect(openings.size() == 4 && openings[3].other == u"tunnel-3" && openings[3].wall == Wall::Floor &&
               openings[0].kind == OpeningKind::Passage && openings[0].other == u"room-2" &&
               openings[0].at == .5 && openings[0].size == 1.8 && !openings[0].closed &&
               openings[1].wall == Wall::Roof && !openings[1].at && openings[2].closed &&
               openings[2].wall == Wall::Right,
           "the designer's openings are read");
    const prkos::buildings::Tunnel tunnelDefaults;
    expect(doc.buildingTunnels.size() == 1 && doc.buildingTunnels[0].points.size() == 3 &&
               doc.buildingTunnels[0].points[1].widthM == 3. && !doc.buildingTunnels[0].points[0].widthM &&
               doc.buildingTunnels[0].line == prkos::buildings::TunnelLine::Centre &&
               doc.buildingTunnels[0].clearWidthM == 2 && !doc.buildingTunnels[0].autoConnect &&
               !doc.buildingTunnels[0].inherit && doc.buildingTunnels[0].depthM == 5 &&
               doc.buildingTunnels[0].wallM == tunnelDefaults.wallM && doc.buildingTunnels[0].terrainMasking,
           "a tunnel keeps its points, its own widths and the settings the file gives");
    const prkos::buildings::Platform platformDefaults;
    expect(doc.buildingPlatforms.size() == 1 && doc.buildingPlatforms[0].id == u"deck-1" &&
               doc.buildingPlatforms[0].points == std::vector<prkos::WorldPoint>{{12, 0}, {20, -1}} &&
               doc.buildingPlatforms[0].thicknessM == .5 &&
               doc.buildingPlatforms[0].supports == prkos::buildings::SupportMode::None &&
               doc.buildingPlatforms[0].jointRadiusM == platformDefaults.jointRadiusM &&
               doc.buildingPlatforms[0].inherit,
           "a platform keeps its points and the settings the file gives");
    const auto again = prkos::LevelDocument::parse(doc.serialize());
    expect(again.buildingRooms == doc.buildingRooms && again.buildingStyle == doc.buildingStyle &&
               again.buildingOpenings == doc.buildingOpenings &&
               again.buildingTunnels == doc.buildingTunnels &&
               again.buildingPlatforms == doc.buildingPlatforms,
           "building rooms, tunnels, platforms, style and openings survive saving");
    expect(doc.contentBounds() == prkos::Bounds{0, 20, -4, 6},
           "building rooms, tunnels and platforms count in the level's content");

    auto edited = doc;
    const auto id = edited.allocateId("room");
    expect(id != u"room-1" && id != u"room-2", "a new identifier never repeats a building room's");
    expect(edited.allocateId("tunnel") != u"tunnel-3", "nor a tunnel's");
    expect(edited.allocateId("deck") != u"deck-1", "nor a platform's");
    edited.buildingRooms.clear();
    edited.buildingTunnels.clear();
    edited.buildingPlatforms.clear();
    edited.buildingStyle = {};
    edited.buildingOpenings.clear();
    expect(edited.serialize().find("buildingsV1") == std::string::npos, "no buildings, no record");

    // The material: by its palette's name, and only what differs from the default.
    expect(doc.buildingMaterial == prkos::buildings::Material{} &&
               doc.serialize().find("material") == std::string::npos,
           "a level that says nothing of the material has the default one, and does not write it");
    const auto coloured = prkos::LevelDocument::parse(head + R"("buildingsV1": {"rooms": [],
        "material": {"palette": "rose-petrol", "seed": 4000000000, "patchM": 3.5, "wear": 0, "cellM": 1.1,
                     "cellReliefM": 0.002, "crackleM": 0.1, "crackleStrength": 0.5, "crackleCoverage": 1}}})");
    prkos::buildings::Material petrol;
    petrol.palette = prkos::buildings::paletteIndex("rose-petrol").value();
    petrol.seed = 4000000000;
    petrol.patchM = 3.5;
    petrol.wear = 0;
    petrol.cellM = 1.1;
    petrol.cellReliefM = .002;
    petrol.crackleM = .1;
    petrol.crackleStrength = .5;
    petrol.crackleCoverage = 1;
    expect(coloured.buildingMaterial == petrol, "the material is read, the rest of it as by default");
    expect(prkos::LevelDocument::parse(coloured.serialize()).buildingMaterial == petrol &&
               coloured.serialize().find("\"relief\"") == std::string::npos,
           "and survives saving");
    expect(rejected(head + R"("buildingsV1": {"rooms": [], "material": {"palette": "mauve"}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": {"palette": 1}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": {"patchM": 20}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": {"wear": "much"}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": {"cellReliefM": 3}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": {"seed": -1}}})") &&
               rejected(head + R"("buildingsV1": {"rooms": [], "material": []}})"),
           "an unknown palette, a value outside its range or of another kind is refused");

    expect(rejected(head + R"("buildingsV1": {"rooms": [
        {"id": "a", "left": 0, "right": 4, "top": -3, "bottom": 0},
        {"id": "a", "left": 4, "right": 8, "top": -3, "bottom": 0}]}})"),
           "two building rooms may not share an identifier");
    expect(rejected(
               head +
               R"("buildingsV1": {"rooms": [{"id": "a", "left": 4, "right": 4, "top": -3, "bottom": 0}]}})"),
           "a building room needs a width");
    expect(rejected(head + R"("buildingsV1": {"rooms": [], "style": {"wallM": 9}}})"),
           "a style value outside its range is refused");
    expect(rejected(head + R"("buildingsV1": {"rooms": [], "openings": [
        {"kind": "entrance", "room": "a", "wall": "left"}, {"kind": "entrance", "room": "a", "wall": "left"}]}})"),
           "two openings may not take one place");
    expect(
        rejected(head + R"("buildingsV1": {"rooms": [], "openings": [{"kind": "passage", "room": "a"}]}})"),
        "a passage goes between two rooms");
    expect(rejected(head + R"("buildingsV1": {"rooms": [], "openings": [{"kind": "door", "room": "a"}]}})"),
           "an unknown kind of opening is refused");
    expect(rejected(head + R"("buildingsV1": {"rooms": [], "openings": [
        {"kind": "entrance", "room": "a", "wall": "floor"}]}})"),
           "only a tunnel goes through a floor slab");
    expect(
        rejected(head +
                 R"("buildingsV1": {"rooms": [], "tunnels": [{"id": "t", "points": [{"x": 0, "y": 0}]}]}})"),
        "a tunnel needs two points");
    expect(rejected(head +
                    R"("buildingsV1": {"rooms": [{"id": "t", "left": 0, "right": 4, "top": -3, "bottom": 0}],
        "tunnels": [{"id": "t", "points": [{"x": 0, "y": 0}, {"x": 4, "y": 0}]}]}})"),
           "a tunnel and a room may not share an identifier");
    expect(rejected(head +
                    R"("buildingsV1": {"rooms": [], "platforms": [{"id": "p", "points": [{"x": 0, "y": 0},
        {"x": 4, "y": 0}, {"x": 2, "y": -1}]}]}})"),
           "a platform's line may not turn back");
    expect(rejected(head +
                    R"("buildingsV1": {"rooms": [], "platforms": [{"id": "p", "points": [{"x": 0, "y": 0},
        {"x": 4, "y": 0}], "supports": "some"}]}})"),
           "a platform's supports are auto or none");
    expect(rejected(head +
                    R"("buildingsV1": {"rooms": [{"id": "a", "left": 0, "right": 4, "top": -3, "bottom": 0,
        "windows": [{"left": 1, "right": 1, "top": -2, "bottom": -1}]}]}})"),
           "a window needs a width");
    // What a later version may hold: kept to the letter on the objects that are kept, and named.
    const auto later = prkos::LevelDocument::parse(head + R"("ropes": [{"id": "room-5", "lengthM": 4}],
        "empty": {"list": [], "number": 0}, "buildingsV1": {"lifts": [{"id": "lift-1", "top": -4}],
        "style": {"wallM": 0.6, "finish": "rough"},
        "rooms": [{"id": "a", "left": 0, "right": 4, "top": -3, "bottom": 0, "use": {"kind": "store"}},
                  {"id": "b", "left": 4, "right": 8, "top": -3, "bottom": 0, "use": {"kind": "hall"}}]}})");
    expect(later.retainedFields() == std::vector<std::string>{"buildingsV1.lifts", "ropes"},
           "unknown fields that say something are named");
    auto withAir = later;
    withAir.atmosphere.density = .18;
    withAir.atmosphere.wind = {-1, .1};
    withAir.atmosphere.lamps.push_back({.id = withAir.allocateId("lamp"), .position = {2, -1}});
    withAir.atmosphere.lamps.push_back(
        {.id = withAir.allocateId("strip"), .position = {2, -2}, .stripLengthM = 1.8, .depthM = -.5});
    withAir.atmosphere.lamps.push_back(
        {.id = withAir.allocateId("spot"),
         .position = {3, -2},
         .depthM = 1.2,
         .cone = prkos::LampCone{.openingDeg = 40, .headingDeg = 120, .intoDepthDeg = 35, .hoodM = 1.2},
         .fogShare = .25});
    withAir.interiors = {.lighting = "default", .uses = {{u"b", prkos::interiors::Use::PowerPlant}}};
    expect(prkos::LevelDocument::parse(withAir.serialize()).interiors == withAir.interiors,
           "how the insides are furnished survives a save");
    expect(prkos::LevelDocument::parse(withAir.serialize()).atmosphere == withAir.atmosphere,
           "placed lights and atmosphere survive a save");
    expect(later.serialize().find("atmosphereV1") == std::string::npos &&
               later.serialize().find("interiorsV1") == std::string::npos,
           "clear levels need no atmosphere block, plain ones none for their insides");
    const auto refused = [](const prkos::LevelDocument& level) {
        try {
            level.validate();
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    auto shaded = withAir;
    shaded.atmosphere.lamps[1].cone.emplace();
    expect(refused(shaded), "a strip has no cone");
    auto elsewhere = withAir;
    elsewhere.interiors.lighting = "../plan";
    expect(refused(elsewhere), "a plan goes by its name, not by a path");
    // Named points, how many live in a tunnel, and how far forward its grass stands.
    withAir.places.push_back({u"hero-start", {4, -2.5}});
    withAir.buildingTunnels.push_back(
        {.id = u"way", .points = {{.at = {1, -1}}, {.at = {9, 3}}}, .inhabitants = 6});
    auto& verge = withAir.vegetation.patches.emplace_back();
    verge.id = "verge";
    verge.walk = "way";
    verge.right = 4;
    verge.front = .2;
    const auto lived = prkos::LevelDocument::parse(withAir.serialize());
    expect(lived.places == withAir.places && lived.buildingTunnels == withAir.buildingTunnels &&
               lived.vegetation.patches == withAir.vegetation.patches &&
               lived.retainedFields() == later.retainedFields(),
           "places, a tunnel's inhabitants and a bed's front survive a save");
    expect(later.serialize().find("places") == std::string::npos, "and are left out where there are none");
    withAir.atmosphere.lamps.front().id = u"a";
    expect(refused(withAir), "a lamp must not reuse a room id");
    auto changed = later;
    expect(changed.allocateId("room") == u"room-4" && changed.allocateId("room") == u"room-6",
           "an identifier of an unknown object is taken");
    std::swap(changed.buildingRooms[0], changed.buildingRooms[1]);
    changed.buildingRooms.pop_back();
    changed.buildingStyle.wallM = prkos::buildings::Style{}.wallM;
    const auto kept = changed.serialize();
    for (const auto* text :
         {R"("lengthM": 4)", R"("top": -4)", R"("number": 0)", R"("finish": "rough")", R"("kind": "hall")"}) {
        expect(kept.find(text) != std::string::npos, text); // unknown data is saved as it was read
    }
    expect(kept.find("\"store\"") == std::string::npos && kept.find("wallM") == std::string::npos,
           "but neither that of a deleted room nor a value set back to its default");
    expect(prkos::LevelDocument::parse(kept).serialize() == kept, "and again when it is read again");
    changed.buildingRooms.clear();
    expect(changed.serialize().find("lift-1") != std::string::npos, "also when no building is left");
    if (failures == 0) {
        std::puts("level buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
