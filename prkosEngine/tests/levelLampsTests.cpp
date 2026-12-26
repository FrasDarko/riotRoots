// The lamps of a level as the renderer takes them (prkos/runtime/levelLamps.hpp): drawn where their depth
// puts them, shining where their cone points, and told apart by numbers that depend on their Ids alone.
#include "prkos/core/id.hpp"
#include "prkos/runtime/levelLamps.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void expect(bool holds, const std::string& what) {
    if (!holds) {
        std::cerr << "FAIL " << what << "\n";
        ++failures;
    }
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-6;
}
} // namespace

int main() {
    using prkos::LampCone;
    const prkos::Perspective view{.rise = .25};
    const std::vector<prkos::LevelLamp> placed{
        {.id = prkos::idFromText("bulb"), .position = {4, -3}, .strength = 2},
        {.id = prkos::idFromText("strip"), .position = {6, -5}, .stripLengthM = 2, .depthM = 1.6},
        {.id = prkos::idFromText("down"), .position = {8, -5}, .cone = LampCone{.openingDeg = 90}},
        {.id = prkos::idFromText("wall"),
         .cone = LampCone{.headingDeg = 180, .intoDepthDeg = 90, .hoodM = 1.5},
         .fogShare = .25}};
    const auto lamps = prkos::paint::levelLamps(placed, view);
    expect(lamps.size() == placed.size(), "every lamp, in the level's order");
    expect(lamps[0].position == placed[0].position && lamps[0].depthM == 0 && lamps[0].apertureRad == 0 &&
               lamps[0].strength == 2 && lamps[0].seen,
           "a lamp in the plane is drawn where it hangs and shines all round");
    expect(near(lamps[1].position.y, -5.4) && lamps[1].depthM == 1.6 && lamps[1].stripLengthM == 2,
           "a lamp further back is drawn higher");
    const auto& down = lamps[2].direction;
    expect(near(lamps[2].apertureRad, std::acos(0.)) && near(down[0], 0) && near(down[1], 1) &&
               near(down[2], 0),
           "a cone shines down unless it says otherwise");
    const auto& wall = lamps[3].direction;
    expect(near(wall[0], 0) && near(wall[1], 0) && near(wall[2], -1),
           "turned all the way it faces the rear wall");
    expect(lamps[3].hoodM == 1.5f && lamps[3].fogShare == .25f && lamps[2].hoodM == 0 &&
               lamps[2].fogShare == 1,
           "in its hood, and as much of it in the fog as it says");
    const std::vector<prkos::LevelLamp> alone{placed[2]};
    expect(prkos::paint::levelLamps(alone, view)[0].id == lamps[2].id && lamps[2].id != lamps[1].id &&
               lamps[2].id >> 60 == 1,
           "its number is its own whatever other lamps there are");
    if (failures == 0) {
        std::cout << "level lamps: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
