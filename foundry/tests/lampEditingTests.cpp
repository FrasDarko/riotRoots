// Lamps in rooms without a window: the rules of editing one (what comes and goes with its mounts, balloons
// and contacts, what a hand decided, the part under the pointer, why a change is refused) and the lamp
// commands of an EditSession (hung, changed, tried, deleted with its room, undo), and that nothing is cast
// twice.
//
//   lamp_editing_tests
#include "editing/editSession.hpp"
#include "editing/lampEditing.hpp"
#include "testing/require.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace prkos::lightFixtures;
using namespace foundry;
using prkos::Id;
using prkos::WorldPoint;
using prkos::testing::require;

template <class Operation> bool throws(Operation&& operation) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void parts() {
    Lamp lamp = newLamp(u"hall", {Side::Left, .4}, 7);
    lamp.id = u"lamp-1";
    require(lamp.valid() && lamp.mounts.size() == 1 && lamp.balloons.size() == 1 &&
                lamp.balloons[0].contacts.size() == 2 && lamp.supply == u"m1",
            "a new lamp has a mount and a balloon held twice");
    const auto second = addMount(lamp, {Side::Ceiling, .5}), third = addMount(lamp, {Side::Right, .5});
    require(second == u"m2" && third == u"m3" && lamp.valid(), "mounts have names of their own");

    // What a hand gave to a mount is asked about; the names of the others stay.
    setHolder(lamp, u"c1", second);
    lamp.supply = second;
    require(heldByHand(lamp, second) == std::vector<Id>{u"c1"} && heldByHand(lamp, third).empty(),
            "what a hand gave is known");
    auto given = lamp, turns = lamp;
    removeMount(given, second, third);
    require(given.valid() && given.balloons[0].contacts[0].mount == third && given.supply == third,
            "another mount takes over what was given to the one that goes");
    removeMount(turns, second, std::nullopt);
    require(turns.valid() && !turns.balloons[0].contacts[0].mount && turns.supply == u"m1",
            "or the mounts take turns");
    require(turns.mounts[1].id == third && addMount(turns, {Side::Floor, .5}) == u"m4",
            "the others keep their names, and none is used again beside them");
    require(throws([&] { removeMount(lamp, second, second); }) &&
                throws([&] { removeMount(lamp, u"m9", {}); }),
            "a mount cannot take over from itself");
    addMount(lamp, {Side::Floor, .5});
    require(throws([&] { addMount(lamp, {Side::Floor, .2}); }), "a lamp has at most four mounts");

    setBalloonCount(lamp, 4);
    require(lamp.valid() && lamp.balloons.size() == 4, "balloons are added with names of their own");
    lamp.balloons[2].contacts[0].moveM = {.1, 0};
    require(byHand(lamp.balloons[0]) && !byHand(lamp.balloons[1]) && byHand(lamp.balloons[2]),
            "a balloon changed by hand is known");
    require(lostByHand(lamp, 3) == 0 && lostByHand(lamp, 2) == 1 && lostByHand(lamp, 9) == 0,
            "and so is how many of them would go");
    const auto last = lamp.balloons[3].id;
    removeBalloon(lamp, lamp.balloons[1].id);
    require(lamp.valid() && lamp.balloons.size() == 3 && lamp.balloons[2].id == last,
            "a balloon goes alone, the others keep their names");
    setContactCount(lamp.balloons[2], lamp, 6);
    require(lamp.valid() && lamp.balloons[2].contacts.size() == 6,
            "contacts are added with names of their own");
    setContactCount(lamp.balloons[2], lamp, 0);
    require(lamp.balloons[2].contacts.size() == 1, "a balloon keeps a contact");

    auto places = lamp, holders = lamp;
    resetMoves(places);
    resetHolders(holders);
    require(places.balloons[1].contacts[0].moveM == WorldPoint{} &&
                places.balloons[0].contacts[0].mount == second,
            "the places are reset without the holders");
    require(holders.balloons[1].contacts[0].moveM == WorldPoint{.1, 0} &&
                !holders.balloons[0].contacts[0].mount,
            "the holders are reset without the places");
    const auto copy = copyFor(lamp, u"cellar");
    require(copy.id.empty() && copy.room == u"cellar" && copy.balloons == lamp.balloons &&
                copy.seed == lamp.seed,
            "a copy is the same lamp in another room");
    require(nameOf(u"m2") == "M2" &&
                inWords({LampProblem::Kind::NoWay, u"m2", u"b1"}).starts_with("M2, B1: a branch"),
            "a problem names what it is about");
}

/// Two rooms side by side, a passage between them.
void session() {
    EditSession session;
    session.replace({});
    const auto hall = session.addBuildingRoom({0, 9, -5, 0});
    const auto store = session.addBuildingRoom({9, 16, -5, 0});
    require(throws([&] { session.addLamp(newLamp(u"nowhere", {Side::Left, .4}, 1)); }),
            "a lamp hangs in a room");
    const auto& doc = session.document();

    // Tried first, it is hung as it was tried.
    auto lamp = newLamp(hall, {Side::Ceiling, .4}, 1);
    auto copy = doc;
    lamp.id = copy.allocateId("lamp");
    const auto tried = session.draftLamp(lamp);
    require(tried.lamps.size() == 1 && tried.lamps[0].problems.empty() && doc.fixtures.empty() &&
                tried.buildings[0].fittings.size() == 1 && session.buildings()[0].fittings.empty(),
            "a draft changes nothing");
    const auto id = session.addLamp(lamp);
    require(id == lamp.id && session.lamps().size() == 1 &&
                session.lamps()[0].surfaces == tried.lamps[0].surfaces,
            "what was tried is not cast again");
    lamp = doc.fixtures[0];

    // Only what is cast from is cast again.
    const auto surfaces = session.lamps()[0].surfaces;
    auto casts = session.castRevision();
    lamp.light.colour = {200, 40, 40};
    lamp.light.on = false;
    session.setLamp(lamp);
    require(session.lamps()[0].surfaces == surfaces && session.castRevision() == casts,
            "another colour or power casts nothing");
    session.undo();
    require(doc.fixtures[0].light.on && session.castRevision() == casts, "nor does taking it back");
    lamp = doc.fixtures[0];
    addMount(lamp, {Side::Left, .4});
    session.setLamp(lamp);
    require(session.lamps()[0].surfaces != surfaces && session.castRevision() > casts &&
                session.buildings()[0].fittings[0].surfaces == session.lamps()[0].surfaces,
            "another mount does");
    casts = session.castRevision();

    // The part under the pointer.
    const auto& cast = session.lamps()[0];
    const auto& glass = cast.plan.glass[0];
    require(lampPartAt(lamp, cast, cast.feet[1].at, .1) == LampPart{LampPart::Mount, u"m2"},
            "a foot is a mount");
    require(lampPartAt(lamp, cast, glass.contacts[1].point, .05) == LampPart{LampPart::Contact, u"c2"},
            "a contact is found on the glass");
    require(lampPartAt(lamp, cast, glass.center, .01) == LampPart{LampPart::Balloon, u"b1"},
            "and the balloon in it");
    require(liesOn(cast, glass.center, 0) && liesOn(cast, cast.plan.branches[0].points[1], 0) &&
                !liesOn(cast, {4.5, -.2}, .05),
            "a lamp is picked by its glass and its branches");

    // One gesture is one step, however many changes it makes.
    for (int step = 1; step <= 3; ++step) {
        session.setLamp(dragged(lamp, {LampPart::Balloon, u"b1"}, {.05 * step, 0}), step > 1);
    }
    require(std::abs(doc.fixtures[0].balloons[0].contacts[1].moveM.x - .15) < 1e-9,
            "a balloon moves with its contacts");
    session.undo();
    require(doc.fixtures[0] == lamp, "undo takes a whole gesture back");
    require(dragged(lamp, {LampPart::Contact, u"c1"}, {9, 0}).balloons[0].contacts[0].moveM.x == mostMoveM,
            "no contact goes further than it may");

    // On the passage there is no wall: the reason is told, and where.
    const auto passage = std::ranges::find_if(session.buildings()[0].openings, [](const auto& cut) {
        return cut.opening.kind == prkos::buildings::OpeningKind::Passage;
    });
    require(passage != session.buildings()[0].openings.end(), "the rooms are joined by a passage");
    const auto& hollow = session.buildings()[0].hollows;
    const auto box = std::ranges::find_if(
        hollow, [&](const auto& h) { return std::ranges::find(h.rooms, hall) != h.rooms.end(); });
    const WorldPoint in{passage->box.left, (passage->box.top + passage->box.bottom) / 2};
    const auto bad = withMountAt(lamp, u"m2", placeNear(box->box, in));
    const auto refused = session.draftLamp(bad);
    const auto why = newProblem(cast, refused.lamps[0]);
    require(why && why->kind == LampProblem::Kind::OnOpening && why->mount == u"m2",
            "an opening holds no mount");
    require(std::abs(placeOf(*why, bad, refused.lamps[0]).y - in.y) < .3, "the reason is told where it is");
    session.setLamp(bad); // a level may have it all the same: made so by hand, or by an edit of the room
    require(!newProblem(session.lamps()[0], session.draftLamp(bad).lamps[0]),
            "what was wrong already is no reason");
    session.undo();

    // Under the front edge of the ceiling only the ceiling is meant.
    const double top = box->box.empty() ? 0 : std::ranges::min(box->box, {}, &WorldPoint::y).y;
    require(placeNear(box->box, {4, top + 1.3}, 1.2).side == Side::Ceiling &&
                std::abs(placeNear(box->box, {4, top + 1.3}, 1.2).farM - .1) < 1e-9,
            "the ceiling reaches as far down as it hides the lamp");

    // It moves with its room and goes with it.
    const auto before = session.lamps()[0].feet[0].at;
    session.translateMany({hall, store}, {2, -1});
    const auto after = session.lamps()[0].feet[0].at;
    require(std::abs(after.x - before.x - 2) < 1e-6 && std::abs(after.y - before.y + 1) < 1e-6,
            "a lamp moves with its room");
    session.erase(hall);
    require(doc.fixtures.empty() && session.lamps().empty(), "a room takes its lamps with it");
    session.undo();
    require(doc.fixtures.size() == 1 && session.lamps()[0].problems.empty(), "undo brings both back");
    const auto other = session.addLamp(copyFor(doc.fixtures[0], store));
    session.erase(id);
    require(doc.fixtures.size() == 1 && doc.fixtures[0].id == other &&
                session.buildings()[0].fittings.size() == 1,
            "a lamp goes alone, the other stays");
    require(throws([&] { session.setLamp(lamp); }), "a lamp that is gone cannot be changed");
}
} // namespace

int main() {
    try {
        parts();
        session();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    std::puts("lamp editing: pass");
    return 0;
}
