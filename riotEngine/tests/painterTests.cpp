#include "riot/geometry/camera.hpp"
#include "riot/level/levelDocument.hpp"
#include "riot/render/painterlyMesh.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace riot;
using namespace riot::paint;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-5;
}
void verify(const std::filesystem::path& assets, const std::filesystem::path& file) {
    const auto catalog = loadCatalog(assets / "catalog.json");
    const auto& plate = catalog[size_t(Material::Foot)];
    require(plate.sizeM == WorldPoint{2.1, .62} && plate.pivot == WorldPoint{.5, 1} && plate.capM == .42 &&
                plate.bolts.size() == 4,
            "C plate registration changed");
    require(catalog[size_t(Material::Glass)].maps.contains("transmission"),
            "Missing registered transmission map");
    for (const auto& material : catalog) {
        for (const auto& [role, name] : material.maps) {
            require(std::filesystem::is_regular_file(assets / name), "Missing staged map");
        }
    }
    LevelDocument document;
    document.authored.paths.push_back({u"Deck", {{-4, 1}, {4, -1}}});
    document.authored.anchors.push_back({u"Mount", {0, 6}});
    const auto source = document.serialize();
    const auto world = organic::generate(document.authored);
    const auto original = world;
    const auto mesh = prepareMesh(world, catalog);
    size_t triangles = 0;
    for (const auto& ring : world.contours) {
        triangles += ring.size() - 2;
    }
    require(mesh.maskCount == triangles * 3, "Stencil omitted a ring");
    architecture::Entrance landing;
    landing.upperLap = {{-2, .5}, {2, -.5}};
    landing.lowerLap = {{-2, .6}, {2, -.4}};
    const auto dressed = prepareMesh(world, catalog, mesh.bounds, std::span(&landing, 1));
    require(dressed.maskCount == mesh.maskCount && dressed.vertices.size() > mesh.vertices.size() &&
                dressed.batches.back().material == Material::Rivet,
            "A verified lap must add its fittings inside the original casting mask");
    for (size_t i = 0; i < mesh.maskCount; ++i) {
        require(dressed.vertices[i].x == mesh.vertices[i].x && dressed.vertices[i].y == mesh.vertices[i].y,
                "A landing fitting displaced an approved contour");
    }
    auto batch = std::find_if(mesh.batches.begin(), mesh.batches.end(),
                              [](auto b) { return b.material == Material::Deck; });
    require(batch != mesh.batches.end(), "Missing registered deck");
    const auto& left = mesh.vertices.at(batch->first);
    const auto& right = mesh.vertices.at(batch->first + 1);
    const double length = std::hypot(8., 2.);
    require(near(left.u, 0) && near(right.u, length) && near(right.tx, 8 / length) &&
                near(right.ty, -2 / length),
            "Deck lost metric arc length or tangent");
    require(near(mesh.vertices.at(batch->first + 2).v, .24), "Wrong deck cross-section");
    // Pixel density and zoom vary across views. Projected distances change while the same source metres
    // remain on these two registered endpoints.
    for (int width : {480, 900}) {
        Viewport view{width, width / 2, width, width / 2};
        for (double zoom : {.5, 2.}) {
            Camera camera{{1, -.5}, zoom};
            auto a = camera.project(world.gameplay[0].points.front(), view),
                 b = camera.project(world.gameplay[0].points.back(), view);
            require(near(std::hypot(a.x - b.x, a.y - b.y) / camera.pixelsPerMeter(view), right.u),
                    "Texture period follows display resolution");
        }
    }
    auto revised = catalog;
    revised[size_t(Material::Deck)].sizeM.y = .12;
    const auto other = prepareMesh(world, revised);
    auto newDeck = std::find_if(other.batches.begin(), other.batches.end(),
                                [](auto b) { return b.material == Material::Deck; });
    require(near(other.vertices.at(newDeck->first + 2).v, .12) && other.maskCount == mesh.maskCount,
            "Material edit failed to preserve coverage");
    document.save(file);
    auto reopened = LevelDocument::load(file);
    require(original == world && reopened.serialize() == source &&
                organic::generate(reopened.authored) == world,
            "Render preparation changed saved data or structure");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc != 3) {
            return 2;
        }
        verify(argv[1], argv[2]);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
