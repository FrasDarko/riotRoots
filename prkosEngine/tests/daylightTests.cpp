// The light of dark places on a lattice (prkos/geometry/daylight.hpp): their light in and around them, all of
// the light everywhere else, the same nodes wherever they lie, and no nodes without such a place.
#include "prkos/geometry/daylight.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using prkos::Bounds;
using prkos::WorldPoint;
using prkos::geometry::Daylight;
using prkos::geometry::DaylightSample;
using prkos::geometry::sampleDaylight;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::string at(const Daylight& d, WorldPoint p) {
    const auto s = d.at(p);
    return " at (" + std::to_string(p.x) + ", " + std::to_string(p.y) + "): sky " + std::to_string(s.sky) +
           ", sun " + std::to_string(s.sun);
}
/// A cave that takes half of the sky and all of the sun, and grows lighter over its left metre.
DaylightSample cave(WorldPoint p) {
    const double in = std::clamp(p.x, 0., 1.);
    return {1 - .5 * in, 1 - in};
}
void checkCave() {
    const std::vector<Bounds> areas{{0, 20, 0, 8}};
    const Daylight d = sampleDaylight(cave, areas);
    require(d == sampleDaylight(cave, areas), "the same cave gives the same light");
    for (const WorldPoint p : {WorldPoint{10, 4}, {1, 0}, {19.9, 7.9}, {20.8, 8.8}}) {
        const auto s = d.at(p);
        require(std::abs(s.sky - .5) < .01 && s.sun == 0, "the cave's light in and around it" + at(d, p));
    }
    const auto mouth = d.at({.5, 4});
    require(std::abs(mouth.sky - .75) < .01 && std::abs(mouth.sun - .5) < .01,
            "its light grows towards the mouth" + at(d, {.5, 4}));
    for (const WorldPoint p : {WorldPoint{-50, 4}, {10, 50}, {10, -2}}) {
        require(d.at(p) == DaylightSample{}, "far from it all of the light" + at(d, p));
    }
}
void checkLattice() {
    // Two caves apart share one lattice; what lies between them has all of the light.
    const std::vector<Bounds> two{{0, 4, 0, 4}, {30.1, 34, 0, 4}};
    int looked = 0;
    const Daylight d = sampleDaylight(
        [&](WorldPoint) {
            ++looked;
            return DaylightSample{.25, .25};
        },
        two);
    require(std::abs(d.at({2, 2}).sky - .25) < .01 && std::abs(d.at({32, 2}).sky - .25) < .01 &&
                d.at({17, 2}) == DaylightSample{},
            "between two caves all of the light" + at(d, {17, 2}));
    require(looked < d.width * d.height, "the light is looked up only in and around the caves");
    // The nodes lie on whole multiples of the cell, so a second cave does not move those of the first.
    const Daylight one = sampleDaylight(cave, std::vector<Bounds>{{0.1, 4, 0.1, 4}});
    require(std::fmod(one.corner.x, one.cell) == 0 && std::fmod(one.corner.y, one.cell) == 0,
            "the nodes lie on whole multiples of the cell");
    const Daylight none = sampleDaylight(cave, {});
    require(none.width == 0 && none.light.empty() && none.at({2, 2}) == DaylightSample{},
            "without a cave there are no nodes and all of the light");
}
} // namespace

int main() {
    try {
        checkCave();
        checkLattice();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("daylight tests passed");
    return 0;
}
