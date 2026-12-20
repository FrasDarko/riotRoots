// Tests of the level document as Foundry edits it, without a window: what a file may hold, what saving keeps,
// the undo history over many edits, and the life of a document from opening to saving.
//
//     level_tests <file to write>
#include "editing/editSession.hpp"
#include <algorithm>
#include <cstdio>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
namespace {
using foundry::EditSession;
using prkos::LevelDocument;
using Json = nlohmann::json;
void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
template <class Operation> void rejected(Operation operation) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Invalid document or edit accepted");
}
void reconstructed(const LevelDocument& doc) {
    const auto bytes = doc.serialize();
    require(LevelDocument::parse(bytes).serialize() == bytes,
            "Serialized authored intent changed after reopening");
}
/// A level with a room, a tunnel into it and a platform beside them, and data of a program yet to come.
LevelDocument settlement() {
    LevelDocument doc;
    doc.buildingRooms.push_back({doc.allocateId("room"), {-4, 2, 1, 5}});
    doc.buildingTunnels.push_back({.id = doc.allocateId("tunnel"), .points = {{{12, 5}}, {{2, 5}}}});
    doc.buildingPlatforms.push_back({.id = doc.allocateId("platform"), .points = {{-14, 0}, {-8, 0}}});
    auto raw = Json::parse(doc.serialize());
    raw["futureExtension"] = {{"id", "room-9"}, {"value", 1}};
    raw["buildingsV1"]["rooms"][0]["futureField"] = "kept";
    return LevelDocument::parse(raw.dump());
}
/// @return The level's data this version does not know.
Json unknown(const LevelDocument& doc) {
    return Json::parse(doc.serialize()).at("futureExtension");
}
/// @return What a later version said of the first room, or nothing.
std::string futureField(const LevelDocument& doc) {
    return Json::parse(doc.serialize()).at("buildingsV1").at("rooms").at(0).value("futureField", "");
}
void documents() {
    LevelDocument empty;
    reconstructed(empty);
    auto raw = Json::parse(empty.serialize());
    auto invalid = [&](const char* key, Json value) {
        auto broken = raw;
        broken[key] = std::move(value);
        rejected([&] { LevelDocument::parse(broken.dump()); });
    };
    invalid("version", 4);
    invalid("version", 2);
    invalid("units", "px");
    rejected([] { LevelDocument::parse("{"); });
    rejected([] { LevelDocument::parse(R"({"version":3,"version":2})"); });

    auto doc = settlement();
    reconstructed(doc);
    require(unknown(doc) == Json{{"id", "room-9"}, {"value", 1}}, "Unknown data was lost");
    std::set<prkos::Id> taken{u"room-9"};
    for (int i = 0; i < 12; ++i) {
        require(taken.insert(doc.allocateId("room")).second, "The allocator reused an identifier");
    }
    doc.buildingRooms.front().bounds.top -= .5;
    const auto saved = Json::parse(doc.serialize());
    require(unknown(doc)["value"] == 1 && futureField(doc) == "kept" &&
                LevelDocument::parse(saved.dump()).buildingRooms == doc.buildingRooms,
            "An edit beside unknown data was not saved");
    auto duplicate = saved;
    auto& rooms = duplicate["buildingsV1"]["rooms"];
    rooms.push_back(rooms[0]);
    rejected([&] { LevelDocument::parse(duplicate.dump()); });
}
// A level saved with the retired rock generator opens, edits and saves without losing its records; its
// walks become the curves of a terrain.
void retiredGeology() {
    auto raw = Json::parse(LevelDocument{}.serialize());
    raw["generation"]["seed"] = 37;
    raw["generation"]["bedrockY"] = 13.;
    raw["generation"]["geologicalComposition"] = 2;
    raw["paths"] = Json::parse(R"([
        {"id": "ledge", "surfaceGenerator": "geological", "separateGeologicalStem": true,
         "terrainMorphology": {"massiveness": 0.25},
         "points": [{"x": -8, "y": 4}, {"x": 8, "y": 3}]},
        {"id": "deck", "points": [{"x": -2, "y": 0}, {"x": 2, "y": 0}]}])");
    EditSession session;
    session.replace(LevelDocument::parse(raw.dump()));
    const auto& doc = session.document();
    require(doc.terrain && doc.terrain->curves.size() == 1 && doc.terrain->curves.front().id == u"ledge" &&
                session.terrain() && !session.terrain()->ground.solids.empty(),
            "A retired geological walk did not become the terrain");
    const auto original = doc.serialize();
    const auto added = session.addBuildingRoom({20, 24, -3, 1});
    require(added != u"ledge" && added != u"deck", "A new room reused a retired identity");
    auto style = doc.buildingStyle;
    for (unsigned i = 0; i < 140; ++i) {
        style.seed = 200 + i;
        session.setBuildingStyle(style);
    }
    auto saved = Json::parse(session.document().serialize());
    require(saved["paths"] == raw["paths"] && saved["generation"]["bedrockY"] == 13. &&
                saved["generation"]["geologicalComposition"] == 2,
            "Saving lost data of the retired generator");
    for (int i = 0; i < 141; ++i) {
        require(session.undo(), "Missing history over a retired walk");
    }
    require(session.document().serialize() == original, "Archived history changed a retired walk");
    // A document whose default generator was geological means its unmarked walks too.
    raw["generation"]["geology"] = "contour-1";
    raw["paths"][0].erase("surfaceGenerator");
    raw["paths"][1]["surfaceGenerator"] = "industrial";
    const auto marked = LevelDocument::parse(raw.dump());
    require(marked.terrain && marked.terrain->curves.size() == 1 &&
                marked.terrain->curves.front().id == u"ledge" &&
                Json::parse(marked.serialize())["paths"] == raw["paths"],
            "The geological document default changed on save");
}
void edits(const std::filesystem::path& file) {
    EditSession s;
    s.replace(settlement());
    require(!s.dirty() && !s.canUndo() && !s.buildings().empty(), "An opened level is not a clean start");
    const auto original = s.document().serialize();
    const auto room = s.document().buildingRooms.front();
    const auto tunnel = s.document().buildingTunnels.front().id;
    const auto platform = s.document().buildingPlatforms.front().id;
    // Values a subtraction would not bring back: undo restores them, it does not move the room back.
    for (int i = 0; i < 7; ++i) {
        s.translate(room.id, {.1, -.1});
    }
    const auto moved = s.document().serialize();
    for (int i = 0; i < 7; ++i) {
        require(s.undo(), "Moving a room is not one undo step");
    }
    require(s.document().serialize() == original, "Undoing a move changed the room's exact place");
    while (s.redo()) {
    }
    require(s.document().serialize() == moved, "Redo lost the moves");
    require(s.undo() && s.canRedo(), "Redo is gone after an undo");
    const auto second = s.addBuildingRoom({2, 8, 1, 5});
    require(!s.redo(), "A new edit kept the abandoned redo branch");
    s.erase(second);
    s.translateMany({room.id, tunnel, platform}, {0, 2});
    require(s.document().buildingPlatforms.front().points.front() == prkos::WorldPoint{-14, 2} &&
                s.document().buildingTunnels.front().points.front().at == prkos::WorldPoint{12, 7},
            "A group did not move together");
    require(s.undo() && s.document().buildingPlatforms.front().points.front() == prkos::WorldPoint{-14, 0} &&
                s.document().buildingTunnels.front().points.front().at == prkos::WorldPoint{12, 5},
            "Moving a group is not one undo step");
    for (const auto& id : {tunnel, platform, room.id}) {
        s.erase(id);
    }
    require(s.document().buildingRooms.empty() && s.document().buildingTunnels.empty() &&
                s.document().buildingPlatforms.empty() && s.buildings().empty(),
            "An erased element stayed");
    for (int i = 0; i < 3; ++i) {
        require(s.undo(), "Erasing is not one undo step");
    }
    // A refused edit changes nothing, the history neither.
    const auto before = s.document().serialize();
    const auto revision = s.currentRevision();
    rejected([&] { s.setBuildingRoom(room.id, {1, 1, 0, 4}); });
    rejected([&] { s.setBuildingWindows(room.id, {{{0, 0, 0, 0}}}); });
    rejected([&] { s.translate(u"nobody", {1, 0}); });
    rejected([&] { s.erase(u"nobody"); });
    rejected([&] { s.translate(room.id, {std::numeric_limits<double>::infinity(), 0}); });
    require(s.document().serialize() == before && s.currentRevision() == revision,
            "A failed edit changed the document");

    s.document().save(file);
    s.markSaved();
    const auto opened = LevelDocument::load(file);
    require(opened.serialize() == before, "Disk save changed authored intent");
    reconstructed(opened);
    s.erase(room.id);
    require(s.dirty() && s.undo() && !s.dirty(), "Deleting then undoing is still unsaved work");
    s.replace(opened);
    require(!s.undo() && !s.redo() && !s.dirty(), "Open retained old history");
}
// Old revisions leave memory for a temporary archive, in both directions, and come back as they were.
void longHistory() {
    EditSession session;
    session.replace(settlement());
    const auto initial = session.document().serialize();
    session.useExample({});
    auto style = session.document().buildingStyle;
    for (unsigned seed = 100; seed < 240; ++seed) {
        style.seed = seed;
        session.setBuildingStyle(style);
    }
    const auto last = session.document().serialize();
    for (unsigned i = 0; i < 140; ++i) {
        require(session.undo(), "Cold undo missing");
    }
    require(session.document().buildingRooms.empty(), "The example did not replace the level");
    require(session.undo() && session.document().serialize() == initial && !session.canUndo(),
            "Archived undo lost the level the example replaced");
    require(session.redo(), "The example is gone");
    for (unsigned seed = 100; seed < 240; ++seed) {
        require(session.redo() && session.document().buildingStyle.seed == seed, "Cold redo lost a revision");
    }
    require(!session.redo() && session.document().serialize() == last, "Cold redo changed the last revision");
}
} // namespace
int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: level_tests <file to write>");
        documents();
        retiredGeology();
        edits(argv[1]);
        longHistory();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
