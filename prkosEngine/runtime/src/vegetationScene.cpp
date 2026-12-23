#include "prkos/runtime/vegetationScene.hpp"
#include "prkos/geometry/perspective.hpp"
#include "prkos/runtime/grassSurface.hpp"
#include <algorithm>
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
    std::vector<veg::Surface> borders;
    if (!settings.patches.empty()) {
        auto walks = grassWalks(ground);
        // Share the immutable atlas across all beds referencing the same file.
        std::map<std::filesystem::path, size_t> profiles;
        for (auto& bed : settings.patches) {
            auto it = std::ranges::find(walks, idFromText(bed.walk), &Path::id);
            if (it == walks.end()) {
                continue;
            }
            auto surface = grassSurface(*it, bed.left, bed.right);
            if (surface.line.empty()) {
                continue;
            }
            auto& o = scene.patches.emplace_back();
            auto& p = o.patch;
            p.surface = std::move(surface);
            p.bed = bed;
            auto local = levelFile.parent_path() / bed.style;
            auto path = !levelFile.empty() && std::filesystem::exists(local)
                            ? local
                            : assets / "vegetation" / bed.style;
            auto [entry, first] = profiles.emplace(path, scene.patches.size() - 1);
            if (first) {
                auto pixels = std::make_shared<grass::Atlas>();
                p.style = grass::load(path, pixels.get());
                o.atlas = std::move(pixels);
            } else {
                const auto& original = scene.patches[entry->second];
                p.style = original.patch.style;
                o.atlas = original.atlas;
            }
            for (auto& box : settings.clearings) {
                for (size_t j = 1; j < p.surface.line.size(); ++j) {
                    auto a = p.surface.line[j - 1], b = p.surface.line[j];
                    if (a.x >= box.right || b.x <= box.left || std::min(a.y, b.y) > box.bottom ||
                        std::max(a.y, b.y) < box.top) {
                        continue;
                    }
                    p.bed.gaps.push_back({std::max(a.arc, p.surface.arcAt(box.left)),
                                          std::min(b.arc, p.surface.arcAt(box.right)), 0, 256});
                }
            }
            p.rebuild();
            if (bed.flowers && !settings.flowers) {
                auto& row = borders.emplace_back();
                row.owner = surfaceKey(it->id);
                row.id = surfaceKey(idFromText(bed.id));
                row.plane = veg::Plane::Back;
                row.grassDensity = 0;
                row.flowerChance = .3;
                for (auto k : p.surface.line) {
                    row.knots.push_back({{k.x, k.y}});
                }
            }
        }
        scene.view.walkSpan = 2 * walkFrontM;
        if (!settings.grass && !settings.flowers && !settings.moss && borders.empty()) {
            scene.patchesOnly = true;
            return scene;
        }
    }
    scene.library = readPlants(scene, assets, levelFile, settings.library);
    std::vector<veg::Surface> supports;
    for (size_t i = 0; i < ground.rockWalkCount && (settings.flowers || settings.grass || settings.moss);
         ++i) {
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
    if (!borders.empty()) {
        veg::fitTerrain(borders, edges, clearings);
        for (auto& row : borders) {
            for (auto& k : row.knots) {
                k.position.y -= walkFrontM * .65;
                k.depth = walkFrontM * .35;
            }
            supports.push_back(std::move(row));
        }
    }
    scene.field = veg::plantField(scene.library, supports, terrainSeed ^ settings.seed);
    scene.view.soil = false;
    scene.view.mossOverlay = true;
    scene.view.grassEnabled = settings.grass;
    scene.view.flowers = settings.flowers || !borders.empty();
    scene.view.moss = settings.moss;
    scene.view.layers = !scene.patches.empty();
    scene.view.frame.wind = settings.wind;
    return scene;
}
void VegetationScene::place(const Camera& camera, const Viewport& viewport, double seconds) {
    view.centre = {camera.center.x, camera.center.y};
    view.scale = camera.pixelsPerMeter(viewport);
    view.width = viewport.pixelWidth;
    view.height = viewport.pixelHeight;
    view.frame.seconds = seconds;
    grass.x = camera.center.x;
    grass.y = camera.center.y;
    grass.width = view.width;
    grass.height = view.height;
    grass.scale = view.scale;
    grass.seconds = seconds;
}
} // namespace prkos::paint
