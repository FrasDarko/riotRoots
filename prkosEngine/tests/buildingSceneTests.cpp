// What a game draws of a level's buildings (prkos/runtime/buildingScene.hpp), on examples/set-in-rock: the
// buildings set into the rock with what they take of it and leave on it, the same ones behind rock they keep
// whole, standing alone without a terrain, and none.
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "prkos/runtime/buildingScene.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
using prkos::paint::BuildingScene;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
struct Level {
    prkos::LevelDocument document;
    std::shared_ptr<const prkos::LevelTerrain> terrain;
    std::vector<prkos::buildings::Building> built;
    BuildingScene scene;

    explicit Level(prkos::LevelDocument given) : document(std::move(given)) {
        if (document.terrain) {
            terrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                             document.perspective, document.contentBounds());
        }
        built = prkos::castBuildings(document, terrain);
        const prkos::BuiltGround ground(terrain ? terrain->ground : prkos::GroundSurvey{}, built);
        scene = prkos::paint::prepareBuildingScene(document, built, terrain.get(), ground.walks);
    }
};
size_t count(const std::shared_ptr<const std::vector<prkos::paint::BuildingVertex>>& vertices) {
    return vertices ? vertices->size() : 0;
}
bool settledOn(const BuildingScene& scene) {
    return std::ranges::any_of(*scene.front,
                               [](const auto& v) { return v.settled[0] > 0 || v.settled[1] > 0; });
}

void setIn(const prkos::LevelDocument& document) {
    const Level level(document);
    const auto& s = level.scene;
    const auto layers =
        prkos::buildings::extrudeLayers(level.built, document.buildingStyle, document.perspective);
    require(layers.behind.vertices.empty() && !layers.front.vertices.empty() && !s.behind,
            "buildings set into the rock are drawn in front of it");
    require(count(s.front) > layers.front.vertices.size() && settledOn(s),
            "their triangles are cut finer where something has settled on them");
    require(s.cut && s.cut->distanceAt({32, 19.5}) < 0 && s.cut->distanceAt({10, 18}) > 0,
            "the room dug into the cliff takes its rock, and nothing takes the rock elsewhere");
    require(s.contact && !s.contact->blocks.empty() && s.skipped.empty(), "they leave traces on the rock");
    require(s.settling == prkos::paint::settlingOn(*level.terrain) && s.settling.mineralShare > 0,
            "what settles has the rock's colours");
    require(s.material == document.buildingMaterial, "they have the level's material");

    prkos::paint::Backdrop backdrop;
    s.show(backdrop);
    require(backdrop.buildings == s.front && backdrop.buildingsBehind == s.behind && backdrop.cut == s.cut &&
                backdrop.buildingMaterial == s.material && backdrop.settling == s.settling,
            "a frame is given all of it");
    const Level again(document);
    require(*again.scene.front == *s.front, "the same level gives the same triangles");
    require(*again.scene.cut == *s.cut, "and takes the same rock");
    require(std::ranges::equal(again.scene.contact->blocks, s.contact->blocks,
                               [](const auto& a, const auto& b) { return *a == *b; }),
            "and leaves the same on it");
    std::printf("  set in: %zu triangles in %.1f ms\n", count(s.front) / 3, s.milliseconds);
}

void keptWhole(prkos::LevelDocument document) {
    for (auto& room : document.buildingRooms) {
        room.terrainMasking = false;
    }
    for (auto& tunnel : document.buildingTunnels) {
        tunnel.terrainMasking = false;
    }
    for (auto& platform : document.buildingPlatforms) {
        platform.terrainMasking = false;
    }
    const Level level(std::move(document));
    require(!level.scene.front && count(level.scene.behind) > 0 && !level.scene.cut && !level.scene.contact,
            "buildings that keep the rock are behind it, take none of it and leave nothing on it");
    require(level.scene.skipped.empty(), "and nothing is reported missing");
}

void alone(prkos::LevelDocument document) {
    document.terrain.reset();
    document.buildingMaterial.seed = 7;
    const Level level(std::move(document));
    require(count(level.scene.front) > 0 && !settledOn(level.scene) && !level.scene.contact &&
                level.scene.skipped.empty(),
            "without a terrain the buildings are drawn with nothing on them");
    require(level.scene.material.seed == 7, "in the level's material");
}

void glazed(prkos::LevelDocument document) {
    require(!Level(document).scene.glass, "without roof windows there is no glass");
    for (auto& room : document.buildingRooms) {
        room.windows.push_back(prkos::buildings::windowOf(prkos::buildings::WindowKind::Roof, room.bounds));
    }
    const Level level(document);
    require(count(level.scene.glass) > 0, "roof windows have glass");
    require(std::ranges::any_of(*level.scene.front,
                                [](const auto& v) { return v.settled[2] == 255 && v.settled[3] == 255; }),
            "their bars are told from what casts a shadow, also where the triangles are cut finer");
    prkos::paint::Backdrop backdrop;
    level.scene.show(backdrop);
    require(backdrop.glass == level.scene.glass && backdrop.glassBehind == level.scene.glassBehind,
            "a frame is given the glass");
}
void none(prkos::LevelDocument document) {
    document.buildingRooms.clear();
    document.buildingTunnels.clear();
    document.buildingPlatforms.clear();
    document.buildingOpenings.clear();
    const Level level(std::move(document));
    const auto& s = level.scene;
    require(!s.front && !s.behind && !s.cut && !s.contact && s.skipped.empty(),
            "a level without buildings has nothing to draw of them");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: building_scene_tests <set-in-rock.json>");
        const auto document = prkos::LevelDocument::load(std::filesystem::path(argv[1]));
        setIn(document);
        keptWhole(document);
        alone(document);
        glazed(document);
        none(document);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
    std::puts("building scene tests passed");
    return 0;
}
