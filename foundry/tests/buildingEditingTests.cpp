// Building rooms without a window: the shared rectangle rules (edges near the pointer, dragging,
// snapping) and the building commands of an EditSession (draw, move, resize, delete, style, undo).
//
//   building_editing_tests
#include "editing/boxEditing.hpp"
#include "editing/editSession.hpp"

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
} // namespace

int main() {
    try {
        boxRules();
        sessionCommands();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "building editing: %s\n", error.what());
        return 1;
    }
    return 0;
}
