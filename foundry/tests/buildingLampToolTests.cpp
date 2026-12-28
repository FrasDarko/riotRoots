// Interface test of the Building tool's Lamp mode and the inspector's lamp section: a lamp hung on a wall, a
// mount added on the ceiling, mounts and contacts dragged, a mount refused on a passage, contacts given to a
// mount and asked about when it goes, balloons, light and seed changed, a copy in another room, undo and
// deleting. It drives a hidden Foundry window with synthetic SDL input, saves with Ctrl+S after every step
// and checks the saved level.
//
//   building_lamp_tool_tests <empty.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as skipped.
#include "editorDriver.hpp"
#include "prkos/level/levelFixtures.hpp"

#include <cmath>

namespace {
using namespace foundry::testing;
using namespace prkos::lightFixtures;
using prkos::WorldPoint;

/// The saved level with its lamps as cast.
struct Saved {
    prkos::LevelDocument document;
    std::vector<prkos::buildings::Building> built;
    std::vector<CastLamp> lamps;
};
Saved saved(EditorDriver& d) {
    d.save();
    Saved level{prkos::LevelDocument::load(d.level), {}, {}};
    level.built = prkos::buildings::generate(level.document.buildingRooms, level.document.buildingStyle,
                                             level.document.buildingOpenings);
    level.lamps = prkos::hangFixtures(level.document, level.built);
    return level;
}
/// Where a point of a lamp's plane is drawn.
struct Seen {
    EditorDriver& d;
    double lift;
    float x(WorldPoint p) const {
        return d.x(p.x);
    }
    float y(WorldPoint p) const {
        return d.y(p.y - lift);
    }
};
Seen seen(EditorDriver& d, const Saved& level, std::size_t lamp) {
    return {d, level.document.perspective.rise * level.lamps[lamp].depthM - prkos::walkFrontM};
}

void lamps(EditorDriver& d) {
    d.settle();
    d.measure();
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-9), d.y(-5), d.x(0), d.y(0));
    d.drag(d.x(8), d.y(-5), d.x(.1), d.y(-.1)); // from its free corner: the shared edge belongs to the first
    for (int k = 0; k < 4; ++k) {               // openings, tunnels, platforms, lamps
        d.press(SDLK_B, SDL_SCANCODE_B);
    }
    auto level = saved(d);
    requireThat(level.document.buildingRooms.size() == 2 && level.built.size() == 1,
                "two rooms in one building");
    const double lift = level.document.perspective.rise * 3 - prkos::walkFrontM;

    d.click(d.x(-4.5), d.y(-1.6 - lift));
    requireThat(saved(d).document.fixtures.empty(), "a click in the middle of a room hangs nothing");
    d.click(d.x(-8.5), d.y(-1.8 - lift));
    level = saved(d);
    requireThat(level.document.fixtures.size() == 1 && level.document.fixtures[0].mounts.size() == 1 &&
                    level.document.fixtures[0].mounts[0].side == Side::Left &&
                    level.lamps[0].problems.empty(),
                "a click beside the wall hangs a lamp on it");
    d.click(d.x(-4), d.y(-4.2)); // just under the ceiling's front edge, which hides the place itself
    level = saved(d);
    requireThat(level.document.fixtures.size() == 1 && level.document.fixtures[0].mounts.size() == 2 &&
                    level.document.fixtures[0].mounts[1].side == Side::Ceiling,
                "a click under the ceiling adds a mount to the selected lamp");

    // A mount dragged down the wall, in one step.
    const auto hung = level.document.fixtures[0];
    auto on = seen(d, level, 0);
    const auto foot = level.lamps[0].feet[0].at;
    d.drag(on.x(foot), on.y(foot), on.x(foot), on.y({foot.x, foot.y + .5}));
    level = saved(d);
    requireThat(level.document.fixtures[0].mounts[0].at > hung.mounts[0].at + .05 &&
                    level.document.fixtures[0].mounts[1] == hung.mounts[1],
                "a dragged mount goes along its side");
    d.undo(1);
    level = saved(d);
    requireThat(level.document.fixtures[0] == hung, "one undo takes the drag back");

    // On the passage it cannot stand: the lamp stays as it was.
    const auto& cut = level.built[0].openings.front();
    d.drag(on.x(foot), on.y(foot), on.x({cut.box.left, 0}), on.y({0, (cut.box.top + cut.box.bottom) / 2}));
    requireThat(saved(d).document.fixtures[0] == hung, "a mount dragged onto an opening is refused");

    // A contact dragged: only that one is moved.
    const auto contact = level.lamps[0].plan.glass[0].contacts[1].point;
    d.drag(on.x(contact), on.y(contact), on.x({contact.x + .1, 0}), on.y(contact));
    level = saved(d);
    requireThat(level.document.fixtures[0].balloons[0].contacts[1].moveM.x > .05 &&
                    level.document.fixtures[0].balloons[0].contacts[0].moveM == WorldPoint{},
                "a dragged contact is moved alone");
    pressControl(d, "Reset places");
    requireThat(saved(d).document.fixtures[0] == hung, "it is put back");

    // Given to the ceiling by hand, then the ceiling's mount removed: it is asked who holds it.
    choose(d, "Contact C1", "M2, on the ceiling");
    level = saved(d);
    requireThat(level.document.fixtures[0].balloons[0].contacts[0].mount == prkos::Id(u"m2"),
                "a contact is given to M2");
    pressControl(d, "Remove M2");
    d.measure();
    requireThat(d.controls.contains("M1, on the left wall"), "it is asked who holds the contact then");
    {
        const auto [x, y] = d.controls["M1, on the left wall"];
        d.click(x, y);
        d.settle();
    }
    level = saved(d);
    requireThat(level.document.fixtures[0].mounts.size() == 1 &&
                    level.document.fixtures[0].balloons[0].contacts[0].mount == prkos::Id(u"m1"),
                "the other mount takes it over");
    d.undo(2);

    // Its light, without casting anything; its seed.
    pressControl(d, "On##lamp");
    level = saved(d);
    requireThat(!level.document.fixtures[0].light.on, "the lamp is switched off");
    pressControl(d, "Next##lamp");
    level = saved(d);
    requireThat(level.document.fixtures[0].seed > hung.seed && level.lamps[0].problems.empty(),
                "another seed");
    for (const char* view : {"Only branches", "One grey", "Finished", "How it was made", "How it was made"}) {
        pressControl(d, view);
    }
    choose(d, "Copy into##lamp", prkos::idText(level.document.buildingRooms[1].id));
    level = saved(d);
    requireThat(level.document.fixtures.size() == 2 &&
                    level.document.fixtures[1].room == level.document.buildingRooms[1].id &&
                    level.document.fixtures[1].balloons == level.document.fixtures[0].balloons &&
                    level.lamps[1].problems.empty() &&
                    level.document.fixtures[1].mounts[0].side == Side::Left &&
                    level.document.fixtures[1].mounts[0].at < level.document.fixtures[0].mounts[0].at,
                "a copy hangs in the other room, its mount above the passage there");
    pressControl(d, "Delete lamp");
    requireThat(saved(d).document.fixtures.size() == 1, "the copy is deleted");
}
} // namespace

int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "building lamp tool", "building-lamps.json", lamps);
}
