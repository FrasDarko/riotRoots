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
        }
    }
}
void measure(const std::filesystem::path& assets) {
    using Clock = std::chrono::steady_clock;
    auto elapsed = [](auto start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    std::cout << "layout,sample,fresh_ms,local_edit_ms,changed_sites,reused_sites\n";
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
            std::cout << name << ',' << sample << ',' << generation << ',' << edit << ','
                      << session.stats().architecture.generated << ',' << session.stats().architecture.reused
                      << '\n';
        }
    }
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 2 && argc != 3) {
        return 2;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--bench") {
        measure(argv[1]);
        return 0;
    }
    adjacent(argv[1]);
    layoutsFromGestures(argv[1]);
    otherLayouts(argv[1]);
    std::cout << "Seven editable layouts, physical openings, support, undo/redo, local identity and "
                 "excavation verified.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
