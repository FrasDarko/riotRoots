#include "riot/runtime/levelScene.hpp"
#include "riot/core/localSeed.hpp"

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
            instance.variation = localSeed(0x5EED5C4Eu, {std::u16string_view(b.owner)});
            instance.skinNames.push_back(doc.skins.resolve(group, b.owner, {}));
            if (instance.door) {
                // A door leaf is one element in the finish of its room.
                instance.skinNames.push_back(instance.skinNames.front());
                continue;
            }
            for (const auto& p : b.shell) {
                if (instance.rearEnvelope == !p.properties.physical) {
                    instance.skinNames.push_back(doc.skins.resolve(group, b.owner, p.id));
                }
            }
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
        std::uint32_t variation{};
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
                        variation = host->variation;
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
            casting.variation = variation;
        }
    }
}
} // namespace riot::paint
