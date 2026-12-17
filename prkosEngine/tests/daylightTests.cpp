// The light inside enclosed spaces (prkos/geometry/daylight.hpp): a closed room keeps only the light thrown
// about inside, a doorway lets light in near it, a thin partition stops it, windows that see the sky light
// all of a room, and the light outside (a dark cave) is what comes in.
#include "prkos/geometry/daylight.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using prkos::Ring;
using prkos::WorldPoint;
using prkos::geometry::Daylight;
using prkos::geometry::DAYLIGHT;
using prkos::geometry::DaylightScene;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
Ring box(double l, double r, double t, double b) {
    return {{l, t}, {r, t}, {r, b}, {l, b}};
}
// A room 6 x 4 m with walls, floor and roof 0.3 m thick; `doorway` cuts the left wall from 2.2 m down to
// the floor.
DaylightScene room(bool doorway) {
    DaylightScene scene;
    if (doorway) {
        scene.opaque.push_back(prkos::solidRegion(box(0, 6, 0, .3)));   // roof
        scene.opaque.push_back(prkos::solidRegion(box(0, 6, 3.7, 4)));  // floor
        scene.opaque.push_back(prkos::solidRegion(box(5.7, 6, 0, 4)));  // right wall
        scene.opaque.push_back(prkos::solidRegion(box(0, .3, 0, 2.2))); // left wall over the doorway
    } else {
        scene.opaque.push_back(prkos::solidRegion(box(0, 6, 0, 4), {box(.3, 5.7, .3, 3.7)}));
    }
    scene.opaque.push_back(prkos::solidRegion(box(-20, 30, 4, 10))); // the ground
    scene.enclosures.push_back({{0, 6, 0, 4}});
    scene.sun = {-1, -.25}; // low, from the left
    return scene;
}
std::string at(const Daylight& d, WorldPoint p) {
    const auto s = d.at(p);
    return " at (" + std::to_string(p.x) + ", " + std::to_string(p.y) + "): sky " + std::to_string(s.sky) +
           ", sun " + std::to_string(s.sun);
}
void checkClosed() {
    const Daylight d = prkos::geometry::daylight(room(false));
    require(d == prkos::geometry::daylight(room(false)), "the same scene gives the same light");
    for (const WorldPoint p : {WorldPoint{3, 2}, {.5, .5}, {5.5, 3.5}, {.36, 2}}) {
        const auto s = d.at(p);
        require(std::abs(s.sky - DAYLIGHT.keep) < .01 && s.sun == 0,
                "a closed room keeps only light thrown about" + at(d, p));
    }
    for (const WorldPoint p : {WorldPoint{-.6, 2}, {3, -.6}, {-50, 2}}) {
        require(d.at(p) == prkos::geometry::DaylightSample{}, "outside it all of the light" + at(d, p));
    }
    // windows that see the sky light all of it
    auto lit = room(false);
    lit.enclosures[0].rear = 1;
    const Daylight w = prkos::geometry::daylight(lit);
    require(w.at({3, 2}) == prkos::geometry::DaylightSample{},
            "windows to the sky light the room" + at(w, {3, 2}));
}
void checkDoorway() {
    const Daylight d = prkos::geometry::daylight(room(true));
    const auto door = d.at({.8, 3}), far = d.at({5.2, 1});
    require(door.sky > far.sky + .15 && far.sky < .6,
            "light comes in by the doorway" + at(d, {.8, 3}) + at(d, {5.2, 1}));
    require(door.sun > .5 && far.sun == 0,
            "the low sun comes in by the doorway" + at(d, {.8, 3}) + at(d, {5.2, 1}));
    // the light outside is what comes in: in a dark cave, less
    auto cave = room(true);
    cave.outside = [](WorldPoint) { return prkos::geometry::DaylightSample{.5, 0}; };
    cave.outsideArea.push_back({-10, 16, -5, 4});
    const Daylight c = prkos::geometry::daylight(cave);
    require(c.at({.8, 3}).sky < door.sky - .05 && c.at({.8, 3}).sun == 0,
            "a dark cave outside lets in less" + at(c, {.8, 3}));
    require(std::abs(c.at({-3, 1}).sky - .5) < .01 && c.at({-3, 1}).sun == 0,
            "outside the room, the cave's light" + at(c, {-3, 1}));
    // a partition thinner than a cell stops the light: its far side stays closed
    auto halves = room(true);
    halves.opaque.push_back(prkos::solidRegion(box(3, 3.18, .3, 3.7)));
    const Daylight h = prkos::geometry::daylight(halves);
    for (const WorldPoint p : {WorldPoint{4.5, 3}, {3.4, 2}, {5.4, .6}}) {
        const auto s = h.at(p);
        require(std::abs(s.sky - DAYLIGHT.keep) < .02 && s.sun == 0,
                "a thin partition stops the light" + at(h, p));
    }
    require(h.at({.8, 3}).sky > DAYLIGHT.keep + .15, "the doorway's side is lit" + at(h, {.8, 3}));
}
} // namespace

int main() {
    try {
        checkClosed();
        checkDoorway();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("daylight tests passed");
    return 0;
}
