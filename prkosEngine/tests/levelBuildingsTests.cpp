// The level document keeps the rooms of cast buildings, their style and the designer's openings
// (buildingsV1).
#include "prkos/level/levelDocument.hpp"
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
} // namespace

int main() {
    const std::string head = R"({"version": 3, "units": "m", "paths": [], "foundationY": 0,
        "generation": {"seed": 5, "structure": "4.2", "space": "3.2", "assets": "slikarski-c-1",
                       "architecture": "industrija-1.3"},
        "nextObjectId": 4,)";
    const auto doc = prkos::LevelDocument::parse(head + R"("buildingsV1": {
        "rooms": [{"id": "room-1", "left": 0, "right": 8, "top": -4, "bottom": 0},
                  {"id": "room-2", "left": 8, "right": 12, "top": -3, "bottom": 0}],
        "style": {"wallM": 0.6, "jointPinch": 0.8, "seed": 7, "partitionM": 0.3, "autoHatches": true,
                  "autoEntrances": false},
        "openings": [{"kind": "passage", "room": "room-1", "other": "room-2", "at": 0.5, "size": 1.8},
                     {"kind": "entrance", "room": "room-1", "wall": "roof"},
                     {"kind": "entrance", "room": "room-2", "wall": "right", "closed": true}]}})");
    expect(doc.buildingRooms.size() == 2 && doc.buildingRooms[1].id == u"room-2" &&
               doc.buildingRooms[1].bounds == prkos::Bounds{8, 12, -3, 0},
           "building rooms are read");
    const prkos::buildings::Style defaults;
    expect(doc.buildingStyle.wallM == .6 && doc.buildingStyle.jointPinch == .8 &&
               doc.buildingStyle.seed == 7 && doc.buildingStyle.coveM == defaults.coveM &&
               doc.buildingStyle.cellDefinition == defaults.cellDefinition &&
               doc.buildingStyle.partitionM == .3 && doc.buildingStyle.autoHatches &&
               !doc.buildingStyle.autoEntrances && doc.buildingStyle.autoPassages,
           "a style keeps its defaults where the file says nothing");
    using prkos::buildings::OpeningKind;
    using prkos::buildings::Wall;
    const auto& openings = doc.buildingOpenings;
    expect(openings.size() == 3 && openings[0].kind == OpeningKind::Passage &&
               openings[0].other == u"room-2" && openings[0].at == .5 && openings[0].size == 1.8 &&
               !openings[0].closed && openings[1].wall == Wall::Roof && !openings[1].at &&
               openings[2].closed && openings[2].wall == Wall::Right,
           "the designer's openings are read");
    const auto again = prkos::LevelDocument::parse(doc.serialize());
    expect(again.buildingRooms == doc.buildingRooms && again.buildingStyle == doc.buildingStyle &&
               again.buildingOpenings == doc.buildingOpenings,
           "building rooms, style and openings survive saving");
    expect(doc.contentBounds() == prkos::Bounds{0, 12, -4, 0}, "building rooms count in the level's content");

    auto edited = doc;
    const auto id = edited.allocateId("room");
    expect(id != u"room-1" && id != u"room-2", "a new identifier never repeats a building room's");
    edited.buildingRooms.clear();
    edited.buildingStyle = {};
    edited.buildingOpenings.clear();
    expect(edited.serialize().find("buildingsV1") == std::string::npos, "no buildings, no record");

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
    if (failures == 0) {
        std::puts("level buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
