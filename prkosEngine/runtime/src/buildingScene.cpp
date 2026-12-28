#include "prkos/runtime/buildingScene.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "prkos/procgen/terrainContact/shell.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "prkos/runtime/levelLamps.hpp"

#include <chrono>
#include <exception>
#include <future>
#include <utility>

namespace prkos::paint {
namespace {
std::shared_ptr<const std::vector<BuildingVertex>> shared(std::vector<BuildingVertex> vertices) {
    return vertices.empty() ? nullptr
                            : std::make_shared<const std::vector<BuildingVertex>>(std::move(vertices));
}
} // namespace

void BuildingScene::show(Backdrop& backdrop) const {
    backdrop.buildings = front;
    backdrop.buildingsBehind = behind;
    backdrop.glass = glass;
    backdrop.glassBehind = glassBehind;
    backdrop.cut = cut;
    backdrop.fixtures = fixtures;
    backdrop.buildingMaterial = material;
    backdrop.settling = settling;
}

terrain::paint::ochre::Settling settlingOn(const LevelTerrain& terrain) {
    namespace ochre = terrain::paint::ochre;
    return ochre::settling(ochre::Ground::Shell, ochre::resolvePalette(terrain.scene.visual.params.paletteId,
                                                                       terrain.scene.colours));
}

BuildingScene prepareBuildingScene(const LevelDocument& document, std::span<const buildings::Building> built,
                                   const LevelTerrain* terrain, std::span<const Path> walks) {
    const auto start = std::chrono::steady_clock::now();
    BuildingScene scene;
    scene.material = document.buildingMaterial;
    scene.fixtures = fixtureLooks(document.fixtures);
    if (built.empty()) {
        return scene;
    }
    // What they leave on the rock takes longest: it is worked out beside the rest.
    std::future<std::shared_ptr<const terrainContact::TerrainContact>> traces;
    if (terrain) {
        scene.settling = settlingOn(*terrain);
        traces = std::async(std::launch::async, [&] {
            return terrainContact::build({.scene = &terrain->scene,
                                          .frontZ = terrain->frontZ,
                                          .buildings = built,
                                          .walks = walks,
                                          .previous = nullptr});
        });
    }
    const auto layers = buildings::extrudeLayers(built, document.buildingStyle, document.perspective);
    if (auto cut = buildings::cutField(built, document.buildingStyle); !cut.empty()) {
        scene.cut = std::make_shared<const buildings::CutField>(std::move(cut));
    }
    scene.behind = shared(buildingVertices(layers.behind));
    scene.glass = glassVertices(layers.front);
    scene.glassBehind = glassVertices(layers.behind);
    if (traces.valid()) {
        // They are for the eye only: a level plays and shows its buildings without them.
        try {
            const auto contact = traces.get();
            scene.front =
                shared(buildingVertices(layers.front, terrainContact::refineShell(layers.front, *contact)));
            scene.contact = contact->layer;
            scene.skipped = contact->skipped;
        } catch (const std::exception& error) {
            scene.skipped = {error.what()};
        }
    }
    if (!scene.front) {
        scene.front = shared(buildingVertices(layers.front));
    }
    scene.milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return scene;
}
} // namespace prkos::paint
