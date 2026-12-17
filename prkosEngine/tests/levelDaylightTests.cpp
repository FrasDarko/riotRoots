// The daylight of real levels (prkos/level/levelDaylight.hpp): rooms dug into rock without windows are dark
// away from their ways out, rooms whose windows see the sky are lit as in the open, and the light is worked
// out again only when the level changes.
#include "prkos/level/levelDaylight.hpp"
#include "prkos/level/levelDocument.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
struct Level {
    prkos::LevelDocument document;
    std::shared_ptr<const prkos::LevelTerrain> terrain;
    prkos::ConstructionIslands islands;
};
std::unique_ptr<Level> open(const std::filesystem::path& file) {
    auto level = std::make_unique<Level>();
    level->document = prkos::LevelDocument::load(file);
    if (level->document.terrain) {
        level->terrain = prkos::generateTerrain(*level->document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                level->document.perspective, level->document.contentBounds());
    }
    level->islands.update(level->document, level->terrain ? level->terrain->ground : prkos::GroundSurvey{});
    return level;
}
// Every room: one whose rear windows see the open sky is lit as in the open; one dug into rock without a
// rear window keeps only the light thrown about inside at its middle, and no sun.
void check(const char* name, const Level& level, const prkos::geometry::Daylight& light, int& windowed,
           int& closed) {
    for (const auto& [key, site] : level.islands.architectureSites()) {
        for (const auto& b : site.plan->buildings) {
            const auto region =
                std::ranges::find(site.input.regions, b.owner, &prkos::architecture::Region::id);
            if (b.shell.empty() || region == site.input.regions.end()) {
                continue;
            }
            const auto& r = region->bounds;
            const prkos::WorldPoint mid{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            const auto s = light.at(mid);
            const std::string room = std::string(name) + " " + std::string(b.owner.begin(), b.owner.end()) +
                                     ": sky " + std::to_string(s.sky) + ", sun " + std::to_string(s.sun);
            bool sky = false, window = false;
            for (const auto& o : b.openings) {
                if (o.window && o.boundary == "rear") {
                    window = true;
                    const prkos::WorldPoint p{(o.a.x + o.b.x) / 2, (o.a.y + o.b.y) / 2};
                    sky |= !(level.terrain && level.terrain->solid(p)) &&
                           !(b.excavation && b.excavation->buried);
                }
            }
            if (sky) {
                require(s == prkos::geometry::DaylightSample{}, room + ": its windows see the sky");
                ++windowed;
            } else if (!window && b.excavation) {
                require(s.sky < .6 && s.sun < .1, room + ": a closed room in rock is dark");
                ++closed;
            }
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: level_daylight_tests <levels folder>");
        const std::filesystem::path levels = argv[1];
        int windowed = 0, closed = 0;
        for (const char* name : {"examples/tunnels.json", "examples/hall.json", "examples/rock-gallery.json",
                                 "examples/showcase.json"}) {
            const auto level = open(levels / name);
            prkos::LevelDaylight cache;
            const auto light =
                cache.update(level->islands, level->terrain.get(), level->document.perspective);
            std::printf("%s: %d x %d nodes, %.1f ms\n", name, light->width, light->height, cache.lastMs());
            check(name, *level, *light, windowed, closed);
            require(light->at({-1e4, -1e4}) == prkos::geometry::DaylightSample{},
                    "far away all of the light");
            require(cache.update(level->islands, level->terrain.get(), level->document.perspective) == light,
                    std::string(name) + ": worked out again without a change");
        }
        require(windowed > 0 && closed > 0, "rooms of both kinds were checked: " + std::to_string(windowed) +
                                                " with windows, " + std::to_string(closed) + " closed");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("level daylight tests passed");
    return 0;
}
