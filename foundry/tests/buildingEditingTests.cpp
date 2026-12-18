// Building rooms without a window: the shared rectangle rules (edges near the pointer, dragging,
// snapping), the rules of drawing tunnels (snapping, 15 degree steps, width handles, parts under the
// pointer) and the building commands of an EditSession (rooms and tunnels drawn, moved, changed and
// deleted, the style, undo).
//
//   building_editing_tests
#include "editing/boxEditing.hpp"
#include "editing/editSession.hpp"
#include "editing/tunnelEditing.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using prkos::Bounds;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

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
    auto snap = foundry::snapAxis(0, 4.3, false, true, lines, .5, .25);
    require(snap.line == 4.2 && near(snap.correction, -.1), "the nearest line wins");
    snap = foundry::snapAxis(0, 7.3, false, true, lines, .5, .25);
    require(!snap.line && near(snap.correction, .2), "no line in reach snaps to the grid");
    snap = foundry::snapAxis(9.9, 12, true, false, lines, .5, .25);
    require(!snap.line && near(snap.correction, .1), "a line the lower edge may not take is skipped");
    snap = foundry::snapAxis(1.2, 5.2, true, true, lines, .5, .25);
    require(near(snap.correction, -.2) || near(snap.correction, -.6), "a moved box snaps either edge");
    require(foundry::snapAxis(1.3, 5.3, false, false, lines, .5, .25).correction == 0,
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
    require(foundry::constrainDirection({0, 0}, {10, 1.2}, .5) == prkos::WorldPoint{10, 0},
            "a nearly level segment becomes level");
    require(foundry::constrainDirection({2, 1}, {2.3, -4}, .5) == prkos::WorldPoint{2, -4},
            "a nearly upright segment becomes upright");
    const auto slope = foundry::constrainDirection({0, 0}, {3, -3.2}, 0);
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
    auto snap = [&](prkos::WorldPoint at, const prkos::organic::Id& skip = {}) {
        return foundry::snapTunnelPoint(at, .4, .5, doc.buildingTunnels, doc.buildingRooms,
                                        session.buildings(), skip);
    };
    auto snapped = snap({9.8, .1});
    require(snapped.target == TunnelTarget::TunnelEnd && snapped.at == prkos::WorldPoint{10, 0} &&
                snapped.owner == id,
            "a tunnel's end is the strongest target");
    snapped = snap({4.3, .2});
    require(snapped.target == TunnelTarget::Tunnel && near(snapped.at, {4.5, 0}),
            "a tunnel's line is a target, at the grid's nearest point on it");
    require(near(foundry::pointOnSegment({4.3, .2}, {0, 0}, {10, 0}, .5, .1), {4.3, 0}),
            "or the nearest point, where the grid's is out of reach");
    require(snap({4.3, .2}, id).target == TunnelTarget::Grid, "the tunnel being edited is not");
    snapped = snap({23.2, 3.8});
    require(snapped.target == TunnelTarget::RoomFloor && snapped.at == prkos::WorldPoint{23, 4} &&
                snapped.owner == hall,
            "a room's floor is a target, at the grid's x");
    snapped = snap({15.2, 7.4});
    require(snapped.target == TunnelTarget::Grid && snapped.at == prkos::WorldPoint{15, 7.5},
            "else the grid");
    require(foundry::snapTunnelPoint({15.2, 7.4}, .4, 0, doc.buildingTunnels, doc.buildingRooms,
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

    const auto before = session.buildings();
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
const prkos::buildings::Cut* tunnelEntrance(const foundry::EditSession& session,
                                            const prkos::organic::Id& room,
                                            const prkos::organic::Id& tunnel) {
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
} // namespace

int main() {
    try {
        boxRules();
        tunnelRules();
        sessionCommands();
        sessionTunnels();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "building editing: %s\n", error.what());
        return 1;
    }
    return 0;
}
