#include "editing/editSession.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/level/spatialSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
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
auto result(const EditSession& s, const prkos::organic::Id& id) {
    return s.islands().assemblies().at(id).world;
}
void reconstructed(const LevelDocument& doc) {
    const auto bytes = doc.serialize();
    auto reopened = LevelDocument::parse(bytes);
    require(reopened.serialize() == bytes, "Serialized authored intent changed after reopening");
    prkos::ConstructionIslands original, restored;
    original.update(doc);
    restored.update(reopened);
    require(original.assemblies().size() == restored.assemblies().size(), "Island count changed");
    for (const auto& [id, a] : original.assemblies()) {
        const auto& b = restored.assemblies().at(id);
        require(a.input == b.input && a.required == b.required && *a.world == *b.world,
                "Reconstruction changed geometry, graph or decisions");
    }
}
void documents(const std::filesystem::path& dir) {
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
    invalid("paths", nullptr);
    rejected([] { LevelDocument::parse("{"); });
    rejected([] { LevelDocument::parse(R"({"version":3,"version":2})"); });
    auto wrong = raw;
    wrong["generation"]["structure"] = "4.1";
    rejected([&] { LevelDocument::parse(wrong.dump()); });
    auto doc = LevelDocument::load(dir / "workshop.json");
    auto original = Json::parse(doc.serialize());
    original["futureExtension"] = {{"id", "surface-1"}, {"value", 1}};
    original["paths"][0]["points"][0]["socket"] = "retained";
    original["architectureOverrides"] = {{"wall", "glass"}};
    original["elementOverrides"]["Podest"] = {{"variant", 15}, {"future", true}};
    original["externalModules"] =
        Json::array({{{"id", "gantry"},
                      {"resource", "test/gantry"},
                      {"positionM", {{"x", 0}, {"y", 5}}},
                      {"rotationRad", 0},
                      {"anchors", Json::array({{{"id", "socket"}, {"x", 1}, {"y", 0}}})}}});
    doc = LevelDocument::parse(original.dump());
    require(doc.allocateId("surface") == u"surface-2", "Allocator collided with retained owner");
    doc.authored.paths[0].points.front().y += .5;
    doc.settings.at(u"Podest").variant = 80;
    doc.settings.at(u"Podest").roundingM = .15;
    doc.beds.front().top += .2;
    auto saved = Json::parse(doc.serialize());
    require(saved["futureExtension"] == original["futureExtension"] &&
                saved["environment"] == original["environment"] &&
                saved["architectureOverrides"] == original["architectureOverrides"] &&
                saved["paths"][0]["points"][0]["socket"] == "retained" &&
                saved["elementOverrides"]["Podest"]["future"] == true,
            "Opaque legacy data lost");
    require(saved["elementOverrides"]["Podest"]["variant"] == 80 &&
                saved["foundationBeds"][0]["top"] == 5.2 && saved["paths"][0]["rounding"] == .15,
            "Typed settings not persisted");
    require(doc.moduleMounts().at(0).position == prkos::WorldPoint{1, 5}, "Module socket misplaced");
    reconstructed(doc);
    std::reverse(doc.authored.paths.begin(), doc.authored.paths.end());
    reconstructed(doc);
    auto platform = LevelDocument::load(dir / "platform.json");
    EditSession s;
    s.replace(platform);
    require(result(s, platform.authored.paths[0].id)->built.size() == 1,
            "Confirmed bed failed to carry legacy platform");
    platform.beds.clear();
    s.replace(platform);
    require(result(s, platform.authored.paths[0].id)->decisions.front().rejection == "no-anchor",
            "Reference ground invented a foundation");
    auto duplicate = original;
    duplicate["paths"][1]["id"] = duplicate["paths"][0]["id"];
    rejected([&] { LevelDocument::parse(duplicate.dump()); });
}
// A level saved with the retired rock generator opens, edits and saves without losing its records;
// its walks become the curves of a terrain.
void retiredGeology() {
    auto raw = Json::parse(LevelDocument{}.serialize());
    raw["generation"]["bedrockY"] = 13.;
    raw["generation"]["geologicalComposition"] = 2;
    raw["paths"] = Json::parse(R"([
        {"id": "ledge", "surfaceGenerator": "geological", "separateGeologicalStem": true,
         "terrainMorphology": {"massiveness": 0.25},
         "points": [{"x": -8, "y": 4}, {"x": 8, "y": 3}]},
        {"id": "deck", "points": [{"x": -2, "y": 0}, {"x": 2, "y": 0}]}])");
    raw["environment"]["areas"] = Json::parse(R"([
        {"id": "cut", "bounds": {"left": 0, "right": 4, "top": 5, "bottom": 8},
         "roomEnvelopeV1": {"depthM": 0, "excavate": true}}])");
    const auto ledge = raw["paths"][0];
    EditSession session;
    session.replace(LevelDocument::parse(raw.dump()));
    const auto& doc = session.document();
    const prkos::organic::Path ledgeWalk{u"ledge", {{-8, 4}, {8, 3}}};
    require(doc.retiredGeologicalWalks.size() == 1 && doc.retiredGeologicalWalks.front() == ledgeWalk &&
                doc.authored.paths.size() == 1 && !doc.settings.contains(u"ledge"),
            "A retired geological walk was not set aside");
    // The walk now shapes the level's terrain, and the structures stand on the ground it generates.
    require(session.islands().assemblies().size() == 1 && session.islands().assemblies().contains(u"deck"),
            "A retired geological walk generated a structure");
    require(doc.terrain && doc.terrain->curves.size() == 1 && session.terrain() &&
                session.islands().ground().solids.size() == session.terrain()->ground.solids.size(),
            "A retired geological walk did not become the terrain");
    const auto added = session.addSurface({{20, 1}, {24, 1}});
    require(added != u"ledge", "A new surface reused a retired identity");
    session.translate(u"deck", {.5, 0});
    for (int i = 0; i < 140; ++i) {
        session.setSeed(200 + i);
    }
    auto saved = Json::parse(session.document().serialize());
    require(saved["paths"][0] == ledge && saved["generation"]["bedrockY"] == 13. &&
                saved["generation"]["geologicalComposition"] == 2 &&
                saved["environment"]["areas"][0]["roomEnvelopeV1"]["excavate"] == true,
            "Saving lost data of the retired generator");
    for (int i = 0; i < 142; ++i) {
        require(session.undo(), "Missing history over a retired walk");
    }
    require(Json::parse(session.document().serialize())["paths"][0] == ledge,
            "Archived history changed a retired walk");
    // A document whose default generator was geological keeps unmarked walks retired and marks
    // surfaces drawn afterwards, so they stay industrial on the next load.
    raw["generation"]["geology"] = "contour-1";
    raw["paths"][0].erase("surfaceGenerator");
    raw["paths"][1]["surfaceGenerator"] = "industrial";
    auto legacy = LevelDocument::parse(raw.dump());
    legacy.authored.paths.push_back({legacy.allocateId("surface"), {{30, 1}, {34, 1}}});
    const auto reopened = LevelDocument::parse(legacy.serialize());
    require(reopened.retiredGeologicalWalks.size() == 1 && reopened.authored.paths.size() == 2 &&
                Json::parse(reopened.serialize())["paths"][0] == raw["paths"][0],
            "The geological document default changed on save");
    // Removing an entry after conversion removes its record.
    legacy.retiredGeologicalWalks.clear();
    require(Json::parse(legacy.serialize())["paths"].size() == 2, "A converted walk kept its record");
}
void sharedDependencies() {
    LevelDocument doc;
    doc.authored.paths = {{u"front", {{-2, 0}, {2, 0}}}, {u"rear", {{-2, 0}, {2, 0}}}};
    doc.settings[u"rear"].rear = true;
    prkos::ConstructionIslands islands;
    require(islands.update(doc).generated == 2, "Depth layers merged");
    doc.authored.anchors.push_back({u"shared", {0, 5}});
    require(islands.update(doc).generated == 2, "Shared physical mount missed a plane");
    doc.authored.reservations.push_back({u"cut", {-1, 1, -1, 1}});
    doc.reservationLayers[u"cut"] = "background";
    require(islands.update(doc).reused == 1 && islands.assemblies().at(u"rear").world->built.empty(),
            "Background reservation affected wrong planes");
    doc.reservationLayers[u"cut"] = "gameplay";
    require(islands.update(doc).generated == 1 && islands.assemblies().at(u"front").world->built.empty(),
            "Gameplay reservation missed front plane");
}
void bearingIdentity() {
    LevelDocument doc;
    doc.authored.paths = {{u"deck", {{-1, 0}, {1, 0}}}};
    doc.beds = {{u"bed", -2.5, 2.5, 5, 1}};
    prkos::ConstructionIslands islands;
    islands.update(doc);
    const auto id = islands.assemblies().at(u"deck").input.anchors.at(0).id;
    doc.authored.anchors.push_back({id, {200, 5}});
    islands.update(doc);
    require(islands.assemblies().at(u"deck").world->built.empty(),
            "Distant explicit owner aliased a derived bed station");
    doc.authored.anchors.clear();
    doc.beds = {{u"bed", -1000, 1000, 5, 1}};
    doc.authored.paths.push_back({u"long draft", {{0, -2}, {900, -2}}});
    islands.update(doc);
    const auto& assembly = islands.assemblies().at(u"deck");
    require(assembly.input.anchors.size() < 5 &&
                assembly.world->decisions.back().rejection == "organic-range",
            "Overlong profile exhausted the valid deck's bed station budget");
}
void edits(const std::filesystem::path& file) {
    EditSession s;
    auto left = s.addSurface({{-2, -1}, {1, -1}});
    require(result(s, left)->decisions.front().rejection == "no-anchor", "Unsupported intent disappeared");
    s.addAnchor({0, 5});
    auto accepted = result(s, left);
    require(accepted->built.size() == 1, "Mount did not commit a support");
    auto right = s.addSurface({{23, 0}, {26, -.5}});
    s.addAnchor({24, 5});
    auto distant = result(s, right);
    require(distant->built.size() == 1 && s.stats().generated == 1 && s.stats().reused == 1,
            "Independent assembly not isolated");
    s.reshape(left, {{-3, -2}, {1, -1}});
    require(result(s, right) == distant, "Remote result replaced by endpoint edit");
    auto moved = result(s, left);
    s.reshape(left, {{-2, -1}, {2, 0}});
    require(s.undo() && *result(s, left) == *moved, "Move undo changed full result");
    require(s.redo() && s.undo(), "Redo or undo unavailable");
    auto bridge = s.addSurface({{9, -2}, {11, -2}});
    require(!s.redo(), "A new edit retained the abandoned redo branch");
    require(s.islands().assemblies().size() == 1 && s.stats().generated == 1,
            "Intervals failed to merge through a bridge");
    s.erase(bridge);
    require(s.islands().assemblies().size() == 2 && s.stats().generated == 2 && *result(s, right) == *distant,
            "Disconnect failed to reconstruct independent islands");
    s.reserve({-.2, .2, 1, 3});
    require(s.stats().generated == 1 && s.stats().reused == 1, "Local reservation rebuilt remote island");
    s.reserve({-2, 26, -1.5, -.5});
    require(s.stats().generated == 2, "Spanning reservation did not invalidate both");
    const auto mountId = s.document().authored.anchors.front().id;
    const auto spaceId = s.document().authored.reservations.back().id;
    const auto original = s.document().serialize();
    s.translate(mountId, {1, 2});
    require(s.document().authored.anchors.front().position == prkos::WorldPoint{1, 7},
            "Mount translation failed");
    s.translate(spaceId, {2, 3});
    require(s.document().authored.reservations.back().bounds.left == 0, "Reservation translation failed");
    s.erase(mountId);
    s.erase(spaceId);
    require(s.document().authored.anchors.size() == 1 && s.document().authored.reservations.size() == 1,
            "Element removal failed");
    for (int i = 0; i < 4; ++i) {
        require(s.canUndo() && s.undo(), "Missing element edit history");
    }
    require(s.canRedo() && s.document().serialize() == original, "Element undo lost authored data");
    s.setSeed(91);
    require(s.stats().generated == 2, "Global seed missed an island");
    auto before = s.document().serialize();
    rejected([&] { s.reshape(left, {{1, 0}, {0, 0}}); });
    require(before == s.document().serialize(), "Failed edit changed document");
    s.document().save(file);
    s.markSaved();
    auto savedWorld = result(s, right);
    auto opened = LevelDocument::load(file);
    require(opened.serialize() == before, "Disk save changed authored intent");
    reconstructed(opened);
    s.erase(right);
    require(s.dirty() && s.undo() && !s.dirty() && *result(s, right) == *savedWorld,
            "Deleting then undoing failed");
    s.document().save(file);
    s.replace(opened);
    require(!s.undo() && !s.redo() && !s.dirty(), "Open retained old history");
    const auto fixed = result(s, right);
    prkos::Viewport view{800, 600, 1600, 1200};
    prkos::Camera camera;
    camera.pan({20, 30}, view);
    camera.zoomAt({180, 90}, -3, view);
    view = {700, 300, 700, 300};
    camera.project({1, 2}, view);
    require(result(s, right) == fixed, "Camera changed world");
    auto scoped = s.document();
    scoped.settings[left].requiredAnchor = u"missing";
    s.replace(scoped);
    require(result(s, left)->decisions.back().rejection == "missing-anchor", "Pinned mount ignored");
    auto tooLong = s.addSurface({{200, 0}, {310, 0}});
    require(result(s, tooLong)->decisions.front().rejection == "organic-range",
            "Overlong authored intent hidden");
}
void roomPassageEdits(bool measure = false) {
    EditSession session;
    LevelDocument base;
    base.beds = {{u"quay", -20, 22, 3., 1.}, {u"annex", 98, 120, 3., 1.}};
    session.replace(base);
    const auto remote = session.addRegion({100, 115, -3, 3}, "storage", true);
    const auto remotePlan = session.islands().architectureSites().at(remote).plan;
    const auto west = session.addRegion({-8, 0, -3, 3}, "hall", true);
    const auto east = session.addRegion({0, 8, -3, 3}, "workshop", true);
    auto room = [&](const auto& id) {
        return *std::ranges::find(session.document().regions, id, &prkos::architecture::Region::id);
    };
    auto clearance = [&](const auto& owner, const auto& peer) {
        for (const auto& [key, site] : session.islands().architectureSites()) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& o : building.openings) {
                    if (!o.window && o.owner == owner && o.peer == peer) {
                        return o.boundary == "floor" ? o.b.x - o.a.x : o.b.y - o.a.y;
                    }
                }
            }
        }
        return 0.;
    };
    const auto intent = room(west).envelope->passages;
    require(intent.size() == 1 && intent.front().peer == east && intent.front().side == "right" &&
                intent.front().clearanceM == clearance(west, east),
            "Automatic passage was not measured and retained");
    const auto joined = session.document().serialize();
    auto extended = Json::parse(joined);
    auto& joint = extended["environment"]["areas"][1]["roomEnvelopeV1"]["passages"][0];
    joint["extension"] = "bearing survey";
    require(Json::parse(LevelDocument::parse(extended.dump()).serialize()) == extended,
            "Passage extension was lost on roundtrip");
    joint["clearanceM"] = 0;
    rejected([&] { LevelDocument::parse(extended.dump()); });
    session.translate(east, {1.5, 0});
    require(clearance(west, east) == 0 && room(west).envelope->passages == intent,
            "Moving the room erased the missing passage");
    const auto separated = session.document().serialize();
    require(session.undo() && session.document().serialize() == joined && session.redo() &&
                session.document().serialize() == separated,
            "Room geometry and connection history diverged");
    require(session.islands().architectureSites().at(remote).plan == remotePlan,
            "Local room edit rebuilt the distant annex");
    session.replace(LevelDocument::parse(separated));
    session.translate(east, {-1.5, 0});
    require(clearance(west, east) == intent.front().clearanceM,
            "Reconnecting after reload lost the aperture");
    auto close = room(east);
    close.envelope->boundaries["left"].opening = "closed";
    session.updateRegion(close);
    require(!clearance(west, east) && room(west).envelope->passages.empty(),
            "Explicit closure retained a ghost requirement");
    session.undo();
    const auto upper = session.addRegion({0, 8, -7, -3}, "storage", true);
    require(!clearance(upper, east), "Stacking alone cut the walking slab");
    auto next = room(upper);
    next.envelope->boundaries["floor"].opening = "shaft";
    session.updateRegion(next);
    require(clearance(upper, east) > 1. && room(upper).envelope->passages.size() == 1,
            "Shaft relationship missing");
    session.erase(east);
    require(room(upper).envelope->passages.empty() && room(west).envelope->passages.empty() && session.undo(),
            "Deleted room left an orphaned relationship");
    auto tower = room(west);
    tower.bounds.top = -9.;
    session.updateRegion(tower);
    std::set<prkos::organic::Id> neighbours;
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            if (building.owner == west) {
                for (const auto& piece : building.shell) {
                    if (piece.boundary == "right") {
                        neighbours.insert(piece.peer);
                    }
                }
            }
        }
    }
    require(neighbours.contains(east) && neighbours.contains(upper) &&
                neighbours.contains(prkos::organic::Id{}),
            "Partial-height seam lost an exterior interval or a neighbouring storey");
    session.undo();
    if (measure) {
        const auto remoteBefore = session.islands().architectureSites().at(remote).plan;
        std::vector<double> samples;
        for (int i = 0; i < 120; ++i) {
            auto resize = room(west);
            resize.bounds.left = (i % 2) ? -8. : -8.5;
            const auto start = std::chrono::steady_clock::now();
            session.updateRegion(resize);
            samples.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            require(clearance(west, east) == intent.front().clearanceM &&
                        session.islands().architectureSites().at(remote).plan == remoteBefore,
                    "Resize changed passage or distant site");
        }
        std::ranges::sort(samples);
        std::printf("120 commits, three connected rooms and a remote annex. Resize latency (ms) p50 %.3f, "
                    "p95 %.3f, p99 %.3f, max %.3f. Remote plan reused 120/120.\n",
                    samples[59], samples[113], samples[118], samples.back());
    }
}
void functionalEdits() {
    LevelDocument doc;
    doc.beds = {{u"West", -27, 27, 5, 1}, {u"East", 80, 130, 5, 1}};
    doc.authored.paths = {{u"West gallery", {{-18, 1}, {12, 0}}}, {u"East gallery", {{85, 1}, {120, 1}}}};
    EditSession session;
    session.replace(doc);
    const auto west = session.addRegion({-20, 21, -21, 5});
    const auto east = session.addRegion({83, 124, -21, 5});
    const auto& sites = session.islands().architectureSites();
    auto remote = sites.at(east).plan;
    auto primary = result(session, u"West gallery");
    require(!sites.at(west).plan->buildings.empty(), "Independent workshop roof lacked real bearings");
    const auto& h = sites.at(west).plan->buildings.front();
    auto frame = h.frame;
    auto field = h.panels.front().id;
    session.correctField(field, "solid");
    require(sites.at(west).plan->buildings.front().panels.front().role == "solid",
            "Field override lost its identity");
    require(sites.at(east).plan == remote && result(session, u"West gallery") == primary &&
                sites.at(west).plan->buildings.front().frame == frame &&
                session.stats().architecture.framesBuilt == 0,
            "Local correction invalidated unrelated outputs");
    auto corrected = session.document().serialize();
    auto region = session.document().regions.front();
    region.bounds.left -= 1.75;
    region.bounds.top += 1.25;
    session.updateRegion(region);
    require(sites.at(east).plan == remote && session.stats().generated == 0,
            "Region resize reached remote structure");
    session.erase(west);
    require(sites.size() == 1 && session.undo() && session.undo() &&
                session.document().serialize() == corrected,
            "Undo failed to recover stable corrected field");
    require(session.redo() && session.undo(), "Region redo failed");
    session.replace(LevelDocument::parse(corrected));
    require(sites.at(west).plan->buildings.front().panels.front().id == field,
            "Reopened field identity changed");
    session.correctField(field, "");
    require(session.document().fieldCorrections.empty(), "Automatic selection retained an override");
    // A role lock follows the historical field key, including the room and both axis owners.
    auto matching = [&]() -> const prkos::architecture::Panel* {
        for (const auto& [id, site] : sites) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& panel : building.panels) {
                    if (panel.id == field) {
                        return &panel;
                    }
                }
            }
        }
        return nullptr;
    };
    require(matching() && !matching()->crossing && matching()->daylightEligible,
            "Expected an optional lit field");
    auto automatic = matching()->role;
    session.setFieldChoice(field, "", {automatic, false, 73});
    auto locked = session.document().serialize();
    auto recess = matching()->recess;
    session.setSeed(4242);
    require(!matching() && session.document().fieldChoices.contains(field),
            "A changed bearing axis must leave the original correction unresolved");
    session.setSeed(38);
    require(matching() && matching()->role == automatic && matching()->recess == recess,
            "Compatible lock or opening seed lost");
    auto peer = sites.at(east).plan;
    session.setFieldChoice(field, "", {"", true, {}});
    require(matching() && matching()->role == "solid" && matching()->rim.empty() &&
                sites.at(east).plan == peer && session.stats().changedStructures.empty() &&
                session.stats().changedSites == std::vector{west},
            "Suppression escaped its field dependencies");
    require(session.undo() && matching()->role == automatic && session.redo() && matching()->role == "solid",
            "Suppression history mismatch");
    session.correctField(field, "");
    require(session.document().fieldChoices.empty() && matching()->role == automatic,
            "Reset retained a hidden lock");
    session.replace(LevelDocument::parse(locked));
    require(matching() && matching()->role == automatic && matching()->recess == recess,
            "Reopen lost local variation");
    auto moved = session.document().regions.front();
    moved.bounds.top -= .25;
    session.updateRegion(moved);
    require(matching() && matching()->role == automatic, "A compatible resize lost the lock");
    session.translateMany({west, u"West gallery"}, {.1, 0});
    require(matching() && session.undo() && session.document().regions.front().bounds == moved.bounds,
            "Group movement was not one transaction");
    auto bridge = session.addSurface({{13, 0}, {84, 0}});
    require(session.islands().assemblies().size() == 1 && session.document().fieldChoices.contains(field),
            "Merge discarded choice");
    session.erase(bridge);
    require(session.islands().assemblies().size() == 2 && matching() && matching()->role == automatic,
            "Split failed to recover field identity");
    moved.purpose = "passage";
    session.updateRegion(moved);
    require(!matching() && session.document().fieldChoices.contains(field),
            "Closed a protected open passage");
    const auto& records = sites.at(west).plan->decisions;
    require(std::any_of(records.begin(), records.end(),
                        [&](const auto& d) { return d.owner == field && d.reason == "unresolved"; }),
            "Incompatible choice lacked a diagnostic");
    session.erase(west);
    auto unresolved = session.document().serialize();
    require(LevelDocument::parse(unresolved).fieldChoices.contains(field) && session.undo() &&
                session.undo() && matching(),
            "Absent field did not survive save or restore");
    auto future = Json::parse(locked);
    future["nativeFieldChoicesV1"][prkos::idText(field)]["future"] = 42;
    session.replace(LevelDocument::parse(future.dump()));
    rejected([&] { session.correctField(field, ""); });
    require(Json::parse(session.document().serialize())["nativeFieldChoicesV1"] ==
                future["nativeFieldChoicesV1"],
            "Unknown field-choice extension changed");
    auto opaque = Json::parse(corrected);
    for (const auto& table :
         {Json::array({"future-table"}), Json{{prkos::idText(field), Json{{"futureRole", "screen"}}}}}) {
        opaque["organicFields"] = table;
        session.replace(LevelDocument::parse(opaque.dump()));
        rejected([&] { session.correctField(field, "solid"); });
        require(Json::parse(session.document().serialize()).at("organicFields") == table && !session.dirty(),
                "Editing a retained field format corrupted source data or created edit history");
    }
    // A suspended surveyed slab is decoration until a rock and every intermediate shelf carry it.
    // The declaration order deliberately lists the upper slab first.
    auto survey = Json::parse(doc.serialize());
    survey["foundationBeds"] = Json::array();
    auto solid = [](std::string id, std::string kind, double top, double bottom) -> Json {
        return {{"id", id},
                {"kind", kind},
                {"bounds", {{"left", -27}, {"right", 27}, {"top", top}, {"bottom", bottom}}}};
    };
    auto& solids = survey["environment"]["solids"];
    solids = Json::array({solid("Upper", "slab", 5, 6), solid("Base", "barrier", 6, 7)});
    session.replace(LevelDocument::parse(survey.dump()));
    require(result(session, u"West gallery")->built.empty(), "An unsupported slab became a foundation");
    solids.push_back(solid("Ground", "rock", 7, 9));
    session.replace(LevelDocument::parse(survey.dump()));
    const auto& mounts = session.islands().assemblies().at(u"West gallery").input.anchors;
    require(
        std::any_of(mounts.begin(), mounts.end(), [](const auto& mount) { return mount.position.y == 5; }),
        "Rooted stacked survey failed to expose the upper bearing surface");
    auto old = Json::parse(corrected);
    old["generation"]["architecture"] = "industrija-1.2";
    session.replace(LevelDocument::parse(old.dump()));
    require(sites.empty() &&
                Json::parse(session.document().serialize()).at("environment") == old.at("environment"),
            "Historical architecture silently activated or discarded");
    rejected([&] { session.addRegion({0, 5, 0, 5}); });
}
void spatialReference(const std::filesystem::path& fixtures) {
    std::ifstream input(fixtures.parent_path() / "spatial-survey.json");
    const auto reference = Json::parse(input);
    auto raw = Json::parse(LevelDocument{}.serialize());
    raw["foundationY"] = 7;
    raw["environment"]["solids"] = reference.at("input");
    raw["environment"]["reservations"] = reference.at("reservations");
    EditSession session;
    session.replace(LevelDocument::parse(raw.dump()));
    auto survey = prkos::SpatialSurvey::measure(session.document(), session.islands());
    require(survey.spaces.size() == reference.at("regions").size(),
            "Measured volume count differs from reference");
    for (const auto& expected : reference.at("regions")) {
        // Read each field as text first: comparing std::string with a JSON value directly is
        // ambiguous under C++20 reversed operators in newer nlohmann/json releases.
        const auto text = [&](const char* field) { return expected.at(field).get<std::string>(); };
        const auto space = std::find_if(survey.spaces.begin(), survey.spaces.end(),
                                        [&](const auto& s) { return s.key == text("id"); });
        require(space != survey.spaces.end() && space->classification == text("type") &&
                    space->floor == text("floor") && space->ceiling == text("ceiling") &&
                    space->leftOpening == expected.at("left").get<double>() &&
                    space->rightOpening == expected.at("right").get<double>(),
                "Stable volume, boundaries or side evidence differ from JavaScript");
    }
    require(!survey.growth.empty() && !survey.faces.empty(), "Missing soil or attachment evidence");
    auto conflicts = Json::array();
    for (const auto& c : survey.conflicts) {
        conflicts.push_back({prkos::idText(c.object), prkos::idText(c.reservation), c.effect});
    }
    require(conflicts == reference.at("conflicts"),
            "Transverse passages and partial geometric overlaps differ from the integrated survey");
    const auto key = survey.spaces.front().key;
    session.classifySpace(key, "ServiceArea");
    auto reopened = LevelDocument::parse(session.document().serialize());
    require(prkos::SpatialSurvey::measure(reopened, session.islands()).spaces.front().classification ==
                "ServiceArea",
            "Lost manual survey label");
    session.undo();
    require(session.document().spatialOverrides.empty(), "Survey classification was not one undo step");
    session.replace({});
    const auto route = session.addSurface({{0, 2}, {3, 0}, {6, 2}});
    prkos::SurfaceSettings settings;
    settings.roundingM = 3;
    settings.seed = prkos::localSeed(session.document().authored.seed, {route, u"terrain"}) % 1000000;
    session.configureSurface(route, settings);
    const auto& curve = session.islands().assemblies().at(route).input.paths.front().points;
    require(curve.size() > 3 && *prkos::sampleSurface(curve, 3) > .4 &&
                curve == prkos::roundedSurface(session.document().authored.paths.front().points, 3),
            "Editable and generated rounded tread diverged");
    session.setSeed(89);
    require(session.document().settings.at(route).seed == prkos::localSeed(89, {route, u"terrain"}) % 1000000,
            "Imported automatic route seed became a local override");
    session.addAnchor({3, 5}, route);
    require(session.document().settings.at(route).requiredAnchor ==
                session.document().authored.anchors.back().id,
            "New bearing was not pinned");
    session.undo();
    require(session.document().authored.anchors.empty() &&
                session.document().settings.at(route).requiredAnchor.empty(),
            "Creating and pinning a bearing needed more than one undo");
    auto region = session.addRegion({-1, 7, -3, 6}, "tower");
    require(session.document().regions.back().id == region &&
                session.document().regions.back().purpose == "tower",
            "Region creation discarded the preselected purpose");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--room-edit-bench") {
            roomPassageEdits(true);
            return 0;
        }
        if (argc < 3) {
            throw std::runtime_error("Expected fixture directory and output file");
        }
        spatialReference(argv[1]);
        auto points =
            Json::parse(LevelDocument::load(std::filesystem::path(argv[1]) / "platform.json").serialize());
        auto& vertices = points["paths"][0]["points"];
        vertices[1]["socket"] = "original";
        EditSession topology;
        topology.replace(LevelDocument::parse(points.dump()));
        const auto route = topology.document().authored.paths.front();
        topology.editVertex(
            route.id, 1, prkos::WorldPoint{(route.points[0].x + route.points[1].x) / 2, route.points[0].y});
        auto split = Json::parse(topology.document().serialize())["paths"][0]["points"];
        require(!split[1].contains("socket") && split[2]["socket"] == "original",
                "Inserted vertex inherited another vertex's extension");
        topology.editVertex(route.id, 1, std::nullopt);
        require(Json::parse(topology.document().serialize())["paths"][0]["points"] == vertices &&
                    topology.undo() && topology.redo(),
                "Vertex removal lost source metadata or history");
        // Full-document revisions age out of the hot window in both directions. The temporary archive
        // must reconstruct every old revision and the original extension-bearing vertex.
        auto archiveFixture = Json::parse(LevelDocument{}.serialize());
        archiveFixture["paths"] = Json::array({points.at("paths").front()});
        topology.replace(LevelDocument::parse(archiveFixture.dump()));
        auto initial = topology.document().serialize();
        for (unsigned seed = 100; seed < 240; ++seed) {
            topology.setSeed(seed);
        }
        for (unsigned i = 0; i < 140; ++i) {
            require(topology.undo(), "Cold undo missing");
        }
        require(topology.document().serialize() == initial, "Archived undo lost imported data");
        for (unsigned seed = 100; seed < 240; ++seed) {
            require(topology.redo() && topology.document().authored.seed == seed, "Cold redo lost revision");
        }
        // Regions set aside stay so in old revisions too, and the level keeps their records.
        auto roomed = archiveFixture;
        roomed["environment"]["areas"] =
            Json::array({{{"id", "old-room"},
                          {"purpose", "hall"},
                          {"bounds", {{"left", 40}, {"right", 50}, {"top", -5}, {"bottom", 0}}},
                          {"roomEnvelopeV1", {{"note", "kept"}}}}});
        auto withRooms = LevelDocument::parse(roomed.dump());
        withRooms.setRegionsAside();
        topology.replace(withRooms);
        initial = topology.document().serialize();
        topology.useExample({});
        for (unsigned seed = 100; seed < 240; ++seed) {
            topology.setSeed(seed);
        }
        require(topology.document().regionsAside.empty(), "Another level took over the regions set aside");
        while (topology.undo()) {
        }
        require(topology.document().regions.empty() && topology.document().regionsAside.size() == 1 &&
                    topology.islands().architectureSites().empty() &&
                    topology.document().serialize() == initial &&
                    Json::parse(initial)["environment"]["areas"] == roomed["environment"]["areas"],
                "Archived undo brought back or changed the regions set aside");
        const auto key = prkos::idText(route.id);
        for (const auto& overrideTable : {Json::array({"future"}), Json{{key, Json::array({"opaque"})}},
                                          Json{{key, {{"variant", "future-rules"}}}}}) {
            auto foreign = points;
            foreign["elementOverrides"] = overrideTable;
            topology.replace(LevelDocument::parse(foreign.dump()));
            auto settings = topology.document().settings.at(route.id);
            settings.variant = 1;
            rejected([&] { topology.configureSurface(route.id, settings); });
            require(Json::parse(topology.document().serialize())["elementOverrides"] == overrideTable,
                    "A structural variant destroyed a foreign source record");
        }
        auto orphan = Json::parse(LevelDocument{}.serialize());
        orphan.erase("nextObjectId");
        const auto roomKey = Json::array({"region-1", 0}).dump();
        const auto fieldKey = Json::array({roomKey, "mount-2", "edge"}).dump();
        orphan["nativeFieldChoicesV1"][fieldKey] = {{"lock", "glass"}};
        auto legacyCursor = LevelDocument::parse(orphan.dump());
        require(legacyCursor.allocateId("region") != u"region-1",
                "A new room inherited an orphan field lock");
        legacyCursor = LevelDocument::parse(orphan.dump());
        legacyCursor.allocateId("surface");
        require(legacyCursor.allocateId("mount") != u"mount-2",
                "A new mount inherited an orphan bounding axis");
        documents(argv[1]);
        edits(argv[2]);
        retiredGeology();
        roomPassageEdits();
        functionalEdits();
        sharedDependencies();
        bearingIdentity();
        for (int i = 3; i < argc; ++i) {
            auto doc = LevelDocument::load(argv[i]);
            reconstructed(doc);
            std::printf("Reconstructed %s\n", argv[i]);
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
