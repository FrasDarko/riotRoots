#include "prkos/runtime/vegetationScene.hpp"
#include <stdexcept>
namespace prkos::paint {
namespace {
namespace veg = vegetation;
veg::Library readPlants(VegetationScene& scene, const std::filesystem::path& assets,
                        const std::filesystem::path& level, const std::string& name) {
    auto folder = assets / "vegetation";
    if (name.empty()) {
        return veg::makeLibrary(
            std::array{veg::load(folder / "flower.plant.json"), veg::load(folder / "aster.plant.json")});
    }
    auto local = level.parent_path() / name;
    auto path = !level.empty() && std::filesystem::exists(local) ? local : folder / name;
    try {
        if (name.ends_with(".library.json")) {
            return veg::loadLibrary(path);
        }
        auto garden = veg::loadGarden(path, construction::loadMaterials(assets / "materials/surfaces.json"));
        scene.assemblies = std::move(garden.assemblies);
        return std::move(garden.library);
    } catch (const std::exception& e) {
        throw std::runtime_error("Nursery " + name + " - " + e.what());
    }
}
std::uint64_t surfaceKey(const Id& id) {
    std::uint64_t key = 14695981039346656037ull;
    for (char16_t c : id) {
        key = (key ^ c) * 1099511628211ull;
    }
    return key;
}
} // namespace
VegetationScene prepareVegetation(const LevelVegetation& settings, std::uint32_t terrainSeed,
                                  const BuiltGround& ground, const std::filesystem::path& assets,
                                  const std::filesystem::path& levelFile) {
    VegetationScene scene;
    scene.library = readPlants(scene, assets, levelFile, settings.library);
    std::vector<veg::Surface> supports;
    for (size_t i = 0; i < ground.rockWalkCount; ++i) {
        auto& path = ground.walks.at(i);
        if (path.points.size() < 2) {
            continue;
        }
        auto& surface = supports.emplace_back();
        surface.owner = surfaceKey(u"rock");
        surface.id = surfaceKey(path.id);
        surface.moisture = settings.moisture;
        surface.density = settings.density;
        surface.flowers = settings.flowers;
        for (auto point : path.points) {
            surface.knots.push_back({{point.x, point.y}});
        }
    }
    std::vector<veg::Segment> edges, clearings;
    auto addRing = [&](const Ring& ring) {
        if (ring.empty()) {
            return;
        }
        auto a = ring.back();
        for (auto b : ring) {
            edges.push_back({{a.x, a.y}, {b.x, b.y}});
            a = b;
        }
    };
    for (auto& region : ground.rock) {
        addRing(region->exterior);
        for (auto& hole : region->holes) {
            addRing(hole);
        }
    }
    for (auto& parts : ground.structures) {
        for (auto& part : parts) {
            addRing(part);
        }
    }
    for (auto& box : settings.clearings) {
        clearings.push_back({{box.left, box.top}, {box.right, box.bottom}});
    }
    veg::fitTerrain(supports, edges, clearings);
    scene.field = veg::plantField(scene.library, supports, terrainSeed ^ settings.seed);
    scene.view.soil = false;
    scene.view.mossOverlay = true;
    scene.view.grassEnabled = settings.grass;
    scene.view.flowers = settings.flowers;
    scene.view.moss = settings.moss;
    scene.view.layers = false;
    scene.view.frame.wind = settings.wind;
    return scene;
}
void VegetationScene::place(const Camera& camera, const Viewport& viewport, double seconds) {
    view.centre = {camera.center.x, camera.center.y};
    view.scale = camera.pixelsPerMeter(viewport);
    view.width = viewport.pixelWidth;
    view.height = viewport.pixelHeight;
    view.frame.seconds = seconds;
}
} // namespace prkos::paint
