// Building rooms without a window: the shared rectangle rules (edges near the pointer, dragging,
// snapping), the rules of drawing tunnels (snapping, 15 degree steps, width handles, parts under the
// pointer) and platforms (snapping, the slope and the run across kept, parts under the pointer), and the
// building commands of an EditSession (rooms, windows, tunnels and platforms drawn, moved, changed and
// deleted, the style, the material, a draft cast, undo), and buildings set into the terrain whichever came
// first.
//
//   building_editing_tests
#include "editing/boxEditing.hpp"
#include "editing/editSession.hpp"
#include "editing/platformEditing.hpp"
#include "editing/tunnelEditing.hpp"
#include "testing/require.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace {
using prkos::Bounds;

using prkos::testing::require;

bool near(double a, double b) {
    return std::abs(a - b) < 1e-9;
}

void boxRules() {
    const Bounds box{0, 4, 0, 3};
    require(foundry::edgesNear(box, {4.05, 1.5}, .2) == foundry::rightEdge,
            "a point on the right edge picks it");
    require(foundry::edgesNear(box, {-.1, 3.1}, .2) == (foundry::leftEdge | foundry::bottomEdge),
            "a point on a corner picks both edges");
    require(foundry::edgesNear(box, {2, 1.5}, .2) == 0, "a point inside picks no edge");
    require(foundry::edgesNear(box, {9, 1.5}, .2) == 0, "a point far outside picks no edge");

    require(foundry::dragBox(box, 0, {1, 2}) == Bounds{1, 5, 2, 5}, "no edge moves the whole box");
    require(foundry::dragBox(box, foundry::rightEdge, {1, 2}) == Bounds{0, 5, 0, 3},
            "one edge follows its axis");
    require(foundry::dragBox(box, foundry::leftEdge, {6, 0}) == Bounds{4, 6, 0, 3},
            "an edge dragged past the other swaps with it");

    // The nearest line within reach wins; otherwise the moving edge goes to the grid.
    const std::vector<foundry::SnapLine> lines{{4.2}, {4.6}, {10, false, true}};
    auto snap = foundry::snapAxis(0, 4.3, false, true, lines, foundry::AxisGrid{0, .5}, .25);
    require(snap.line == 4.2 && near(snap.correction, -.1), "the nearest line wins");
    snap = foundry::snapAxis(0, 7.3, false, true, lines, foundry::AxisGrid{0, .5}, .25);
    require(!snap.line && near(snap.correction, .2), "no line in reach snaps to the grid");
    snap = foundry::snapAxis(9.9, 12, true, false, lines, foundry::AxisGrid{0, .5}, .25);
    require(!snap.line && near(snap.correction, .1), "a line the lower edge may not take is skipped");
    snap = foundry::snapAxis(1.2, 5.2, true, true, lines, foundry::AxisGrid{0, .5}, .25);
    require(near(snap.correction, -.2) || near(snap.correction, -.6), "a moved box snaps either edge");
    require(foundry::snapAxis(1.3, 5.3, false, false, lines, foundry::AxisGrid{0, .5}, .25).correction == 0,
            "a box with no moving edge on the axis stays");

    // Peers contribute edges only when they come near across the axis.
    std::vector<foundry::SnapLine> found;
    const std::vector<Bounds> peers{{6, 9, 0, 3}, {6, 9, 20, 23}};
    foundry::peerLines(box, peers, true, .5, found);
    require(found.size() == 2 && found[0].at == 6 && found[1].at == 9, "only the peer beside the box counts");
}

bool near(prkos::WorldPoint a, prkos::WorldPoint b) {
    return near(a.x, b.x) && near(a.y, b.y);
}

void tunnelRules() {
    using foundry::TunnelPart;
    using foundry::TunnelTarget;
    // Shift: the nearest 15 degree step, the distance on the grid; level and upright exactly.
    require(foundry::constrainDirection({0, 0}, {10, 1.2}, foundry::SnapGrid::square(.5)) ==
                prkos::WorldPoint{10, 0},
            "a nearly level segment becomes level");
    require(foundry::constrainDirection({2, 1}, {2.3, -4}, foundry::SnapGrid::square(.5)) ==
                prkos::WorldPoint{2, -4},
            "a nearly upright segment becomes upright");
    const auto slope = foundry::constrainDirection({0, 0}, {3, -3.2}, {});
    require(near(slope.x, -slope.y) && near(std::hypot(slope.x, slope.y), std::hypot(3, 3.2)),
            "a steep one takes 45 degrees and keeps its length");
    require(near(foundry::slopeDeg({0, 0}, {-4, -4}), 45) && near(foundry::slopeDeg({0, 0}, {4, 0}), 0),
            "a slope is measured up from the horizontal, either way along");

    // Drawn along its floor the space lies above the line; along its centre, on both sides.
    prkos::buildings::Tunnel tunnel;
    tunnel.id = u"tunnel-1";
    tunnel.points = {{{0, 0}}, {{10, 0}}};
    require(near(foundry::freeSide({0, 0}, {1, 0}), {0, -1}) &&
                near(foundry::freeSide({1, 0}, {0, 0}), {0, -1}),
            "the free side faces up whichever way the line is drawn");
    require(near(foundry::widthHandle(tunnel, 0), {0, -2.4}), "a floor's width handle is on the ceiling");
    require(foundry::widthFromHandle(tunnel, 1, {10, -3.04}, .1) == 3, "the width follows its handle");
    require(foundry::widthFromHandle(tunnel, 1, {10, 4}, .1) == .5, "a width keeps inside its range");
    auto centred = tunnel;
    centred.line = prkos::buildings::TunnelLine::Centre;
    require(near(foundry::widthHandle(centred, 0), {0, -1.2}) &&
                foundry::widthFromHandle(centred, 0, {0, -2}, 0) == 4,
            "a centre line's handle is half the width off it");

    auto part = foundry::tunnelPartAt(tunnel, {.1, -.1}, .2, true);
    require(part && part->kind == TunnelPart::Point && part->index == 0, "a point is picked first");
    part = foundry::tunnelPartAt(tunnel, {10.1, -2.4}, .2, true);
    require(part && part->kind == TunnelPart::Width && part->index == 1, "then a width handle");
    require(!foundry::tunnelPartAt(tunnel, {10.1, -2.4}, .2, false) ||
                foundry::tunnelPartAt(tunnel, {10.1, -2.4}, .2, false)->kind == TunnelPart::Segment,
            "a handle is only picked where handles are shown");
    part = foundry::tunnelPartAt(tunnel, {5, .1}, .2, true);
    require(part && part->kind == TunnelPart::Segment && near(part->at, {5, 0}), "then its line");
    part = foundry::tunnelPartAt(tunnel, {5, -1}, .2, true);
    require(part && part->kind == TunnelPart::Segment && part->index == 0, "then its clear space");
    require(!foundry::tunnelPartAt(tunnel, {5, -3}, .2, true) &&
                !foundry::tunnelPartAt(tunnel, {5, 1}, .2, true),
            "nothing outside it");

    auto inserted = foundry::withPoint(tunnel, 0, {5, 0});
    require(inserted.points.size() == 3 && inserted.points[1].at == prkos::WorldPoint{5, 0} &&
                !inserted.points[1].widthM,
            "an inserted point takes the tunnel's width");
    tunnel.points[1].widthM = 4;
    inserted = foundry::withPoint(tunnel, 0, {5, 0});
    require(inserted.points[1].widthM && near(*inserted.points[1].widthM, 3.2),
            "between widths of their own it takes the width there");

    // Snapping: a tunnel's end before an opening before a tunnel's line before a floor before the grid.
    foundry::EditSession session;
    const auto hall = session.addBuildingRoom({20, 28, 0, 4});
    tunnel.points = {{{0, 0}}, {{10, 0}}};
    const auto id = session.addBuildingTunnel(tunnel);
    const auto& doc = session.document();
    auto snap = [&](prkos::WorldPoint at, const prkos::Id& skip = {}) {
        return foundry::snapTunnelPoint(at, .4, foundry::SnapGrid::square(.5), doc.buildingTunnels,
                                        doc.buildingRooms, session.buildings(), skip);
    };
    auto snapped = snap({9.8, .1});
    require(snapped.target == TunnelTarget::TunnelEnd && snapped.at == prkos::WorldPoint{10, 0} &&
                snapped.owner == id,
            "a tunnel's end is the strongest target");
    snapped = snap({4.3, .2});
    require(snapped.target == TunnelTarget::Tunnel && near(snapped.at, {4.5, 0}),
            "a tunnel's line is a target, at the grid's nearest point on it");
    require(near(foundry::pointOnSegment({4.3, .2}, {0, 0}, {10, 0}, foundry::SnapGrid::square(.5), .1),
                 {4.3, 0}),
            "or the nearest point, where the grid's is out of reach");
    require(snap({4.3, .2}, id).target == TunnelTarget::Grid, "the tunnel being edited is not");
    snapped = snap({23.2, 3.8});
    require(snapped.target == TunnelTarget::RoomFloor && snapped.at == prkos::WorldPoint{23, 4} &&
                snapped.owner == hall,
            "a room's floor is a target, at the grid's x");
    snapped = snap({15.2, 7.4});
    require(snapped.target == TunnelTarget::Grid && snapped.at == prkos::WorldPoint{15, 7.5},
            "else the grid");
    require(foundry::snapTunnelPoint({15.2, 7.4}, .4, {}, doc.buildingTunnels, doc.buildingRooms,
                                     session.buildings())
                    .target == TunnelTarget::Free,
            "without a grid nothing else snaps");
    // A tunnel into the room's left wall gets an entrance there: a target, at the middle of its foot.
    tunnel.points = {{{12, 4}}, {{20, 4}}};
    tunnel.points[1].widthM.reset();
    session.addBuildingTunnel(tunnel);
    const prkos::buildings::Cut* entrance = nullptr;
    for (const auto& building : session.buildings()) {
        for (const auto& cut : building.openings) {
            if (cut.opening.room == hall && !cut.opening.closed) {
                entrance = &cut;
            }
        }
    }
    require(entrance != nullptr, "a tunnel into a room opens its wall");
    const auto& b = entrance->box;
    snapped = snap({b.left - .2, (b.top + b.bottom) / 2});
    require(snapped.target == TunnelTarget::Opening && snapped.owner == hall &&
                near(snapped.at, {(b.left + b.right) / 2, b.bottom}),
            "an opening is a target, at the middle of its foot");
}

void sessionCommands() {
    foundry::EditSession session;
    require(session.buildings().empty(), "an empty level casts nothing");

    const auto hall = session.addBuildingRoom({0, 8, 0, 4});
    const auto upper = session.addBuildingRoom({0, 8, -3, 0});
    require(session.document().buildingRooms.size() == 2, "drawing adds rooms");
    require(session.buildings().size() == 1 && session.buildings()[0].rooms.size() == 2,
            "stacked rooms cast one building");
    bool refused = false;
    try {
        session.addBuildingRoom({0, 0, 0, 4});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && session.document().buildingRooms.size() == 2, "a room without width is refused");

    session.setBuildingRoom(upper, {20, 26, -3, 0});
    require(session.buildings().size() == 2, "a room moved away casts its own building");
    session.translate(upper, {-20, 0});
    require(session.document().buildingRooms[1].bounds == Bounds{0, 6, -3, 0}, "a room moves by a delta");
    require(session.buildings().size() == 1, "moved back, it joins the hall again");

    // How many live in a room is only the level's: nothing is cast otherwise.
    const auto before = session.buildings();
    const auto living = [&] { return session.document().buildingRooms[1].inhabitants; };
    session.setBuildingRoomInhabitants(upper, 12);
    require(living() == 12 && !session.document().buildingRooms[0].inhabitants, "one room has its number");
    require(session.buildings() == before, "and is built as before");
    const auto file = std::filesystem::temp_directory_path() / "foundry-inhabitants.json";
    session.document().save(file);
    const auto read = prkos::LevelDocument::load(file);
    std::filesystem::remove(file);
    require(read.buildingRooms == session.document().buildingRooms, "a level keeps it");
    for (const int wrong : {-1, prkos::buildings::mostInhabitants + 1}) {
        refused = false;
        try {
            session.setBuildingRoomInhabitants(upper, wrong);
        } catch (const std::invalid_argument&) {
            refused = true;
        }
        require(refused && living() == 12, "a number no room can have is refused");
    }
    session.setBuildingRoomInhabitants(upper, std::nullopt);
    require(!living() && session.undo() && living() == 12 && session.undo() && !living(),
            "it can be left unsaid, and each is one step");

    auto style = session.document().buildingStyle;
    style.wallM = .8;
    session.setBuildingStyle(style);
    style.wallM = .9;
    session.setBuildingStyle(style, true);
    require(session.document().buildingStyle.wallM == .9 && session.buildings() != before,
            "a style change casts again");
    require(session.undo() && session.document().buildingStyle.wallM == .5 && session.buildings() == before,
            "an amended style gesture undoes in one step");
    style.wallM = 5;
    refused = false;
    try {
        session.setBuildingStyle(style);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a style outside its range is refused");

    // The material is only how the buildings look.
    const auto* cast = session.buildings().data();
    auto material = session.document().buildingMaterial;
    material.palette = 2;
    session.setBuildingMaterial(material);
    material.patchM = 4;
    session.setBuildingMaterial(material, true);
    require(session.document().buildingMaterial == material && session.buildings().data() == cast,
            "a change of the material casts nothing again");
    require(session.undo() && session.document().buildingMaterial == prkos::buildings::Material{},
            "an amended material gesture undoes in one step");
    material.patchM = 100;
    refused = false;
    try {
        session.setBuildingMaterial(material);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && session.document().buildingMaterial == prkos::buildings::Material{},
            "a material outside its range is refused");

    session.erase(hall);
    require(session.document().buildingRooms.size() == 1 && session.buildings().size() == 1,
            "a deleted room leaves the rest");
    require(session.undo() && session.document().buildingRooms.size() == 2, "undo restores a deleted room");
    require(session.redo() && session.document().buildingRooms.size() == 1, "redo deletes it again");
    session.undo();
    session.undo(); // the move back
    require(session.document().buildingRooms[1].bounds == Bounds{20, 26, -3, 0} &&
                session.buildings().size() == 2,
            "undo moves a room back and casts again");
}
// The entrance from tunnel `tunnel` into room `room` as cast, if there is one.
const prkos::buildings::Cut* tunnelEntrance(const foundry::EditSession& session, const prkos::Id& room,
                                            const prkos::Id& tunnel) {
    for (const auto& building : session.buildings()) {
        for (const auto& cut : building.openings) {
            if (cut.opening.room == room && cut.opening.other == tunnel) {
                return &cut;
            }
        }
    }
    return nullptr;
}

void sessionTunnels() {
    foundry::EditSession session;
    const auto hall = session.addBuildingRoom({0, 8, 0, 4});
    // A corridor along the hall's floor, from the left into its left wall.
    prkos::buildings::Tunnel drawn;
    drawn.points = {{{-10, 4}}, {{0, 4}}};
    const auto tunnel = session.addBuildingTunnel(drawn);
    require(session.document().buildingTunnels.size() == 1 &&
                session.document().buildingTunnels[0].id == tunnel && !tunnel.empty() && tunnel != hall,
            "drawing adds a tunnel with an identifier of its own");
    require(session.buildings().size() == 1 && session.buildings()[0].tunnels.size() == 1,
            "a tunnel into a room is cast with its building");
    const auto* entrance = tunnelEntrance(session, hall, tunnel);
    require(entrance && entrance->proposed && entrance->opening.wall == prkos::buildings::Wall::Left,
            "a tunnel into a room's wall gets an entrance there");

    bool refused = false;
    try {
        prkos::buildings::Tunnel point;
        point.points = {{{3, 3}}};
        session.addBuildingTunnel(point);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && session.document().buildingTunnels.size() == 1, "a tunnel of one point is refused");

    // The designer moves the entrance; when the tunnel moves, the entrance follows it again.
    auto moved = entrance->opening;
    moved.at = .5;
    session.setBuildingOpening(moved);
    require(*tunnelEntrance(session, hall, tunnel)->opening.at == .5,
            "an entrance from a tunnel can be moved");
    auto lower = session.document().buildingTunnels[0];
    lower.clearWidthM = 2;
    session.setBuildingTunnel(lower);
    require(session.document().buildingOpenings[0].at == .5, "a width change keeps where the entrance is");
    lower.points = {{{-10, 3.5}}, {{0, 3.5}}};
    session.setBuildingTunnel(lower);
    require(session.document().buildingOpenings.size() == 1 && !session.document().buildingOpenings[0].at,
            "a moved tunnel's entrance goes where it passes again");
    require(session.undo() && session.document().buildingOpenings[0].at == .5 &&
                session.document().buildingTunnels[0].points[0].at == prkos::WorldPoint{-10, 4},
            "undo moves the tunnel and its entrance back");
    refused = false;
    try {
        auto unknown = lower;
        unknown.id = u"tunnel-99";
        session.setBuildingTunnel(unknown);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "an unknown tunnel is refused");

    // Moved by a delta with the selection, and deleted with the decisions made for it.
    session.translate(tunnel, {0, -1});
    require(session.document().buildingTunnels[0].points[1].at == prkos::WorldPoint{0, 3} &&
                !session.document().buildingOpenings[0].at,
            "a tunnel moves by a delta, and its entrance with it");
    session.erase(tunnel);
    require(session.document().buildingTunnels.empty() && session.document().buildingOpenings.empty() &&
                session.buildings()[0].tunnels.empty() && session.document().buildingRooms.size() == 1,
            "a deleted tunnel takes its entrance decisions and leaves the room");
    require(session.undo() && session.document().buildingTunnels.size() == 1 &&
                session.document().buildingOpenings.size() == 1,
            "undo restores a deleted tunnel");
}

void platformRules() {
    using foundry::PlatformTarget;
    using prkos::WorldPoint;
    prkos::buildings::Platform deck;
    deck.id = u"platform-1";
    deck.points = {{10, -2}, {16, -2}};
    prkos::buildings::Tunnel corridor;
    corridor.id = u"tunnel-1";
    corridor.points = {{{-10, 4}}, {{-2, 4}}};
    prkos::buildings::Tunnel tube;
    tube.id = u"tunnel-2";
    tube.line = prkos::buildings::TunnelLine::Centre;
    tube.clearWidthM = 2;
    tube.points = {{{30, 3}}, {{40, 3}}};
    const std::vector<prkos::buildings::Platform> platforms{deck};
    const std::vector<prkos::buildings::Tunnel> tunnels{corridor, tube};
    const std::vector<prkos::buildings::Room> rooms{{u"room-1", {0, 8, 0, 4}}};
    const std::vector<prkos::Path> ground{{u"rock", {{-20, 10}, {20, 10}}}};
    auto snap = [&](WorldPoint p, const prkos::Id& skip = {}) {
        return foundry::snapPlatformPoint(p, .4, foundry::SnapGrid::square(.5), platforms, tunnels, rooms,
                                          ground, skip);
    };
    auto found = snap({16.1, -1.8});
    require(found.target == PlatformTarget::PlatformEnd && found.at == WorldPoint{16, -2} &&
                found.owner == deck.id,
            "a platform's end is the strongest target");
    found = snap({-2.2, 3.9});
    require(found.target == PlatformTarget::TunnelFloor && found.at == WorldPoint{-2, 4},
            "a floor line tunnel's end is its floor");
    found = snap({40.1, 4.1});
    require(found.target == PlatformTarget::TunnelFloor && found.at == WorldPoint{40, 4},
            "under a centre line tunnel's end lies its floor");
    found = snap({13.1, -1.85});
    require(found.target == PlatformTarget::Platform && near(found.at.x, 13) && near(found.at.y, -2),
            "a platform's top, at the grid along it");
    require(snap({13.1, -1.85}, deck.id).target == PlatformTarget::Grid,
            "the platform being edited is skipped");
    found = snap({3.1, 4.2});
    require(found.target == PlatformTarget::RoomFloor && found.at == WorldPoint{3, 4}, "a room's floor");
    found = snap({5.2, 9.9});
    require(found.target == PlatformTarget::Ground && near(found.at.x, 5) && near(found.at.y, 10),
            "a walking line of the ground");
    found = snap({-30.2, -7.1});
    require(found.target == PlatformTarget::Grid && found.at == WorldPoint{-30, -7}, "else the grid");

    // The slope and the run across are kept while a point is placed or moved.
    const double steepest = std::tan(prkos::buildings::platformSlopeDeg * std::numbers::pi / 180);
    prkos::buildings::Platform drawing;
    drawing.points = {{0, 0}};
    auto kept = foundry::keepPlatformPoint(drawing, 1, {.5, -5});
    require(near(kept.x, .5) && near(kept.y, -.5 * steepest), "a first segment is no steeper than allowed");
    kept = foundry::keepPlatformPoint(drawing, 1, {-2, 1});
    require(kept == WorldPoint{-2, 1}, "a first segment may run either way");
    kept = foundry::keepPlatformPoint(drawing, 1, {0, -3});
    require(near(kept.x, prkos::minimumPointSpacingM), "one straight up leans right");
    drawing.points = {{0, 0}, {4, 0}};
    kept = foundry::keepPlatformPoint(drawing, 2, {3, 0});
    require(near(kept.x, 4 + prkos::minimumPointSpacingM), "a new point goes on the way it runs");
    prkos::buildings::Platform three;
    three.points = {{8, 0}, {4, 0}, {0, 0}};
    kept = foundry::keepPlatformPoint(three, 1, {-1, 0});
    require(near(kept.x, prkos::minimumPointSpacingM), "a moved point stays between its neighbours");
    kept = foundry::keepPlatformPoint(three, 1, {4, -20});
    require(near(kept.y, -4 * steepest), "and no segment to them is too steep");
    auto moved = three;
    moved.points[1] = foundry::keepPlatformPoint(three, 1, {9, 30});
    require(moved.valid(), "a kept point leaves a platform the generator casts");

    // Parts under the pointer, and a point inserted.
    auto part = foundry::platformPartAt(deck, {10.1, -2.1}, .2);
    require(part && part->kind == foundry::PlatformPart::Point && part->index == 0, "a point");
    part = foundry::platformPartAt(deck, {13, -2.1}, .2);
    require(part && part->kind == foundry::PlatformPart::Segment && near(part->at.x, 13), "its top");
    part = foundry::platformPartAt(deck, {13, -1.7}, .2);
    require(part && part->kind == foundry::PlatformPart::Segment, "the slab under its top");
    require(!foundry::platformPartAt(deck, {13, -1}, .2), "nothing below the slab");
    const auto inserted = foundry::withPlatformPoint(deck, 0, {13, -2});
    require(inserted.points.size() == 3 && inserted.points[1] == WorldPoint{13, -2} && inserted.valid(),
            "a point inserted on a segment");
}

// The supports and unsupported places cast for `platform`.
std::pair<size_t, size_t> supportsOf(const std::vector<prkos::buildings::Building>& cast,
                                     const prkos::Id& platform) {
    size_t supports = 0, missing = 0;
    for (const auto& building : cast) {
        for (const auto& s : building.supports) {
            supports += s.platform == platform;
        }
        for (const auto& u : building.unsupported) {
            missing += u.platform == platform;
        }
    }
    return {supports, missing};
}

void sessionPlatforms() {
    foundry::EditSession session;
    const auto hall = session.addBuildingRoom({0, 8, -4, 0});
    // A slab in the air, far from the hall: nothing to stand on.
    prkos::buildings::Platform drawn;
    drawn.points = {{30, -2}, {40, -2}};
    const auto platform = session.addBuildingPlatform(drawn);
    const auto& doc = session.document();
    require(doc.buildingPlatforms.size() == 1 && doc.buildingPlatforms[0].id == platform && platform != hall,
            "drawing adds a platform with an identifier of its own");
    require(session.buildings().size() == 2, "a platform on its own is a building of its own");
    require(supportsOf(session.buildings(), platform).second > 0,
            "a platform nothing carries is marked where it needs a support");

    bool refused = false;
    try {
        auto steep = drawn;
        steep.points = {{0, 0}, {1, -5}};
        session.addBuildingPlatform(steep);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && doc.buildingPlatforms.size() == 1, "a segment steeper than allowed is refused");

    // Its supports switched off in one undo step; a gesture amended stays one step.
    auto none = doc.buildingPlatforms[0];
    none.supports = prkos::buildings::SupportMode::None;
    session.setBuildingPlatform(none);
    require(supportsOf(session.buildings(), platform) == std::pair<size_t, size_t>{0, 0},
            "None places no supports and marks nothing");
    auto thick = none;
    thick.thicknessM = .6;
    session.setBuildingPlatform(thick);
    thick.thicknessM = .8;
    session.setBuildingPlatform(thick, true);
    require(session.undo() && doc.buildingPlatforms[0].thicknessM == .4,
            "an amended gesture undoes in one step");
    require(session.undo() && doc.buildingPlatforms[0].supports == prkos::buildings::SupportMode::Auto,
            "undo restores the supports");
    refused = false;
    try {
        auto unknown = none;
        unknown.id = u"platform-99";
        session.setBuildingPlatform(unknown);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "an unknown platform is refused");

    // Out of the hall's wall, it is cast with the hall.
    auto joined = doc.buildingPlatforms[0];
    joined.points = {{8, -2}, {14, -2}};
    session.setBuildingPlatform(joined);
    require(session.buildings().size() == 1 && session.buildings()[0].platforms.size() == 1,
            "a platform out of a room joins its building");
    require(supportsOf(session.buildings(), platform) == std::pair<size_t, size_t>{1, 0} &&
                session.buildings()[0].supports[0].layout == prkos::buildings::SupportLayout::Cantilever &&
                !session.buildings()[0].supports[0].surface.empty(),
            "out of a room's wall it is a cantilever, its support in depth");
    const auto draft = session
                           .draftBuildings(doc.buildingRooms, doc.buildingOpenings, doc.buildingTunnels,
                                           doc.buildingPlatforms)
                           .buildings;
    require(draft.size() == 1 && draft[0].supports.size() == 1 && draft[0].supports[0].surface.empty() &&
                draft[0].supports[0].outline == session.buildings()[0].supports[0].outline,
            "a draft has the same supports, in outline");
    session.translate(platform, {0, -1});
    require(doc.buildingPlatforms[0].points[1] == prkos::WorldPoint{14, -3}, "a platform moves by a delta");
    session.erase(platform);
    require(doc.buildingPlatforms.empty() && session.buildings().size() == 1 &&
                session.buildings()[0].platforms.empty(),
            "a deleted platform leaves the room");
    require(session.undo() && doc.buildingPlatforms.size() == 1, "undo restores a deleted platform");
}

void sessionSupportUndo() {
    // A ledge out of a tall room over a lower one, whose roof takes the lower rib: the lower room moved
    // away and Undo derive the support again as it was, with nothing left from where the room stood.
    foundry::EditSession session;
    session.addBuildingRoom({-10, 0, -9, 0});
    const auto low = session.addBuildingRoom({0, 7, -3.6, 0});
    prkos::buildings::Platform drawn;
    drawn.points = {{.25, -9}, {6.25, -9}, {13.25, -10}};
    session.addBuildingPlatform(drawn);
    const auto supports = [&] {
        std::vector<prkos::buildings::Support> all;
        for (const auto& building : session.buildings()) {
            all.insert(all.end(), building.supports.begin(), building.supports.end());
        }
        return all;
    };
    const auto before = supports();
    require(before.size() == 1, "the ledge has its support");
    session.setBuildingRoom(low, {12, 19, -3.6, 0});
    require(supports() != before, "the lower room moved away, the support is derived again");
    require(session.undo() && supports() == before, "undo derives the support as it was");
}

void sessionWindows() {
    foundry::EditSession session;
    const auto hall = session.addBuildingRoom({0, 10, -6, 0});
    session.setBuildingWindows(hall, {{{2, 5, -5, -2}, .8}});
    const auto& doc = session.document();
    require(doc.buildingRooms[0].windows.size() == 1 && session.buildings()[0].windows.size() == 1,
            "a window is authored with its room and cast with its building");
    session.setBuildingRoom(hall, {10, 20, -6, 0});
    require(doc.buildingRooms[0].windows[0].bounds == prkos::Bounds{12, 15, -5, -2},
            "a moved room takes its windows with it");
    session.setBuildingRoom(hall, {10, 22, -6, 0});
    require(doc.buildingRooms[0].windows[0].bounds == prkos::Bounds{12, 15, -5, -2},
            "a resized room leaves its windows where they are");
    session.translate(hall, {-10, 0});
    require(doc.buildingRooms[0].windows[0].bounds == prkos::Bounds{2, 5, -5, -2},
            "a room moved by a delta takes its windows with it");
    require(session.undo() && doc.buildingRooms[0].windows[0].bounds == prkos::Bounds{12, 15, -5, -2},
            "undo moves the windows back with the room");
    bool refused = false;
    try {
        session.setBuildingWindows(hall, {{{2, 2, -5, -2}, .8}});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && doc.buildingRooms[0].windows.size() == 1, "a window without width is refused");
    session.setBuildingWindows(hall, {});
    require(doc.buildingRooms[0].windows.empty() && session.undo() &&
                doc.buildingRooms[0].windows.size() == 1,
            "windows removed, and back with undo");

    // A change to a value keeps the rectangle; what is cast follows it, and only while a slider is held is it
    // one step with the change before.
    using namespace prkos::buildings;
    auto mosaic = windowOf(WindowKind::Mosaic, {10, 22, -6, 0});
    session.setBuildingWindows(hall, {mosaic});
    const auto first = session.buildings()[0].windows[0].frames;
    require(first.size() > 3, "a mosaic is cast with its room");
    mosaic.gapM = .3;
    session.setBuildingWindows(hall, {mosaic});
    mosaic.gapM = .4;
    session.setBuildingWindows(hall, {mosaic}, true);
    require(session.buildings()[0].windows[0].frames != first && session.undo() &&
                session.buildings()[0].windows[0].frames == first &&
                doc.buildingRooms[0].windows[0].gapM < .2,
            "undo takes a whole slider gesture back, and the same mosaic comes again");

    // A draft shows the windows the edit will leave.
    auto rooms = doc.buildingRooms;
    rooms[0].windows[0].seed = 31;
    const auto draft =
        session.draftBuildings(rooms, doc.buildingOpenings, doc.buildingTunnels, doc.buildingPlatforms)
            .buildings;
    session.setBuildingWindows(hall, rooms[0].windows);
    require(draft[0].windows == session.buildings()[0].windows, "a draft's windows are the final ones");

    // A tunnel's windows: set the same way, carried by a move of the whole tunnel, left by a bend.
    Tunnel bore{{}, {{{40, 0}}, {{50, 0}}}};
    const auto tunnel = session.addBuildingTunnel(bore);
    session.setBuildingWindows(tunnel, {windowOf(WindowKind::Vent, {42, 48, -2.4, 0})});
    auto moved = doc.buildingTunnels[0];
    for (auto& point : moved.points) {
        point.at.x += 5;
    }
    session.setBuildingTunnel(moved);
    require(doc.buildingTunnels[0].windows[0].bounds == prkos::Bounds{47, 53, -2.4, 0},
            "a tunnel moved as a whole takes its windows with it");
    moved = doc.buildingTunnels[0];
    moved.points[1].at.x += 5;
    session.setBuildingTunnel(moved);
    require(doc.buildingTunnels[0].windows[0].bounds == prkos::Bounds{47, 53, -2.4, 0},
            "a tunnel drawn longer leaves them where they are");
    session.translate(tunnel, {-5, 1});
    require(doc.buildingTunnels[0].windows[0].bounds == prkos::Bounds{42, 48, -1.4, 1},
            "a tunnel moved by a delta takes them along");
    require(foundry::spaceOf(bore) == prkos::Bounds{40, 50, -bore.clearWidthM, 0},
            "the space of a level tunnel is its clear height over its floor");
    refused = false;
    try {
        session.setBuildingWindows(u"nobody", {});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "only a room or a tunnel has windows");
}
} // namespace

void sessionFootUndo() {
    // A slab standing on another beside that one's free end: its column widens into the lower slab's top,
    // with no ribs along it. The lower slab drawn shorter moves the foot in with its end; Undo and Redo
    // derive each foot again as it was.
    foundry::EditSession session;
    session.addBuildingRoom({0, 8, -34, 0});
    prkos::buildings::Platform lower, upper;
    lower.points = {{8, -13.5}, {25, -15}};
    upper.points = {{14, -18.5}, {35.5, -20.5}};
    session.addBuildingPlatform(lower);
    const auto carried = session.addBuildingPlatform(upper);
    const auto column = [&] {
        for (const auto& building : session.buildings()) {
            for (const auto& support : building.supports) {
                if (support.platform == carried) {
                    return support;
                }
            }
        }
        throw std::runtime_error("the upper slab has no support");
    };
    const auto onlyTrunk = [](const prkos::buildings::Support& support) {
        size_t fromFoot = 0;
        for (const auto& rib : support.graph.edges) {
            fromFoot += rib.from == 0;
        }
        return support.layout == prkos::buildings::SupportLayout::Column && support.standsOn &&
               support.graph.feet.size() == 1 && fromFoot == 1;
    };
    const auto before = column();
    require(onlyTrunk(before), "a slab over another stands on it, with no ribs along the lower slab");
    auto shorter = session.document().buildingPlatforms[0];
    shorter.points = {{8, -13.5}, {24.8, -13.5 - 1.5 * 16.8 / 17}};
    session.setBuildingPlatform(shorter);
    const auto after = column();
    require(onlyTrunk(after) && after.graph.nodes[0].x < before.graph.nodes[0].x - .05 &&
                after.graph.feet[0].surface.back().x < 24.8,
            "the lower slab drawn shorter, the foot moves in with its end");
    require(session.undo() && column() == before, "undo derives the foot as it was");
    require(session.redo() && column() == after, "redo derives the shorter slab's foot again");
}

// A cliff with a cave in it, its foot on the ground to the right: solid rock, a single wall.
prkos::TerrainBrief cliff(double edge = 44) {
    prkos::TerrainBrief brief;
    brief.seed = 11;
    brief.groundY = 22;
    brief.curves = {{u"cliff", {{0, 4}, {14, 3.75}, {30, 4.25}, {edge, 4}}},
                    {u"cave", {{8, 12}, {15, 12.25}, {22, 12}}},
                    {u"ground", {{edge, 21.5}, {70, 21.5}, {96, 21.5}}}};
    brief.setParameter("arches", 0);
    brief.setParameter("legs", 0);
    brief.setParameter("holeDensity", 0);
    brief.setParameter("undercut", .3);
    for (const auto* curve : {u"cliff", u"cave"}) {
        brief.setCurveParameter(curve, "holes", 0);
        brief.setCurveParameter(curve, "arches", 0);
        brief.setCurveParameter(curve, "legs", 0);
    }
    brief.setCurveParameter(u"cliff", "tiers", 0);
    return brief;
}
// A hall partly in the cliff, a lower room under it, a tunnel down from the cave (4 m clear at its bend) and
// one between the rooms, and a 12 m ledge out of the cliff's top over the hall.
void drawBuildings(foundry::EditSession& session) {
    session.addBuildingRoom({28, 36, 17.5, 21.5});
    session.addBuildingRoom({40, 52, 9, 21.5});
    prkos::buildings::Tunnel descent{{}, {{{18, 12}}, {{22, 12}, 4.}, {{28.25, 21.5}}}};
    descent.clearWidthM = 3;
    session.addBuildingTunnel(descent);
    prkos::buildings::Tunnel passage{{}, {{{35.75, 21.5}}, {{40.25, 21.5}}}};
    passage.clearWidthM = 3;
    session.addBuildingTunnel(passage);
    prkos::buildings::Platform ledge;
    ledge.points = {{40, 4}, {52, 4}};
    session.addBuildingPlatform(ledge);
}
// The buildings as cast, but for the revision of the rock their supports were made with, which counts the
// rocks a session has seen.
std::vector<prkos::buildings::Building> cast(const foundry::EditSession& session) {
    auto buildings = session.buildings();
    for (auto& building : buildings) {
        for (auto& support : building.supports) {
            support.rockRevision = 0;
        }
    }
    return buildings;
}
bool sameGround(const foundry::EditSession& a, const foundry::EditSession& b) {
    return a.builtGround().walks == b.builtGround().walks && a.builtGround().taken == b.builtGround().taken;
}

void sessionTerrainOrder() {
    // The rock first, then the buildings; the buildings first, then the rock: the same.
    foundry::EditSession rockFirst, buildingsFirst;
    rockFirst.setTerrain(cliff());
    drawBuildings(rockFirst);
    drawBuildings(buildingsFirst);
    const auto bare = cast(buildingsFirst);
    buildingsFirst.setTerrain(cliff());
    const auto set = cast(rockFirst);
    require(set == cast(buildingsFirst) && sameGround(rockFirst, buildingsFirst),
            "rock then buildings, or buildings then rock: the same cast, cut, supports and collision");
    require(set != bare, "the rock changes the cast: what is cut, the ends of the tunnels, the supports");
    const auto& rooms = set[0];
    require(rooms.masksTerrain && rooms.rooms.size() == 2 && rooms.tunnels.size() == 2,
            "the rooms and tunnels are one building, set into the rock");
    const auto& ground = rockFirst.builtGround();
    const auto& rock = *rockFirst.terrain();
    require(rock.solid({32, 19.5}) && !ground.solid({32, 19.5}) && ground.solid({32, 23}),
            "inside the lower room the rock is taken; under its floor it stays");
    require(std::ranges::any_of(ground.walks, [](const prkos::Path& w) { return w.id == u"room-1"; }),
            "the lower room's floor is walked on");
    size_t supports = 0;
    for (const auto& building : set) {
        supports += building.supports.size();
    }
    require(supports >= 1, "the ledge has a support");
    // The rock covers the edge of what is taken only where it lies against it: not along the ledge's top.
    const auto& top = set.back().cut;
    require(!top.empty() && top[0].covered &&
                std::ranges::none_of(*top[0].covered,
                                     [](const std::vector<prkos::WorldPoint>& line) {
                                         return std::ranges::all_of(
                                             line, [](prkos::WorldPoint p) { return p.y < 4.1; });
                                     }),
            "no contact along the ledge's top");

    // The lower room moved out of the rock, and deleted: the rock comes back; Undo gives the same again.
    const auto before = cast(rockFirst);
    rockFirst.setBuildingRoom(u"room-1", {60, 68, 17.5, 21.5});
    require(rockFirst.builtGround().solid({32, 19.5}) && cast(rockFirst) != before,
            "the room moved away, the rock where it stood is whole again");
    require(rockFirst.undo() && cast(rockFirst) == before && sameGround(rockFirst, buildingsFirst),
            "undo sets it into the rock again as it was");
    rockFirst.erase(u"room-1");
    require(rockFirst.builtGround().solid({32, 19.5}), "the room deleted, the rock is whole again");
    require(rockFirst.undo() && cast(rockFirst) == before && sameGround(rockFirst, buildingsFirst),
            "undo brings the room back into the rock as it was");
    require(rockFirst.redo() && rockFirst.undo() && cast(rockFirst) == before, "redo and undo again");

    // The cliff under the ledge changed: its support is derived again; Undo gives it back.
    const auto ledge = [](const foundry::EditSession& session) {
        for (const auto& building : session.buildings()) {
            for (const auto& support : building.supports) {
                if (!support.platform.empty()) {
                    return support.outline;
                }
            }
        }
        return std::vector<prkos::Ring>{};
    };
    const auto anchored = ledge(rockFirst);
    rockFirst.setTerrain(cliff(46));
    require(ledge(rockFirst) != anchored, "the cliff under the ledge moved out, its support changes");
    require(rockFirst.undo() && ledge(rockFirst) == anchored && cast(rockFirst) == before,
            "undo gives the cliff and the support back");

    // Saved and loaded: the same.
    const auto file = std::filesystem::temp_directory_path() / "foundry-set-in-rock.json";
    rockFirst.document().save(file);
    foundry::EditSession loaded;
    loaded.replace(prkos::LevelDocument::load(file));
    std::filesystem::remove(file);
    require(cast(loaded) == before && sameGround(loaded, rockFirst), "a reloaded level casts the same");
}

// A room on the flat ground past the last terrain line opens onto it on both sides, as on another building's
// roof, and follows the terrain.
void sessionGroundEntrances() {
    foundry::EditSession session;
    session.setTerrain(cliff());
    session.addBuildingRoom({100, 106, 18, 22});
    const auto open = [&] {
        return std::ranges::count_if(session.buildings().at(0).openings, [](const auto& c) {
            return c.proposed && !c.opening.closed &&
                   c.opening.kind == prkos::buildings::OpeningKind::Entrance;
        });
    };
    require(open() == 2, "a room put on the ground has an entrance on either side");
    session.setTerrain(std::nullopt);
    require(open() == 0, "without the terrain it has none");
    require(session.undo() && open() == 2, "undo brings the ground and the entrances back");
}

int main() {
    try {
        boxRules();
        tunnelRules();
        platformRules();
        sessionCommands();
        sessionTunnels();
        sessionPlatforms();
        sessionSupportUndo();
        sessionFootUndo();
        sessionWindows();
        sessionTerrainOrder();
        sessionGroundEntrances();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "building editing: %s\n", error.what());
        return 1;
    }
    return 0;
}
