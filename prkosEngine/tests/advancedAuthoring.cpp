/// @file Reconstruct the recorded native authoring session and exercise a long connected assembly.
#include "prkos/level/constructionIslands.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void verifyYard(const std::filesystem::path& folder) {
    auto document = prkos::LevelDocument::load(folder / "foundry-yard.foundry.json");
    const auto locked = prkos::LevelDocument::load(folder / "locked.foundry.json");
    const auto conflict = prkos::LevelDocument::load(folder / "conflict.foundry.json");
    const auto absent = prkos::LevelDocument::load(folder / "absent.foundry.json");
    const auto suppressed = prkos::LevelDocument::load(folder / "suppressed.foundry.json");
    require(document.fieldChoices.size() == 1 && locked.fieldChoices.size() == 1,
            "Expected one retained bay");
    const auto field = document.fieldChoices.begin()->first;
    require(document.fieldChoices.at(field).lockedRole == "glass" &&
                locked.fieldChoices.at(field).variation &&
                suppressed.fieldChoices.at(field).suppressOpening && conflict.fieldChoices.contains(field) &&
                absent.fieldChoices.contains(field),
            "Recorded correction state lost its owner");

    prkos::ConstructionIslands islands;
    islands.update(document);
    require(islands.assemblies().size() == 2, "The recorded yard lost its independent primary structures");
    size_t endpoints = 0;
    prkos::organic::Id crossing;
    bool partition = false, lockedGlass = false, galleries = false;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& room : site.plan->spaces) {
            galleries |= room.profile == "hall" && room.routes.size() >= 2;
        }
        for (const auto& decision : site.plan->decisions) {
            partition |= decision.reason == "mounted-partition";
        }
        for (const auto& building : site.plan->buildings) {
            endpoints += building.entrances.size();
            for (const auto& panel : building.panels) {
                if (panel.crossing && panel.role == "portal") {
                    crossing = panel.id;
                }
                lockedGlass |= panel.id == field && panel.role == "glass" && panel.reason == "locked-role";
            }
        }
    }
    require(endpoints >= 2 && galleries && partition && lockedGlass,
            "Missing connection, nested workshop, occupied galleries or compatible lock");
    require(!crossing.empty(), "The connected route has no protected portal");
    document.fieldChoices[crossing] = {"", true, {}};
    islands.update(document);
    bool protectedRoute = false;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& decision : site.plan->decisions) {
            protectedRoute |= decision.field == crossing && decision.reason == "protected-crossing";
        }
    }
    require(protectedRoute, "A suppression request bypassed a crossing route");
    islands.update(suppressed);
    bool wall = false;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& panel : building.panels) {
                wall |= panel.id == field && panel.reason == "suppressed-opening" && panel.rim.empty();
            }
        }
    }
    require(wall, "Suppression did not leave the supported wall intact");
    islands.update(conflict);
    bool unresolved = false;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& decision : site.plan->decisions) {
            unresolved |= decision.reason == "unresolved" && decision.owner == field;
        }
    }
    require(unresolved && absent.regions.size() + 1 == document.regions.size(),
            "Missing unresolved or absent-owner evidence");
    std::cout << "two independent structures; connected endpoints=" << endpoints
              << "; mounted workshop; gallery occupancy; locked, suppressed, unresolved and restored field "
                 "verified\n";
}

void connected() {
    prkos::LevelDocument doc;
    // Routes share overlapping influence intervals even though only one authored coordinate changes.
    // A remote route witnesses physical pointer reuse independently of the component's stable key.
    for (int i = 0; i < 24; ++i) {
        auto id = doc.allocateId("route");
        doc.authored.paths.push_back({id, {{i * 4., 0}, {i * 4. + 3, 0}}});
        doc.authored.anchors.push_back({doc.allocateId("mount"), {i * 4. + 1.5, 4}});
    }
    doc.authored.paths.push_back({u"remote", {{200, 0}, {206, 0}}});
    doc.authored.anchors.push_back({u"remote root", {203, 4}});
    prkos::ConstructionIslands islands;
    islands.update(doc);
    auto remote = islands.assemblies().at(u"remote").world;
    std::cout << "sample,dependency_ms,generation_ms,union_ms,rebuilt,reused\n";
    for (int i = 0; i < 24; ++i) {
        doc.authored.paths.front().points.front().y = (i % 2) ? 0 : .125;
        const auto stats = islands.update(doc);
        require(stats.generated == 1 && stats.reused == 1 &&
                    islands.assemblies().at(u"remote").world == remote,
                "Connected edit invalidated an independent casting");
        std::cout << i << ',' << stats.dependencyMs << ',' << stats.generationMs << ',' << stats.unionMs
                  << ',' << stats.generated << ',' << stats.reused << '\n';
    }
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 1) {
        connected();
    } else {
        verifyYard(argv[1]);
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
