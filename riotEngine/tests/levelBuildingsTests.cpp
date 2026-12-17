// The level document keeps the rooms of cast buildings and their style (buildingsV1).
#include "riot/level/levelDocument.hpp"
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
        riot::LevelDocument::parse(json);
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
    const auto doc = riot::LevelDocument::parse(head + R"("buildingsV1": {
        "rooms": [{"id": "room-1", "left": 0, "right": 8, "top": -4, "bottom": 0},
                  {"id": "room-2", "left": 8, "right": 12, "top": -3, "bottom": 0}],
        "style": {"wallM": 0.6, "jointPinch": 0.8, "seed": 7}}})");
    expect(doc.buildingRooms.size() == 2 && doc.buildingRooms[1].id == u"room-2" &&
               doc.buildingRooms[1].bounds == riot::Bounds{8, 12, -3, 0},
           "building rooms are read");
    const riot::buildings::Style defaults;
    expect(doc.buildingStyle.wallM == .6 && doc.buildingStyle.jointPinch == .8 &&
               doc.buildingStyle.seed == 7 && doc.buildingStyle.coveM == defaults.coveM &&
               doc.buildingStyle.cellDefinition == defaults.cellDefinition,
           "a style keeps its defaults where the file says nothing");
    const auto again = riot::LevelDocument::parse(doc.serialize());
    expect(again.buildingRooms == doc.buildingRooms && again.buildingStyle == doc.buildingStyle,
           "building rooms and style survive saving");
    expect(doc.contentBounds() == riot::Bounds{0, 12, -4, 0}, "building rooms count in the level's content");

    auto edited = doc;
    const auto id = edited.allocateId("room");
    expect(id != u"room-1" && id != u"room-2", "a new identifier never repeats a building room's");
    edited.buildingRooms.clear();
    edited.buildingStyle = {};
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
    if (failures == 0) {
        std::puts("level buildings: all checks passed");
    }
    return failures == 0 ? 0 : 1;
}
