#include "atlas/rhizome/levelScene.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/rhizome/buildingShape.hpp"

namespace atlas::rhizome {
std::shared_ptr<Scene> levelScene(const prkos::LevelDocument& document,
                                  const std::shared_ptr<const prkos::LevelTerrain>& terrain,
                                  std::string level) {
    auto scene = std::make_shared<Scene>();
    scene->id = scene->title = scene->level = std::move(level);
    scene->rise = document.perspective.rise;
    for (const auto& building : prkos::castBuildings(document, terrain)) {
        std::string name = "building " + std::to_string(scene->things.size() + 1);
        if (!building.rooms.empty()) {
            name.assign(building.rooms.front().begin(), building.rooms.front().end());
        }
        scene->add({std::move(name), rz::shapeOf(building, document.buildingStyle), building.platforms});
    }
    return scene;
}
} // namespace atlas::rhizome
