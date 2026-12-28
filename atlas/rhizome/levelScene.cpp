#include "atlas/rhizome/levelScene.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/rhizome/buildingShape.hpp"
#include <algorithm>

namespace atlas::rhizome {
NamedShape described(const prkos::buildings::Building& building, const prkos::LevelDocument& document,
                     std::string name) {
    const auto idOf = [](const prkos::Id& id) { return std::string(id.begin(), id.end()); };
    if (!building.rooms.empty()) {
        name = idOf(building.rooms.front());
    }
    std::vector<Space> spaces;
    for (const auto& room : document.buildingRooms) {
        if (std::ranges::find(building.rooms, room.id) != building.rooms.end()) {
            spaces.push_back({idOf(room.id), room.bounds});
        }
    }
    for (const auto& tunnel : document.buildingTunnels) {
        if (std::ranges::find(building.tunnels, tunnel.id) != building.tunnels.end()) {
            auto& space = spaces.emplace_back(Space{idOf(tunnel.id)});
            for (const auto& point : tunnel.points) {
                space.line.push_back(point.at);
            }
            space.reachM = tunnel.clearWidthM + tunnel.wall(document.buildingStyle);
        }
    }
    return {std::move(name), rz::shapeOf(building, document.buildingStyle), building.platforms,
            std::move(spaces)};
}
std::shared_ptr<Scene> levelScene(const prkos::LevelDocument& document,
                                  const std::shared_ptr<const prkos::LevelTerrain>& terrain,
                                  std::string level) {
    auto scene = std::make_shared<Scene>();
    scene->id = scene->title = scene->level = std::move(level);
    scene->rise = document.perspective.rise;
    for (const auto& building : prkos::castBuildings(document, terrain)) {
        scene->add(described(building, document, "building " + std::to_string(scene->things.size() + 1)));
    }
    return scene;
}
} // namespace atlas::rhizome
