// The daylight of levels (prkos/level/levelDaylight.hpp): a cave whose floor sets `dark` is dark away from
// its mouths and lets in no sun there, everywhere else there is all of the light, a level without such a cave
// has no field at all, and the light is worked out again only when the level changes.
//
//     level_daylight_tests <level.json with a dark cave>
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
std::shared_ptr<const Daylight> lightOf(prkos::LevelDaylight& cache, const prkos::LevelTerrain* terrain,
                                        const prkos::Perspective& view) {
    prkos::ConstructionIslands islands;
    islands.update({}, terrain ? terrain->ground : prkos::GroundSurvey{});
    return cache.update(islands, terrain, view);
}
/// The darkest of the field's nodes.
DaylightSample darkest(const Daylight& light) {
    DaylightSample least;
    for (size_t k = 0; k + 1 < light.light.size(); k += 2) {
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
    const auto open = lightOf(cache, gallery.get(), document.perspective);
    require(open->width == 0 && open->at({50, 30}) == DaylightSample{},
            "an open gallery has all of the light");

    document.terrain->setCurveParameter(u"floor", "dark", 1);
    const auto cave = rockOf(document);
    const auto light = lightOf(cache, cave.get(), document.perspective);
    const auto least = darkest(*light);
    std::printf("dark cave: %d x %d nodes, the darkest with %s\n", light->width, light->height,
                text(least).c_str());
    require(least.sky < .6 && least.sun < .1, "a dark cave is dark inside: " + text(least));
    require(light->at({50, 5}) == DaylightSample{} && light->at({-1e4, -1e4}) == DaylightSample{},
            "above it and far away there is all of the light");
    require(lightOf(cache, cave.get(), document.perspective) == light, "worked out again without a change");
    auto evening = document.perspective;
    evening.sunDeg += 20;
    require(lightOf(cache, cave.get(), evening) != light, "another sun brings another light");
    require(lightOf(cache, gallery.get(), document.perspective)->width == 0, "and another rock too");
}
void level(const std::filesystem::path& file) {
    const auto document = prkos::LevelDocument::load(file);
    const auto terrain = rockOf(document);
    prkos::LevelDaylight cache;
    const auto light = lightOf(cache, terrain.get(), document.perspective);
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
        level(argv[1]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("level daylight tests passed");
    return 0;
}
