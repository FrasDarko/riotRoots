// The daylight of levels (prkos/level/levelDaylight.hpp): a cave whose floor sets `dark` is dark away from
// its mouths and lets in no sun there, everywhere else there is all of the light, a level without such a cave
// has no field at all, a room under the ground without windows has the night, and the light is worked out
// again only when the level changes.
//
//     level_daylight_tests <level.json with a dark cave>
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDaylight.hpp"
#include "prkos/level/levelDocument.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
using prkos::geometry::Daylight;
using prkos::geometry::DaylightSample;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::shared_ptr<const prkos::LevelTerrain> rockOf(const prkos::LevelDocument& document) {
    return prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                  document.perspective, document.contentBounds());
}
/// The darkest of the field's nodes.
DaylightSample darkest(const Daylight& light) {
    DaylightSample least;
    for (size_t k = 0; k + 1 < light.light.size(); k += 4) {
        if (light.light[k] / 255. < least.sky) {
            least = {light.light[k] / 255., light.light[k + 1] / 255.};
        }
    }
    return least;
}
std::string text(const DaylightSample& s) {
    return "sky " + std::to_string(s.sky) + ", sun " + std::to_string(s.sun);
}

/// A level over a longer floor: the gallery between them is open at both ends.
void darkCave() {
    prkos::LevelDocument document;
    document.terrain.emplace();
    document.terrain->seed = 37;
    document.terrain->groundY = 40;
    document.terrain->curves = {{u"above", {{25, 15}, {50, 14.5}, {75, 15}}},
                                {u"floor", {{10, 37}, {90, 37}}}};
    prkos::LevelDaylight cache;
    const auto gallery = rockOf(document);
    const auto open = cache.update(gallery);
    require(open->width == 0 && open->at({50, 30}) == DaylightSample{},
            "an open gallery has all of the light");

    document.terrain->setCurveParameter(u"floor", "dark", 1);
    const auto cave = rockOf(document);
    const auto light = cache.update(cave);
    const auto least = darkest(*light);
    std::printf("dark cave: %d x %d nodes, the darkest with %s\n", light->width, light->height,
                text(least).c_str());
    require(least.sky < .6 && least.sun < .1, "a dark cave is dark inside: " + text(least));
    require(light->at({50, 5}) == DaylightSample{} && light->at({-1e4, -1e4}) == DaylightSample{},
            "above it and far away there is all of the light");
    require(cache.update(cave) == light, "worked out again without a change");
    document.perspective.sunDeg = -document.perspective.sunDeg;
    require(*cache.update(rockOf(document)) != *light, "another sun brings another light");
    require(cache.update(gallery)->width == 0, "and another rock too");
    require(cache.update(nullptr)->width == 0, "without a terrain there is all of the light");
}
/// A house without windows on the ground, a cellar under it and a tunnel on from there: day above, night
/// below, but for what comes down through the hatch.
void cellar() {
    prkos::LevelDocument document;
    document.terrain.emplace();
    document.terrain->seed = 3;
    document.terrain->groundY = 45;
    document.terrain->curves = {{u"ground", {{0, 10}, {60, 10}, {120, 10}}}};
    document.buildingRooms = {{.id = u"house", .bounds = {40, 64, 3, 9}},
                              {.id = u"cellar", .bounds = {40, 64, 9, 20}}};
    document.buildingOpenings = {
        {.kind = prkos::buildings::OpeningKind::Hatch, .room = u"house", .other = u"cellar", .at = 1.}};
    const auto terrain = rockOf(document);
    const auto built = prkos::castBuildings(document, terrain);
    require(terrain->solid({60, 17}) && !terrain->solid({60, 6}),
            "the cellar lies in the rock, the house not");
    const auto light = prkos::daylightIn(terrain.get(), built);
    const double house = light.at({60, 6}).day, under = light.at({42.5, 11}).day,
                 far = light.at({60, 17}).day;
    std::printf("cellar: day %.2f in the house, %.2f under the hatch, %.2f away from it\n", house, under,
                far);
    require(house == 1, "a house above the ground has the day");
    require(far == 0, "a cellar without windows has the night");
    require(under > .2 && under < 1, "some daylight comes down through the hatch");
    require(light.at({60, 17}).sky == 1, "the night of a room is not the dark of a cave");
    require(prkos::daylightIn(terrain.get(), {}).width == 0, "without the buildings there is no field");
}
void level(const std::filesystem::path& file) {
    const auto document = prkos::LevelDocument::load(file);
    const auto terrain = rockOf(document);
    prkos::LevelDaylight cache;
    const auto light = cache.update(terrain);
    const auto least = darkest(*light);
    std::printf("%s: %d x %d nodes, the darkest with %s\n", file.filename().string().c_str(), light->width,
                light->height, text(least).c_str());
    require(light->width > 0 && least.sky < .9, "the level's dark cave is darker than the open");
    require(light->at({-1e4, -1e4}) == DaylightSample{}, "far away there is all of the light");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: level_daylight_tests <level.json with a dark cave>");
        darkCave();
        cellar();
        level(argv[1]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("level daylight tests passed");
    return 0;
}
