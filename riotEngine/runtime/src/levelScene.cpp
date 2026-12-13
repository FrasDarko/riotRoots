#include "riot/runtime/levelScene.hpp"

#include <algorithm>

namespace riot::paint {
void prepareLevelScene(std::vector<Instance>& scene, const LevelDocument& doc,
                       const ConstructionIslands& islands) {
    scene.clear();
    for (const auto& [key, site] : islands.architectureSites()) {
        const auto start = scene.size();
        riot::paint::appendArchitecture(scene, site.plan);
        const auto groups = buildingOwners(*site.plan, doc.regions);
        for (size_t i = start; i < scene.size(); ++i) {
            auto& instance = scene[i];
            if (!instance.facade || instance.facade->shell.empty()) {
                if (!doc.skins.document.empty()) {
                    instance.skinNames = {doc.skins.document};
                }
                continue;
            }
            const auto& b = *instance.facade;
            const auto& group = groups.at(b.owner);
            instance.skinNames.push_back(doc.skins.resolve(group, b.owner, {}));
            for (const auto& p : b.shell) {
                if (instance.rearEnvelope == !p.properties.physical) {
                    instance.skinNames.push_back(doc.skins.resolve(group, b.owner, p.id));
                }
            }
        }
    }
    // Each approved outline and its contact band share the industrial material pass.
    // Immutable section identities let unaffected GPU buffers survive local edits.
    for (const auto& [id, rock] : islands.rockSections()) {
        for (const auto& layer : rock.layers) {
            riot::paint::Instance item{};
            item.geology = layer;
            item.localRock = riot::paint::RockTreatment::Stratified;
            scene.push_back(std::move(item));
        }
    }
    scene.reserve(scene.size() + islands.assemblies().size());
    for (const auto& [id, assembly] : islands.assemblies()) {
        auto settings = doc.settings.find(id);
        scene.push_back({assembly.world,
                         settings != doc.settings.end() && settings->second.rear,
                         {},
                         1,
                         {},
                         assembly.landingFinishes});
        // A wall-carried casting inherits the host finish. Historical freestanding castings
        // keep the original pipeline unless the document explicitly selects a finish.
        auto& casting = scene.back();
        if (!doc.skins.document.empty()) {
            casting.skinNames = {doc.skins.document};
        }
        std::optional<std::string> common;
        bool allCarried = !assembly.world->built.empty() && !assembly.input.sockets.empty();
        if (allCarried) {
            for (const auto& decision : assembly.world->decisions) {
                if (!decision.rejection.empty()) {
                    continue;
                }
                std::optional<std::string> found;
                for (const auto& socket : assembly.input.sockets) {
                    if (decision.pathId != socket.path ||
                        std::ranges::find(decision.anchors, socket.root.id) == decision.anchors.end()) {
                        continue;
                    }
                    auto host = std::ranges::find_if(scene, [&](const auto& item) {
                        return item.facade && item.facade->owner == socket.owner && !item.skinNames.empty();
                    });
                    if (host != scene.end()) {
                        if (found && *found != host->skinNames.front()) {
                            allCarried = false;
                            break;
                        }
                        found = host->skinNames.front();
                    }
                }
                if (!found || (common && common != found)) {
                    allCarried = false;
                    break;
                }
                common = std::move(found);
            }
        }
        if (allCarried && common) {
            casting.skinNames = {*common};
        }
    }
}
} // namespace riot::paint
