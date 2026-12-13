#include "render/src/geologyMesh.hpp"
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
void verifyGeology(const Catalog& catalog) {
    using legacyTerrain::Layer;
    for (const auto slot : {Material::Sandstone, Material::WeatheredRock, Material::Earth,
                            Material::MineralStone, Material::ScouredFace, Material::StratifiedFace}) {
        const auto& entry = catalog[size_t(slot)];
        require(entry.repeat == Repeat::Both && entry.sizeM == catalog[size_t(Material::Sandstone)].sizeM &&
                    entry.maps.contains("normal") && entry.maps.contains("height") &&
                    entry.maps.contains("roughness") && entry.reliefM > 0,
                "Incomplete shared geology registration");
    }
    // Both sides of a section boundary use the same metric phase, even near a distant origin.
    // The formula also checks that visual offsets disappear together from geometry and UVs.
    for (double start : {-10000008., 0., 8., 10000000.}) {
        legacyTerrain::Mesh part;
        part.bounds = {start, start + 8, -1, 5};
        part.strips.push_back({{start, 0}, {start + 8, 0}, {start + 8, 5}, {start, 5}, Layer::Rock});
        part.strips.push_back({{start, 5}, {start + 8, 5}, {start + 8, 6}, {start, 6}, Layer::Through});
        part.surface = {{{start, 0}, .4, .25}, {{start + 8, 0}, .6, .12}};
        const auto mesh = prepareGeology(part, catalog);
        require(mesh.batches.size() == 2 && mesh.maskCount == 0 && mesh.vertices.size() == 24 &&
                    mesh.batches.back().material == Material::Earth,
                "Incorrect terrain, soil or opening coverage");
        const double period = 16. * catalog[size_t(Material::Sandstone)].sizeM.x;
        for (const auto& v : mesh.vertices) {
            const double x = mesh.origin.x + v.x, y = mesh.origin.y + v.y;
            require(near(std::remainder(x - v.u, period), 0.) && near(std::remainder(y - v.v, period), 0.),
                    "A geological vertex lost its metric phase");
            if (v.capShift != 0.f) {
                require(near(y - v.capShift, 0.), "Decorative edge lost the contact reference");
            }
        }
    }
}
void verify(const std::filesystem::path& assets, const std::filesystem::path& file) {
    const auto catalog = loadCatalog(assets / "catalog.json");
    verifyGeology(catalog);
    legacyTerrain::Land wind;
    wind.update(legacyTerrain::Document::load(assets.parent_path() / "terrain/needles.json"),
                legacyTerrain::Style::Branched, 37, legacyTerrain::Variation::WindCarved);
    for (const auto& [key, section] : wind.sections()) {
        const auto painted = prepareGeology(*section, catalog);
        require(!painted.vertices.empty(), "Wind section lost all paint coverage");
        for (const auto& v : painted.vertices) {
            require(std::isfinite(v.u) && std::isfinite(v.v),
                    "Wind section has invalid registered coordinates");
        }
    }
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
