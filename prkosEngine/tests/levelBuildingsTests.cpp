// The level document keeps the rooms, tunnels and platforms of cast buildings, their style, their material
// and the designer's openings (buildingsV1), and the regions set aside. Cast on the level's terrain, a room
// opens onto whatever the terrain lets characters walk on.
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
    expect(prkos::buildingGround(doc, terrain.get()) == terrain->ground.walks &&
               prkos::buildingGround(doc, nullptr).empty(),
           "buildings meet the ground the terrain was generated with, not the lines it was drawn with");
    expect(entrances(doc, terrain, 45, 10) == 2, "a room on the flat ground opens on both sides");
    expect(entrances(doc, terrain, 45, 10.5) == 2 && entrances(doc, terrain, 45, 9.5) == 2,
           "and so does one set a step into it or over it");
    expect(entrances(doc, terrain, 12, 6) == 2, "a room on the hill opens on both sides");
    expect(entrances(doc, terrain, 45, 5) == 0, "one high over the ground does not open");
    expect(entrances(doc, terrain, 12, 9) == 0, "nor one inside the rock");
}
} // namespace

int main() {
    roomsOnTerrain();
    const std::string head = R"({"version": 3, "units": "m", "paths": [], "foundationY": 0,
        "generation": {"seed": 5, "structure": "4.2", "space": "3.2", "assets": "slikarski-c-1",
                       "architecture": "industrija-1.3"},
        "nextObjectId": 4,)";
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
               doc.buildingRooms[0].windows[0].radiusM == .4 && doc.buildingRooms[1].windows.empty(),
           "a room keeps its windows");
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
    // Rooms of the earlier generator set aside: in the level's content and in its file, to the letter (an
    // edited one loses its old `riseM` when it is saved), but not among what rooms are made from.
    const std::string area = R"("environment": {"areas": [{"id": "room-7", "purpose": "hall", "note": "kept",
        "bounds": {"left": 30, "right": 40, "top": -6, "bottom": 0},
        "roomEnvelopeV1": {"boundaries": {"roof": {"riseM": 0.5}}}}]})";
    const auto shown = prkos::LevelDocument::parse(head + area + "}");
    auto aside = shown;
    aside.setRegionsAside();
    expect(shown.regions.size() == 1 && aside.regions.empty() && aside.regionsAside == shown.regions,
           "regions are set aside");
    expect(aside.contentBounds() == shown.contentBounds(), "regions set aside count in the content");
    expect(shown.serialize().find("riseM") == std::string::npos &&
               aside.serialize().find("\"riseM\": 0.5") != std::string::npos &&
               aside.serialize().find("\"note\": \"kept\"") != std::string::npos,
           "a region set aside is saved as it was read");
    expect(prkos::LevelDocument::parse(aside.serialize()).regions == shown.regions,
           "and is a region again when the file is read");
    if (failures == 0) {
        std::puts("level buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
