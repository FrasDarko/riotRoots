/// @file Native room planning through the same document and transaction entry points used by Foundry.
#include "editing/editSession.hpp"
#include "editing/roomPlacement.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/level/spatialSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace {
using namespace prkos;
using namespace prkos::architecture;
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
    // Corner contact has no common interval. Both volumes retain independent physical bearings.
    auto corner = doc;
    corner.regions.resize(2);
    auto& raised = corner.regions[1];
    raised.bounds.bottom = corner.regions[0].bounds.top;
    raised.bounds.top = raised.bounds.bottom - 4.;
    corner.beds.push_back(
        {u"upper-footing", raised.bounds.left, raised.bounds.right, raised.bounds.bottom, .5});
    EditSession touching;
    touching.replace(corner);
    const auto& left = built(touching, corner.regions[0].id);
    const auto& right = built(touching, raised.id);
    require(std::ranges::none_of(left.openings,
                                 [&](const auto& aperture) { return aperture.peer == right.owner; }) &&
                std::ranges::none_of(right.openings,
                                     [&](const auto& aperture) { return aperture.peer == left.owner; }),
            "Corner contact created a passage");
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
    require(session.document().regions.front().envelope->organicContours,
            "A new room is not cast with organic contours");
    const auto floor = built(session, owner).profiles.at("floor");
    auto frontIdentity = built(session, owner).meshIdentity;
    auto rearIdentity = built(session, owner).rearIdentity;
    auto adjusted = session.document().regions.front();
    auto taller = adjusted;
    taller.bounds.top -= .3;
    session.updateRegion(taller);
    // A taller room's front pieces and rear wall are both drawn anew.
    require(built(session, owner).meshIdentity != frontIdentity &&
                built(session, owner).rearIdentity != rearIdentity &&
                built(session, owner).wallDepth == architecture::roomDepthM,
            "Resize left a stale render plane, or a room is not as deep as every other");
    session.updateRegion(adjusted);
    frontIdentity = built(session, owner).meshIdentity;
    rearIdentity = built(session, owner).rearIdentity;
    adjusted.envelope->boundaries["rear"].opening = "open-window";
    session.updateRegion(adjusted);
    require(built(session, owner).meshIdentity == frontIdentity &&
                built(session, owner).rearIdentity != rearIdentity,
            "Window edit invalidated the wrong render plane");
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
    for (const auto* name : {"workshop", "adjacent", "multilevel", "hall", "asymmetric", "switchhouse"}) {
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
            auto automatic = *std::ranges::find(doc.regions, u"gallery", &Region::id);
            automatic.envelope->boundaries["floor"].opening = "auto";
            session.updateRegion(automatic);
            const auto& continuous = built(session, automatic.id);
            require(blocked(continuous, {0, .05}) &&
                        std::ranges::none_of(continuous.openings,
                                             [](const auto& aperture) {
                                                 return aperture.boundary == "floor" &&
                                                        aperture.peer == u"lower";
                                             }),
                    "Automatic stacking cut the floor");
        }
        if (std::string_view(name) == "asymmetric") {
            const auto& b = built(session, doc.regions.front().id);
            const auto& aperture = std::ranges::find(b.shell, RoomRole::Back, &RoomPiece::role)->holes.at(0);
            // Between its two spring shoulders, the wing window rises with the curved roof's clearance.
            const auto crown = std::ranges::min(aperture, {}, &WorldPoint::y).y;
            require(std::min(aperture[2].y, aperture[aperture.size() - 3].y) - crown > .1,
                    "Wing rear light lost its roof pitch");
            require(std::ranges::any_of(b.shell,
                                        [](auto& p) {
                                            return p.role == RoomRole::Glass && p.properties.physical &&
                                                   !p.properties.structural;
                                        }),
                    "Missing physical window");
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
// A room drawn over part of another is fitted beside it; one drawn inside or around it nests.
void fittedBeside(const std::filesystem::path& assets) {
    const auto document = LevelDocument::load(assets / "n622-asymmetric.json");
    const auto room = document.regions.front().bounds; // -4.8 .. 4.8, -2.6 .. 2.9
    const auto beside = foundry::fitBeside({3., 12., -4., 2.9}, document);
    require(beside == Bounds{room.right, 12., -4., 2.9},
            "A room over another's side was not fitted beside it");
    const auto above = foundry::fitBeside({-3., 3., -8., -1.}, document);
    require(above == Bounds{-3., 3., -8., room.top}, "A room over another's roof was not fitted on it");
    const Bounds nested{-2., 2., -1., 2.9};
    require(foundry::fitBeside(nested, document) == nested, "A room drawn inside another was moved");
    const Bounds sliver{4.5, 5.5, -2., 2.};
    require(foundry::fitBeside(sliver, document) == sliver, "A room too small to fit beside another was cut");
}
// A framed region drawn over part of a room, or inside it, leaves the room standing.
void framedOverRoom(const std::filesystem::path& assets) {
    EditSession session;
    session.replace(LevelDocument::load(assets / "n622-asymmetric.json"));
    const Id room = session.document().regions.front().id;
    const auto shell = built(session, room).shell;
    for (const Bounds over : {Bounds{-4.15, 0., -1.45, 3.05}, Bounds{-3., 2., -1., 2.}}) {
        const auto framed = session.addRegion(over, "hall", false);
        require(building(session, room) && built(session, room).shell == shell,
                "A framed region drawn over a room took its space");
        require(!building(session, framed), "A framed region was built inside a room");
        const auto* issue = session.roomPlacementIssue(framed);
        require(issue && issue->reason == "room-owns-space" && issue->source == room,
                "A framed region over a room was not explained");
        require(session.undo(), "The framed region could not be undone");
    }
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
    // A deck from wall to wall keeps both walls upright under it and sits on both.
    session.reshape(u"inspection-walk", {{-5.70, -.1}, {5.70, -.1}});
    verify(2, 0);
    session.reshape(u"inspection-walk", {{-5.70, -.1}, {4.4, -.1}});
    verify(1, 1);
    session.reshape(u"inspection-walk", {{-2., -.1}, {2.65, -.1}});
    verify(0, 1);
    require(session.undo(), "Cannot undo a support change");
    verify(1, 1);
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
// The two published N6.2.2 exits are route cuts in otherwise closed sides. Check the
// whole open cross-section with a numerical inset at touching edges, in both modes.
void exteriorPassages(const std::filesystem::path& assets) {
    auto doc = LevelDocument::load(assets / "n622-landings.json");
    for (bool cast : {false, true}) {
        for (auto& room : doc.regions) {
            room.envelope->organicContours = cast;
        }
        EditSession session;
        session.replace(doc);
        for (const auto& path : doc.authored.paths) {
            const bool west = path.id == u"lower-walk";
            const auto tip = west ? path.points.front() : path.points.back();
            const organic::Reservation corridor{
                path.id, {tip.x - 1.5, tip.x + 1.5, tip.y - 2.05 + .001, tip.y - .001}};
            for (const auto& room : doc.regions) {
                for (const auto& piece : built(session, room.id).shell) {
                    require(!piece.properties.physical || !geometry::obstructed(piece.outline, corridor),
                            "Physical wall closes " + idText(path.id) +
                                (cast ? " in cast mode" : " in conventional mode"));
                }
            }
        }
    }
}
void castStudies(const std::filesystem::path& assets) {
    EditSession session;
    auto doc = LevelDocument::load(assets / "n622-asymmetric.json");
    auto room = doc.regions.front();
    session.replace(doc);
    const auto initial = built(session, room.id);
    auto plain = doc;
    plain.regions.front().envelope->organicContours = false;
    // Organic is the default: a plain room keeps its choice through a save, an organic one by default.
    require(!LevelDocument::parse(plain.serialize()).regions.front().envelope->organicContours &&
                LevelDocument::parse(doc.serialize()).regions.front().envelope->organicContours,
            "A room's organic contours did not survive a save");
    EditSession baseline;
    baseline.replace(plain);
    const auto& neutral = built(baseline, room.id);
    auto boundaryPiece = [](const Building& building, std::string_view boundary) -> const RoomPiece& {
        auto it = std::ranges::find(building.shell, boundary, &RoomPiece::boundary);
        require(it != building.shell.end(), "Missing " + std::string(boundary));
        return *it;
    };
    require(initial.profiles == neutral.profiles && initial.openings == neutral.openings &&
                initial.roots == neutral.roots,
            "Morphology moved a functional profile, aperture or bearing");
    require(boundaryPiece(initial, "rear") == boundaryPiece(neutral, "rear"), "Unexpected change on rear");
    // Slabs only round their free ends; both load paths are cast.
    for (auto side : {"floor", "roof"}) {
        const auto& shaped = boundaryPiece(initial, side);
        const auto& original = boundaryPiece(neutral, side);
        require(shaped.id == original.id && shaped.walk == original.walk && shaped.role == original.role,
                "Casting moved the walk of the " + std::string(side));
    }
    for (auto side : {"left", "right"}) {
        require(boundaryPiece(initial, side).id == boundaryPiece(neutral, side).id &&
                    boundaryPiece(initial, side).outline.size() > boundaryPiece(neutral, side).outline.size(),
                "Missing casting on the " + std::string(side) + " load path");
    }
    const auto& cast = boundaryPiece(initial, "left");
    const auto& straight = boundaryPiece(neutral, "left");
    const double x = room.bounds.left, floor = room.bounds.bottom, roof = room.bounds.top;
    const double foot = initial.profiles.at("left").back().x;
    // The casting stays out of the functional space (the drawn rectangle): its crown keeps to the
    // corner over it, its foot flares outside the wall.
    require(std::ranges::none_of(
                cast.outline,
                [&](auto p) { return p.x > x + 1e-6 && p.y > roof + 1e-6 && p.y < floor - 1e-6; }) &&
                blocked(initial, {foot - .9, floor - .05}) && !blocked(neutral, {foot - .9, floor - .05}) &&
                !blocked(initial, {x + .06, (floor + roof) * .5}),
            "A casting entered the functional space, or the outer footing or calm middle span is missing");
    auto& lock = room.envelope->boundaries["left"];
    lock.lockedProfile = initial.profiles.at("left");
    lock.lockOrigin = WorldPoint{room.bounds.left, room.bounds.top};
    session.updateRegion(room);
    require(built(session, room.id).shell == initial.shell, "Lock changed the shape of a cast wall");
    // Editing one wall of an automatic shape first adopts that shape, as the inspector does.
    auto shape = effectiveShape(room, doc.authored.seed);
    shape.preset = "custom";
    shape.rightLeanM = -.6;
    shape.rightBowM = .2;
    room.envelope->shape = shape;
    session.updateRegion(room);
    // The locked wall keeps its shape while the opposite wall leans in.
    require(built(session, room.id).profiles.at("right") != initial.profiles.at("right") &&
                boundaryPiece(built(session, room.id), "left").outline == cast.outline,
            "Local inclination or locked face was lost");
    require(session.undo() && built(session, room.id).shell == initial.shell, "Undo lost the original shell");
    room = doc.regions.front();
    room.envelope->organicStrength = .45;
    room.envelope->boundaries["left"].expansionM = .75;
    room.envelope->boundaries["left"].junctionM = .8;
    session.updateRegion(room);
    const auto tuned = built(session, room.id);
    require(boundaryPiece(tuned, "left") != cast && boundaryPiece(tuned, "left") != straight,
            "Local strength, expansion and junction controls failed to change the physical section");
    EditSession reopened;
    reopened.replace(LevelDocument::parse(session.document().serialize()));
    require(reopened.document().regions == session.document().regions &&
                built(reopened, room.id).shell == tuned.shell,
            "Cast settings or geometry lost on reopen");
    room.envelope->organicStrength = 0.;
    session.updateRegion(room);
    require(built(session, room.id).shell == neutral.shell, "Zero strength must preserve the neutral shell");
    room.envelope->organicStrength = 1.;
    room.envelope->boundaries["left"].opening = "absent";
    session.updateRegion(room);
    const auto& open = built(session, room.id);
    require(std::ranges::none_of(open.shell, [](const auto& p) { return p.boundary == "left"; }) &&
                std::ranges::none_of(open.openings, [](const auto& o) { return o.boundary == "left"; }),
            "An absent side retained a wall or an aperture");
    doc.authored.reservations.push_back({u"west-clear", {foot - .85, foot - .72, floor - .15, floor - .05}});
    session.replace(doc);
    auto reach = [](const RoomPiece& piece) { return std::ranges::max(piece.outline, {}, &WorldPoint::x).x; };
    require(blocked(initial, {foot - .74, floor - .08}) &&
                !blocked(built(session, room.id), {foot - .74, floor - .08}) &&
                std::abs(reach(boundaryPiece(built(session, room.id), "left")) - reach(cast)) < 1e-6 &&
                reach(cast) > reach(straight) + .2,
            "A footing restraint failed to preserve the independent upper casting");
    doc = LevelDocument::load(assets / "n622-connected.json");
    session.replace(doc);
    const auto& bay = built(session, u"high-bay");
    const auto& stores = built(session, u"stores");
    require(bay.openings.end() != std::ranges::find(bay.openings, stores.owner, &RoomOpening::peer) &&
                !blocked(bay, {-.4, 1.5}) && !blocked(stores, {-.4, 1.5}),
            "The shared doorway lost its clear opening");
    doc = LevelDocument::load(assets / "n622-landings.json");
    session.replace(doc);
    for (const auto& route : doc.authored.paths) {
        require(*session.walkProfile(route.id) == route.points, "Cast wall moved its platform walk");
        const auto& islands = session.islands().assemblies();
        const auto owner = std::ranges::find_if(islands, [&](const auto& entry) {
            return std::ranges::find(entry.second.input.paths, route.id, &organic::Path::id) !=
                   entry.second.input.paths.end();
        });
        require(owner != islands.end(), "Missing platform assembly");
        const auto& assembly = owner->second;
        const auto& world = *assembly.world;
        const auto decision = std::ranges::find(world.decisions, route.id, &organic::Decision::pathId);
        require(decision != world.decisions.end(), "Missing platform decision");
        const auto selected = std::ranges::find_if(assembly.input.sockets, [&](const auto& socket) {
            return std::ranges::find(decision->anchors, socket.root.id) != decision->anchors.end();
        });
        require(selected != assembly.input.sockets.end() &&
                    std::ranges::none_of(world.parts, [](const auto& part) { return part.kind == "trunk"; }),
                "Multilevel deck lost its selected wall socket: " + idText(route.id));
        require(blocked(built(session, selected->owner), selected->root.position),
                "Socket lies outside the wall");
        // The selected seat grows into the wall below the walk. Force columns with identical
        // inputs to isolate its extra section from the room's independent outline.
        const bool west = selected->inward > 0;
        const auto tip = west ? route.points.front() : route.points.back();
        const WorldPoint heel{tip.x + (west ? .1 : -.1),
                              tip.y + .18 + .18 * (route.points.back().x - route.points.front().x)};
        const auto host = selected->owner;
        require(blocked(built(session, host), heel), "Wall casting did not reach into its platform heel");
        auto settings = doc.settings.at(route.id);
        settings.columnsOnly = true;
        session.configureSurface(route.id, settings);
        require(!blocked(built(session, host), heel) && session.undo(),
                "Released socket retained its cast heel");
    }
    require(!blocked(built(session, u"upper-shop"), {0., -1.52}) &&
                !blocked(built(session, u"lower-shop"), {0., -1.52}),
            "Storeys lost their shared shaft");
}
// Compare the complete topology on the four published documents. Side lights and the
// shared doorway are scanned as occupied polygons across their width, including any glazing.
void matchedRooms(const std::filesystem::path& assets) {
    for (const auto* study : {"n622-asymmetric", "n622-connected", "n622-landings", "n623-switchhouse"}) {
        auto doc = LevelDocument::load(assets / (std::string(study) + ".json"));
        EditSession cast, plain;
        cast.replace(doc);
        for (auto& room : doc.regions) {
            room.envelope->organicContours = false;
        }
        plain.replace(doc);
        bool relief = false;
        for (const auto& room : doc.regions) {
            const auto& a = built(plain, room.id);
            const auto& b = built(cast, room.id);
            // Casting adds nothing but the joints between rooms, after every other piece.
            const auto joints = std::ranges::count(b.shell, std::string_view("joint"), &RoomPiece::boundary);
            require(a.profiles == b.profiles && a.openings == b.openings && a.roots == b.roots &&
                        a.shell.size() + size_t(joints) == b.shell.size() &&
                        std::ranges::all_of(b.shell.end() - joints, b.shell.end(),
                                            [](const RoomPiece& joint) {
                                                return joint.boundary == "joint" &&
                                                       geometry::simple(joint.outline);
                                            }),
                    "Toggle changed topology in " + std::string(study));
            for (size_t i = 0; i < a.shell.size(); ++i) {
                const auto& original = a.shell[i];
                const auto& shaped = b.shell[i];
                require(original.id == shaped.id && original.walk == shaped.walk &&
                            original.properties == shaped.properties,
                        "Casting moved a walk or replaced an owner");
                if (original != shaped) {
                    require((original.role == RoomRole::Bearing || original.role == RoomRole::Floor ||
                             original.role == RoomRole::Roof) &&
                                geometry::simple(shaped.outline),
                            "Invalid casting or altered partition, optical or terrain layer");
                    relief = true;
                }
            }
            for (const auto& opening : b.openings) {
                if (opening.glazed || (opening.boundary != "left" && opening.boundary != "right") ||
                    (opening.peer != u"exterior" &&
                     std::ranges::find(doc.regions, opening.peer, &Region::id) == doc.regions.end())) {
                    continue;
                }
                const organic::Reservation throat{
                    opening.peer,
                    {opening.a.x - .25, opening.a.x + .25, opening.a.y + .001, opening.b.y - .001}};
                for (const auto& neighbour : doc.regions) {
                    for (const auto& piece : built(cast, neighbour.id).shell) {
                        require(!piece.properties.physical || !geometry::obstructed(piece.outline, throat),
                                "Obstructed doorway or window in " + std::string(study));
                    }
                }
            }
        }
        require(relief, "No physical change in " + std::string(study));
        for (const auto& path : doc.authored.paths) {
            require(plain.walkProfile(path.id) && cast.walkProfile(path.id) &&
                        *cast.walkProfile(path.id) == path.points &&
                        *plain.walkProfile(path.id) == path.points,
                    "Room morphology displaced an authored walk");
        }
    }
}
void measureCast(const std::filesystem::path& assets) {
    using Clock = std::chrono::steady_clock;
    std::cout << "study,cast,sample,generation_ms,reshape_ms,changed_sites\n";
    for (const std::string name : {"asymmetric", "vault", "connected", "landings", "switchhouse"}) {
        const bool mixed = name == "switchhouse";
        const auto filename = (mixed ? "n623-" : "n622-") + name + ".json";
        auto doc = LevelDocument::load(assets / filename);
        for (bool cast : {false, true}) {
            for (auto& region : doc.regions) {
                region.envelope->organicContours = cast;
            }
            for (int i = 0; i < (mixed ? 21 : 101); ++i) {
                EditSession session;
                const auto start = Clock::now();
                session.replace(doc);
                const auto ready = Clock::now();
                auto region = doc.regions.back();
                region.bounds.top -= .12;
                session.updateRegion(region);
                const auto done = Clock::now();
                require(building(session, region.id), "Timed edit lost its room");
                std::cout << name << ',' << cast << ',' << i << ','
                          << std::chrono::duration<double, std::milli>(ready - start).count() << ','
                          << std::chrono::duration<double, std::milli>(done - ready).count() << ','
                          << session.stats().architecture.generated << '\n';
            }
        }
    }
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
                 "reshape_changed_sites\n";
    for (auto name : {"hall", "switchhouse"}) {
        auto doc = LevelDocument::load(assets / (std::string("n62-") + name + ".json"));
        for (int sample = 0; sample < 101; ++sample) {
            EditSession session;
            auto start = Clock::now();
            session.replace(doc);
            auto generation = elapsed(start);
            auto region = doc.regions.front();
            region.envelope->organicStrength = .5;
            start = Clock::now();
            session.updateRegion(region);
            const double edit = elapsed(start);
            const auto editStats = session.stats().architecture;
            // Lower the ceiling by 12 cm. This changes a physical envelope in every scene. Owner
            // verification and output stay outside the timer.
            region.bounds.top += .12;
            start = Clock::now();
            session.updateRegion(region);
            const double reshape = elapsed(start);
            require(building(session, region.id), "Benchmark resize lost its building");
            std::cout << name << ',' << sample << ',' << generation << ',' << edit << ','
                      << editStats.generated << ',' << editStats.reused << ',' << reshape << ','
                      << session.stats().architecture.generated << '\n';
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
    if (argc == 3 && std::string_view(argv[2]) == "--bench-contours") {
        measureCast(argv[1]);
        return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--exterior-passages") {
        exteriorPassages(argv[1]);
        std::cout << "Both exterior platform exits are physically clear in both modes.\n";
        return 0;
    }
    matchedRooms(argv[1]);
    exteriorPassages(argv[1]);
    castStudies(argv[1]);
    adjacent(argv[1]);
    layoutsFromGestures(argv[1]);
    otherLayouts(argv[1]);
    historicalRoom(argv[1]);
    framedOverRoom(argv[1]);
    fittedBeside(argv[1]);
    lateralBearings(argv[1]);
    skinHistory(argv[1]);
    std::cout << "Four cast envelope studies, local controls and platform heels verified. Six editable "
                 "layouts, physical openings, support, undo/redo and local identity verified. Direct, "
                 "opposed, curved, pinned and mixed sockets, protected space, skin inheritance and "
                 "visual-only history verified.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
