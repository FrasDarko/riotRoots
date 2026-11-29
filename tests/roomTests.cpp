/// @file Native room planning through the same document and transaction entry points used by Foundry.
#include "../apps/foundry/editSession.hpp"
#include "riot/spatialSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace {
using namespace riot;
using namespace riot::architecture;
using foundry::EditSession;
void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
const Building* building(const EditSession& session, const Id& id) {
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& b : site.plan->buildings) {
            if (b.owner == id) {
                return &b;
            }
        }
    }
    return nullptr;
}
const Building& built(const EditSession& session, const Id& id) {
    const auto* b = building(session, id);
    if (!b) {
        throw std::runtime_error("Missing supported building: " + idText(id));
    }
    return *b;
}
bool blocked(const Building& b, WorldPoint p) {
    return std::ranges::any_of(b.shell, [&](const auto& piece) {
        return piece.properties.physical && insidePolygon(p, piece.outline) &&
               std::ranges::none_of(piece.holes, [&](const auto& hole) { return insidePolygon(p, hole); });
    });
}
void adjacent(const std::filesystem::path& assets) {
    EditSession session;
    auto doc = LevelDocument::load(assets / "n62-adjacent.json");
    auto distant = doc.regions.front();
    distant.id = u"annex";
    distant.bounds.left = 12;
    distant.bounds.right = 18;
    doc.regions.push_back(distant);
    session.replace(doc);
    const auto far = built(session, u"annex").meshIdentity;
    const auto& west = built(session, u"west-workshop");
    const auto& east = built(session, u"east-stores");
    require(std::ranges::any_of(west.openings,
                                [](auto& o) { return o.peer == u"east-stores" && o.b.y - o.a.y >= 1.75; }),
            "Horizontal clearance missing");
    for (double h = .05; h < 1.76; h += .08) {
        require(!blocked(west, {.06, 2.9 - h}) && !blocked(east, {.06, 2.9 - h}),
                "Shared passage obstructed");
    }
    require(blocked(west, {.06, -.7}) && !blocked(east, {.06, -.7}), "Partition has ambiguous owner");
    auto survey = SpatialSurvey::measure(session.document(), session.islands());
    require(std::ranges::any_of(survey.faces,
                                [](const auto& face) { return face.clearance > 0 && face.use == "floor"; }),
            "No measured gameplay clearance");
    auto room = doc.regions.front();
    auto& edit = room.envelope->boundaries["right"];
    edit.opening = "closed";
    edit.lockedProfile = west.profiles.at("right");
    edit.lockOrigin = WorldPoint{room.bounds.left, room.bounds.top};
    const auto line = west.profiles.at("right");
    session.updateRegion(room);
    require(built(session, room.id).profiles.at("right") == line, "Lock drift");
    require(blocked(built(session, room.id), {.06, 2.0}), "Closed wall missing");
    require(built(session, u"annex").meshIdentity == far, "Unrelated geometry replaced");
    const auto stored = session.document().serialize();
    require(LevelDocument::parse(stored).regions == session.document().regions,
            "Authored roundtrip mismatch");
    require(session.undo() && !blocked(built(session, room.id), {.06, 2.}), "Undo failed");
    require(session.redo() && blocked(built(session, room.id), {.06, 2.}), "Redo failed");
    require(session.document().serialize() == stored, "Redo changed document");
    EditSession reopened;
    reopened.replace(LevelDocument::parse(stored));
    require(built(reopened, room.id).shell == built(session, room.id).shell,
            "Nondeterministic reconstruction");
    // Moving an authored walking line through the closed partition temporarily overrides closure.
    const auto route = session.addSurface({{-3, .90}, {2, .90}});
    require(!blocked(built(session, room.id), {.06, .4}), "Authored crossing blocked");
    session.reshape(route, {{-5, .9}, {-3, .9}});
    require(blocked(built(session, room.id), {.06, .4}), "Moved crossing left a phantom opening");
    room.bounds.bottom -= 1.2;
    session.updateRegion(room);
    require(!building(session, room.id), "Unsupported or disconnected locked room published");
}
void layoutsFromGestures(const std::filesystem::path& assets) {
    auto doc = LevelDocument::load(assets / "n62-workshop.json");
    auto bounds = doc.regions.front().bounds;
    doc.regions.clear();
    EditSession session;
    session.replace(doc);
    auto owner = session.addRegion(bounds, "workshop", true);
    const auto floor = built(session, owner).profiles.at("floor");
    auto frontIdentity = built(session, owner).meshIdentity;
    auto rearIdentity = built(session, owner).rearIdentity;
    auto adjusted = session.document().regions.front();
    adjusted.envelope->depthM = 3.8;
    session.updateRegion(adjusted);
    require(built(session, owner).meshIdentity == frontIdentity &&
                built(session, owner).rearIdentity != rearIdentity,
            "Depth edit invalidated the wrong render plane");
    const auto& initialized = built(session, owner);
    require(initialized.frame == nullptr && initialized.panels.empty(),
            "Room used the historical column grammar");
    auto elevated = doc;
    elevated.beds.front().top += 2.8;
    elevated.regions = session.document().regions;
    session.replace(elevated);
    const auto route = session.addSurface(
        {{bounds.left - 1, bounds.bottom}, {0, bounds.bottom - .12}, {bounds.right + 1, bounds.bottom}});
    const auto& fitted = built(session, owner);
    require(std::ranges::none_of(fitted.shell, [](const auto& p) { return p.boundary == "floor"; }),
            "Duplicated an authored floor");
    require(sampleSurface(fitted.profiles.at("floor"), 0.) == sampleSurface(*session.walkProfile(route), 0.),
            "Altered authored walking ordinate");
    session.erase(route);
    require(built(session, owner).profiles.at("floor") == floor, "Generated floor failed to return");
    doc.regions = session.document().regions;
    session.replace(doc);
    const auto inner = session.addRegion({-2, 2, .2, bounds.bottom}, "storage", true);
    const auto& nested = built(session, inner);
    require(std::ranges::none_of(
                nested.shell,
                [](const auto& piece) { return piece.boundary == "rear" || piece.boundary == "floor"; }),
            "Nested room duplicated its host floor or rear");
    session.erase(inner);
    auto room = session.document().regions.front();
    room.bounds.top -= 1.;
    room.bounds.bottom -= 1.;
    session.updateRegion(room);
    require(std::ranges::count_if(built(session, owner).shell,
                                  [](const auto& p) { return p.boundary.ends_with("-bearing"); }) == 2,
            "Missing real load path to lower receiver");
    auto floating = session.document();
    floating.beds.clear();
    session.replace(floating);
    require(!building(session, owner), "Fabricated a bearing in empty space");
}
void otherLayouts(const std::filesystem::path& assets) {
    for (const auto* name :
         {"workshop", "adjacent", "multilevel", "hall", "asymmetric", "embedded", "switchhouse"}) {
        auto doc = LevelDocument::load(assets / (std::string("n62-") + name + ".json"));
        EditSession session;
        session.replace(doc);
        for (const auto& region : doc.regions) {
            const auto& b = built(session, region.id);
            std::set<Id> ids;
            for (const auto& piece : b.shell) {
                require(ids.insert(piece.id).second, "Duplicate physical or optical owner");
            }
            require(!b.roots.empty(), "Missing structural receivers");
            require(std::ranges::any_of(b.shell, [](auto& p) { return p.properties.physical; }),
                    "Missing physical plane");
        }
        if (std::string_view(name) == "multilevel") {
            const auto& upper = built(session, u"gallery");
            require(std::ranges::any_of(
                        upper.shell,
                        [](const auto& p) { return p.boundary == "right-glazing" && p.properties.physical; }),
                    "Exposed workshop has no automatic side glazing");
            require(std::ranges::any_of(
                        upper.openings,
                        [](const auto& o) { return o.boundary == "floor" && o.peer == u"lower"; }),
                    "No shared shaft");
            require(!blocked(upper, {0, .05}) && !blocked(built(session, u"lower"), {0, .05}),
                    "Shaft blocked");
            require(blocked(upper, {3, .05}) && !blocked(built(session, u"lower"), {3, .05}),
                    "Duplicated storey slab");
        }
        if (std::string_view(name) == "asymmetric") {
            const auto& b = built(session, doc.regions.front().id);
            const auto& aperture = std::ranges::find(b.shell, RoomRole::Back, &RoomPiece::role)->holes.at(0);
            // Away from the two spring shoulders, the wing window follows the pitched roof's clearance.
            require(std::abs(aperture[2].y - aperture[aperture.size() - 3].y) > .1,
                    "Wing rear light lost its roof pitch");
            require(std::ranges::any_of(b.shell,
                                        [](auto& p) {
                                            return p.role == RoomRole::Glass && p.properties.physical &&
                                                   !p.properties.structural;
                                        }),
                    "Missing physical window");
        }
        if (std::string_view(name) == "embedded") {
            const auto id = doc.regions.front().id;
            require(session.geology().roomCavities().contains(id), "Expected a real excavation");
            const auto shape = session.geology().surfaces().begin()->second;
            auto original = doc;
            original.regions.clear();
            EditSession raw;
            raw.replace(original);
            const auto rock = raw.geology().surfaces().begin()->second;
            require(shape->exterior != rock->exterior || shape->holes != rock->holes,
                    "Excavation did not remove solid rock");
            session.erase(id);
            const auto restored = session.geology().surfaces().begin()->second;
            require(rock->exterior == restored->exterior && rock->holes == restored->holes,
                    "Excavation did not restore source rock");
            require(session.undo() && session.geology().roomCavities().contains(id),
                    "Excavation undo failed");
            require(session.geology().surfaces().begin()->second->triangles == shape->triangles,
                    "Restored cavity differed");
            auto illegal = session.document().regions.front();
            illegal.bounds.top = -4.2;
            session.updateRegion(illegal);
            require(session.geology().roomCavities().empty() && !building(session, id),
                    "Cut crossed an authored walking surface");
            auto underground = doc.regions.front();
            underground.bounds = {-16., -11., -.65, 2.2};
            session.updateRegion(underground);
            require(building(session, id) && session.geology().roomCavities().contains(id) &&
                        session.geology().surfaces().begin()->second->holes.size() == rock->holes.size() + 1,
                    "Fully buried room failed to cut one interior rock opening");
            auto neighbor = underground;
            neighbor.id = u"adjacent-cut";
            neighbor.bounds.left += 5.2;
            neighbor.bounds.right += 5.2;
            auto conflict = session.document();
            conflict.regions.push_back(neighbor);
            session.replace(conflict);
            require(session.geology().roomCavities().empty() &&
                        session.geology().surfaces().begin()->second->exterior == rock->exterior &&
                        session.geology().surfaces().begin()->second->holes == rock->holes,
                    "Conflicting rock installation joints left an unowned excavation");
        }
    }
}
void historicalRoom(const std::filesystem::path& assets) {
    EditSession session;
    const auto original = LevelDocument::load(assets / "hall.json");
    session.replace(original);
    const Id historical = original.regions.front().id;
    const auto frame = built(session, historical).frame;
    const auto overlay = session.addRegion({-6., 6., -2.5, 1.}, "workshop", true);
    require(!building(session, overlay), "An overlapping room duplicated the historical enclosure");
    require(built(session, historical).frame == frame,
            "Inserting a room discarded the historical roof cache");
    bool explained = false;
    for (const auto& [id, site] : session.islands().architectureSites()) {
        explained |= std::ranges::any_of(site.plan->decisions, [&](const auto& d) {
            return d.owner == overlay && d.reason == "room-existing-enclosure";
        });
    }
    require(explained && session.undo() && session.document().regions == original.regions,
            "Overlapping historical space lost its explanation or reversibility");
}
void lateralBearings(const std::filesystem::path& assets) {
    EditSession session;
    auto doc = LevelDocument::load(assets / "n621-wall-platform.json");
    session.replace(doc);
    auto verify = [&](size_t faces, size_t columns) {
        const auto& assembly = session.islands().assemblies().at(u"inspection-walk");
        const auto& world = *assembly.world;
        require(world.built.size() == 1,
                "Inspection route lost its support: " + world.decisions.front().rejection +
                    " sockets=" + std::to_string(assembly.input.sockets.size()) +
                    " x=" + std::to_string(assembly.input.paths.front().points.front().x));
        const auto& decision = world.decisions.front();
        size_t selected = 0;
        auto roots = assembly.input.anchors;
        for (const auto& s : assembly.input.sockets) {
            roots.push_back(s.root);
            selected += std::ranges::find(decision.anchors, s.root.id) != decision.anchors.end();
        }
        require(selected == faces &&
                    std::ranges::count_if(world.parts, [](const auto& p) { return p.kind == "trunk"; }) ==
                        static_cast<std::ptrdiff_t>(columns),
                "Incorrect face/column count: " + std::to_string(selected) + " faces, expected " +
                    std::to_string(faces));
        require(invalidSupports(world.graph, roots).empty(), "Disconnected lateral load path");
    };
    verify(1, 0);
    session.erase(doc.regions.front().id);
    verify(0, 1);
    require(session.undo(), "Cannot reinstate a removed wall");
    verify(1, 0);
    const auto face = session.islands().assemblies().at(u"inspection-walk").input.sockets.front().root.id;
    auto settings = doc.settings.at(u"inspection-walk");
    settings.columnsOnly = true;
    session.configureSurface(u"inspection-walk", settings);
    verify(0, 1);
    require(LevelDocument::parse(session.document().serialize()).settings.at(u"inspection-walk").columnsOnly,
            "Column override lost on save");
    require(session.undo(), "Cannot undo the column override");
    settings.columnsOnly = false;
    settings.requiredAnchor = face;
    session.configureSurface(u"inspection-walk", settings);
    verify(1, 0);
    require(
        LevelDocument::parse(session.document().serialize()).settings.at(u"inspection-walk").requiredAnchor ==
            face,
        "Pinned side face did not survive save/load");
    require(session.undo(), "Cannot undo a pinned face");
    session.reshape(u"inspection-walk", {{-5.9, -.1}, {-4.55, -.1}});
    verify(1, 0);
    require(session.islands().assemblies().at(u"inspection-walk").world->decisions.front().branches == 0,
            "Short direct seat acquired a redundant bracket");
    require(session.undo(), "Cannot restore the cantilever");
    auto reserved = doc;
    reserved.authored.reservations.push_back({u"keep-access", {-5.5, -5.1, .89, 1.24}});
    session.replace(reserved);
    require(
        std::ranges::find(
            session.islands().assemblies().at(u"inspection-walk").world->decisions.front().anchors, face) ==
            session.islands().assemblies().at(u"inspection-walk").world->decisions.front().anchors.end(),
        "A protected socket still carried its deck");
    session.replace(doc);
    auto room = doc.regions.front();
    room.envelope->boundaries["left"].riseM = .38;
    room.envelope->boundaries["left"].bowM = .18;
    session.updateRegion(room);
    verify(1, 0);
    session.reshape(u"inspection-walk", {{-5.55, -.1}, {5.70, -.1}});
    verify(2, 0);
    session.reshape(u"inspection-walk", {{-5.55, -.1}, {4.4, -.1}});
    verify(1, 1);
    session.reshape(u"inspection-walk", {{-2., -.1}, {2.65, -.1}});
    verify(0, 1);
    require(session.undo(), "Cannot undo a support change");
    verify(1, 1);
    auto natural = LevelDocument::load(assets / "n62-embedded.json");
    natural.regions.clear();
    session.replace(natural);
    const auto& rock = *session.geology().surfaces().begin()->second;
    // Locate the actual east cliff face at the cantilever's root elevation.
    constexpr double top = -3.2, width = 3., rootY = top + .285 + (.115 + width * .32) * .5;
    double x = -1e6;
    auto a = rock.exterior.back();
    for (auto b : rock.exterior) {
        if ((a.y > rootY) != (b.y > rootY)) {
            x = std::max(x, std::lerp(a.x, b.x, (rootY - a.y) / (b.y - a.y)));
        }
        a = b;
    }
    require(x > -1e5, "Missing geological shoulder");
    const double end = x + .23;
    natural.authored.paths.push_back({u"inspection-walk", {{end, top}, {end + width, top}}});
    natural.settings[u"inspection-walk"].generator = SurfaceGenerator::Industrial;
    session.replace(natural);
    verify(1, 0);
}
void skinHistory(const std::filesystem::path& assets) {
    EditSession session;
    session.replace(LevelDocument::load(assets / "n62-adjacent.json"));
    const auto& site = *session.islands().architectureSites().begin()->second.plan;
    const auto groups = buildingOwners(site, session.document().regions);
    const auto room = site.buildings.back().owner;
    const auto group = groups.at(room), element = site.buildings.back().shell.front().id;
    for (const auto& [unused, owner] : groups) {
        require(owner == group, "Touching rooms lost a common building owner");
    }
    const auto physical = built(session, room).meshIdentity, rear = built(session, room).rearIdentity;
    session.assignSkin(SkinScope::Document, {}, "foundry-steel");
    session.assignSkin(SkinScope::Building, group, "smoked-nickel");
    require(session.document().skins.resolve(group, room, element) == "smoked-nickel",
            "Building inheritance lost");
    session.assignSkin(SkinScope::Room, room, "foundry-steel");
    session.assignSkin(SkinScope::Element, element, "smoked-nickel");
    session.assignSkin(SkinScope::Building, group, "foundry-steel");
    require(session.document().skins.resolve(group, room, element) == "smoked-nickel",
            "Parent erased local override");
    session.assignSkin(SkinScope::Element, element, {});
    require(session.document().skins.resolve(group, room, element) == "foundry-steel",
            "Clearing failed to inherit");
    require(session.undo() && session.document().skins.resolve(group, room, element) == "smoked-nickel",
            "Visual undo failed");
    require(session.redo() && session.document().skins.resolve(group, room, element) == "foundry-steel",
            "Visual redo failed");
    require(session.stats().generated == 0 && session.stats().architecture.generated == 0 &&
                built(session, room).meshIdentity == physical && built(session, room).rearIdentity == rear,
            "Skin edit rebuilt geometry");
    require(LevelDocument::parse(session.document().serialize()).skins == session.document().skins,
            "Skin assignments lost on reopen");
}
void measureSockets(const std::filesystem::path& assets) {
    using Clock = std::chrono::steady_clock;
    auto doc = LevelDocument::load(assets / "n621-wall-platform.json");
    EditSession session;
    session.replace(doc);
    std::cout << "operation,sample,elapsed_ms,generated_islands,generated_sites,branches,columns\n";
    auto record = [&](const char* op, int sample, Clock::time_point start) {
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        const auto& world = *session.islands().assemblies().begin()->second.world;
        std::cout << op << ',' << sample << ',' << ms << ',' << session.stats().generated << ','
                  << session.stats().architecture.generated << ',' << world.decisions.front().branches << ','
                  << std::ranges::count(world.parts, std::string("trunk"), &organic::Part::kind) << '\n';
    };
    for (int i = 0; i < 101; ++i) {
        auto start = Clock::now();
        session.assignSkin(SkinScope::Room, doc.regions.front().id,
                           i % 2 ? "foundry-steel" : "smoked-nickel");
        record("skin", i, start);
        start = Clock::now();
        session.reshape(u"inspection-walk", {{i % 2 ? -5.7 : -2.8, -.1}, {-.8, -.1}});
        record("reshape", i, start);
    }
}
void measure(const std::filesystem::path& assets) {
    using Clock = std::chrono::steady_clock;
    auto elapsed = [](auto start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    std::cout << "layout,sample,fresh_ms,local_edit_ms,changed_sites,reused_sites,reshape_ms,"
                 "reshape_changed_sites,changed_rock_owners\n";
    for (auto name : {"hall", "switchhouse", "embedded"}) {
        auto doc = LevelDocument::load(assets / (std::string("n62-") + name + ".json"));
        for (int sample = 0; sample < 101; ++sample) {
            EditSession session;
            auto start = Clock::now();
            session.replace(doc);
            auto generation = elapsed(start);
            auto region = doc.regions.front();
            region.envelope->depthM = 2.7;
            start = Clock::now();
            session.updateRegion(region);
            const double edit = elapsed(start);
            const auto depthStats = session.stats().architecture;
            const auto beforeRock = session.geology().surfaces();
            // Lower the ceiling by 12 cm. This changes a physical envelope in every scene and the
            // actual excavation in the cliff. Owner verification and output stay outside the timer.
            region.bounds.top += .12;
            start = Clock::now();
            session.updateRegion(region);
            const double reshape = elapsed(start);
            require(building(session, region.id), "Benchmark resize lost its building");
            size_t changedRock = 0;
            for (const auto& [id, shape] : session.geology().surfaces()) {
                changedRock += beforeRock.at(id) != shape;
            }
            std::cout << name << ',' << sample << ',' << generation << ',' << edit << ','
                      << depthStats.generated << ',' << depthStats.reused << ',' << reshape << ','
                      << session.stats().architecture.generated << ',' << changedRock << '\n';
        }
    }
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 2 && argc != 3) {
        return 2;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--bench-supports") {
        measureSockets(argv[1]);
        return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--bench") {
        measure(argv[1]);
        return 0;
    }
    adjacent(argv[1]);
    layoutsFromGestures(argv[1]);
    otherLayouts(argv[1]);
    historicalRoom(argv[1]);
    lateralBearings(argv[1]);
    skinHistory(argv[1]);
    std::cout << "Seven editable layouts, physical openings, support, undo/redo, local identity and "
                 "excavation verified. Direct, opposed, curved, pinned, mixed and rock sockets, protected "
                 "space, skin inheritance and visual-only history verified.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
