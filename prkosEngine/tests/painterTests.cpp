#include "prkos/geometry/camera.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/render/detail.hpp"
#include "prkos/render/painterlyMesh.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/skinLibrary.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace prkos;
using namespace prkos::paint;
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
// A room is drawn as the terrain is: its exposed upper edges run back as faces above them, and its
// rear wall stands raised at the room's depth, cut off where the roof in front hides it. Its front
// lies walkFrontM in front of the gameplay plane, as the rock's walkable plates do, so it is drawn
// that much lower; the level's perspective sets how high the faces rise.
void depth(const std::filesystem::path& assets) {
    const auto catalog = loadCatalog(assets / "catalog.json");
    architecture::Building b;
    b.bounds = {0, 4, 0, 3.4};
    b.profiles["roof"] = {{0, .2}, {2, .6}, {4, .2}}; // a shallow valley roof over the interior
    architecture::RoomPiece rear{u"rear",
                                 {},
                                 "rear",
                                 architecture::RoomRole::Back,
                                 {true, false, false, true, true},
                                 {{0, .2}, {2, .6}, {4, .2}, {4, 3}, {0, 3}},
                                 {},
                                 {}};
    rear.depthM = 2.5;
    architecture::RoomPiece floor{u"floor",
                                  {},
                                  "floor",
                                  architecture::RoomRole::Floor,
                                  {true, true, true, true, true},
                                  {{0, 3}, {4, 3}, {4, 3.4}, {0, 3.4}},
                                  {},
                                  {}};
    floor.depthM = 2.5;
    floor.tops.push_back({{{0, 3}, {4, 3}}, 2.5, true});
    b.shell = {rear, floor};
    const double lift = Perspective{}.rise * 2.5 - walkFrontM;

    const auto front = prepareFacade(b, catalog);
    require(near(front.bounds.top, -lift) && near(facadeBounds(b).top, -lift) &&
                near(front.bounds.bottom, 3.4 + walkFrontM),
            "The bounds leave out the faces running back");
    const auto deck = std::ranges::find(front.batches, SkinRole::Deck, &Batch::role);
    require(deck != front.batches.end() && deck == front.batches.begin(),
            "The floor's face is not drawn first");
    float highest = INFINITY;
    for (auto i = deck->first; i < deck->first + deck->count; ++i) {
        const auto& v = front.vertices[i];
        highest = std::min(highest, v.y + float(front.origin.y));
        require(v.slope > 1, "The floor's face is not lit as a horizontal face");
        // Each vertex lies as far behind the room's front as it is drawn higher than it: it casts and
        // receives the sun's shadows there.
        require(near(v.depth, (3 + walkFrontM - v.y - front.origin.y) / Perspective{}.rise),
                "The floor's face does not run back in depth");
    }
    require(near(highest, 3 - lift), "The floor's face does not run back by the room's depth");
    // A face running back from a sloped roof is registered along its edge, not stretched over it.
    architecture::Building gable;
    gable.bounds = {0, 4, -2, 1};
    architecture::RoomPiece roof{u"roof",
                                 {},
                                 "roof",
                                 architecture::RoomRole::Roof,
                                 {true, true, true, true, true},
                                 {{0, 0}, {2, -2}, {4, 0}, {4, .3}, {2, -1.7}, {0, .3}},
                                 {},
                                 {}};
    roof.depthM = 2;
    roof.tops.push_back({{{0, 0}, {2, -2}}, 2, false});
    gable.shell = {roof};
    const auto pitched = prepareFacade(gable, catalog);
    bool sloped = false;
    for (size_t i = 0; i + 1 < pitched.vertices.size(); i += 3) {
        const auto &a = pitched.vertices[i], &e = pitched.vertices[i + 1];
        if (a.slope == 2.2f && e.slope == 2.2f && a.v == 0 && e.v == 0 && a.ty != 0) {
            require(near(e.u - a.u, std::hypot(e.x - a.x, e.y - a.y)), "A sloped top stretches its material");
            sloped = true;
        }
    }
    require(sloped, "The sloped roof has no face running back");
    // Its front is a thin cladding over the beam that carries it, parted by a groove.
    auto layer = [&](SkinRole role, Material material) {
        return std::ranges::any_of(pitched.batches, [&](const Batch& batch) {
            return batch.role == role && batch.material == material && batch.count > 0;
        });
    };
    require(layer(SkinRole::Roof, Material::Steel) && layer(SkinRole::Seam, Material::Reveal) &&
                layer(SkinRole::Ceiling, Material::Steel),
            "A roof's front is not a cladding over its beam");
    const Perspective steep{.rise = .6};
    const auto seen = prepareFacade(b, catalog, false, steep);
    require(near(seen.bounds.top, walkFrontM - .6 * 2.5) && near(facadeBounds(b, steep).top, seen.bounds.top),
            "The faces running back do not follow the level's view");

    const auto back = prepareFacade(b, catalog, true);
    bool raised = false;
    for (const auto& batch : back.batches) {
        for (auto i = batch.first; i < batch.first + batch.count; ++i) {
            const auto& v = back.vertices[i];
            const double x = v.x + back.origin.x, y = v.y + back.origin.y;
            const double ceiling = walkFrontM + (x < 2 ? .2 + .2 * x : .6 - .2 * (x - 2));
            require(y >= ceiling - 1e-4, "The raised rear wall shows above the roof");
            if (batch.material == Material::Wall) {
                raised |= near(v.v - v.y, back.origin.y + lift);
                require(near(v.depth, 2.5), "The rear wall does not stand at the room's depth");
            }
        }
    }
    require(raised, "The rear wall's material does not stay where it was when raised");
    // Below its sill the rear wall is a wainscot, and a profile covers the line between the two.
    auto drawn = [&](SkinRole role, Material material) {
        return std::ranges::any_of(back.batches, [&](const Batch& batch) {
            return batch.role == role && batch.material == material && batch.count > 0;
        });
    };
    require(drawn(SkinRole::Wainscot, Material::Plinth) && drawn(SkinRole::Rear, Material::Wall) &&
                drawn(SkinRole::Seam, Material::Reveal) && !drawn(SkinRole::Rear, Material::Plinth),
            "The rear wall has no wainscot below its sill");

    // A prop's rear row is drawn first, raised by its depth, darkened as a member behind the gameplay
    // plane, and kept under the floor and between the room's walls.
    b.profiles["floor"] = {{0, 3}, {4, 3}};
    architecture::RoomPiece prop{u"prop",
                                 {},
                                 "left-bearing",
                                 architecture::RoomRole::Bearing,
                                 {true, true, false, true, true},
                                 {{-.5, 3.4}, {1.5, 3.4}, {1.5, 5}, {-.5, 5}},
                                 {},
                                 {}};
    prop.depthM = .9;
    prop.rearRowM = 1.5;
    b.shell.push_back(prop);
    const auto propped = prepareFacade(b, catalog);
    require(!propped.batches.empty() && propped.batches.front().role == SkinRole::Wall,
            "A prop's rear row is not drawn before the room's faces running back");
    bool row = false;
    for (const auto& v : propped.vertices) {
        if (v.capBlend < -9.5f && v.capBlend > -19.5f) {
            row = true;
            const double x = v.x + propped.origin.x, y = v.y + propped.origin.y;
            require(y >= 3 + walkFrontM - 1e-4 && x >= -1e-4, "A prop's rear row shows above the floor");
            require(near(v.depth, 1.5), "A prop's rear row does not stand at its depth");
        }
    }
    require(row, "A prop's rear row is not drawn behind the gameplay plane");
    require(std::ranges::any_of(
                propped.batches,
                [](const Batch& batch) {
                    return (batch.role == SkinRole::Splice && batch.material == Material::Splice) ||
                           (batch.role == SkinRole::SpliceLong && batch.material == Material::SpliceLong);
                }),
            "A load-bearing member is not bolted to what it carries");
    require(std::ranges::any_of(propped.vertices, [](const Vertex& v) { return v.capBlend == -30.f; }),
            "The structure's edges catch no light");
    // A face in the gameplay plane is registered in world metres: rooms meet in one pattern.
    bool registered = false;
    for (const auto& batch : propped.batches) {
        for (auto i = batch.first; i < batch.first + batch.count; ++i) {
            const auto& v = propped.vertices[i];
            if (batch.role == SkinRole::Wall && v.capBlend > -9.5f && v.tx == 1 && v.ty == 0 &&
                v.slope == 0) {
                require(near(v.u, v.x + propped.origin.x),
                        "A wall's material is not registered in the world");
                require(v.depth == 0, "A face in the gameplay plane does not lie at the room's front");
                registered = true;
            }
        }
    }
    require(registered, "The prop has no front face");

    // A room is drawn after the room it stands on, whatever order the plan lists them in.
    auto plan = std::make_shared<architecture::Plan>();
    plan->buildings.resize(2);
    plan->buildings[0].owner = u"gallery";
    plan->buildings[0].roots = {{u"hall", {0, 0}}};
    plan->buildings[1].owner = u"hall";
    std::vector<Instance> scene;
    appendArchitecture(scene, plan);
    require(scene.size() == 2 && scene[0].facade->owner == u"hall" && scene[1].facade->owner == u"gallery",
            "A room is drawn before the room it stands on");
}
// The layered pack: clean bases, what damage reveals under each, and rust only where there is steel.
void layers(const std::filesystem::path& assets) {
    const auto pack = loadLayerPack(assets);
    require(pack.layers.size() == 8 && pack.breakup[0].id == "breakup-chips-a" &&
                pack.breakup[4].id == "breakup-blotch-a" && near(pack.breakup[4].sizeM.x, 5.12),
            "The layered pack lost its shared layers");
    const auto layer = [&](int i) { return i < 0 ? std::string() : pack.layers.at(size_t(i)).id; };
    const auto& sheet = pack.bases.at("sheet-welded-a");
    require(sheet.paintable && layer(sheet.substrates[0]) == "primer-oxide-a" &&
                layer(sheet.substrates[1]) == "steel-bare-a" &&
                layer(sheet.corrosion[0]) == "rust-surface-a" &&
                layer(sheet.corrosion[1]) == "rust-scale-a" && sheet.registration.maps.contains("id"),
            "A painted sheet does not chip to primer and steel, or does not rust");
    const auto& tile = pack.bases.at("tile-square-a");
    require(layer(tile.substrates[0]) == "backing-cement-a" && tile.substrates[1] < 0 &&
                tile.corrosion[0] < 0,
            "Tiles do not chip to their cement, or they rust");
    require(pack.bases.at("floor-checker-a").corrosion[0] >= 0 && !pack.bases.at("floor-checker-a").paintable,
            "Bare checker plate does not rust");
    require(pack.bases.at("glass-clear-a").substrates[0] < 0, "Glass reveals something under it");
    // Paint is brushed along a sheet, down a board and in dabs on tiles; bare steel is not painted. Three
    // fields of older coats let neighbouring rooms flake differently.
    require(pack.coats.size() == 3 && pack.coats[0].pixels == std::array{512, 512} &&
                near(pack.coats[0].sizeM.x, 5.12) && pack.brushwork.maps.contains("mottle"),
            "The layered pack lost its old coats or its brushwork");
    require(sheet.brushwork == 0 && pack.bases.at("rear-boards-a").brushwork == 1 && tile.brushwork == 2 &&
                pack.bases.at("floor-checker-a").brushwork < 0,
            "A base is brushed against its grain, or bare steel is painted");
    // The view's setting scales each skin's amount: none, as painted, everything.
    require(weathered(.2f, 0) == 0 && near(weathered(.2f, .5f), .2) && near(weathered(.2f, .75f), .6) &&
                weathered(.2f, 1) == 1,
            "The weathering setting does not run from none through the skin's own to everything");
}
// The skins in the repository load, and the palettes bring their image sets at the size they were
// painted at, each set once.
void skins(const std::filesystem::path& assets) {
    const auto catalog = loadCatalog(assets / "catalog.json");
    const auto library = loadSkins(assets, catalog);
    require(library.diagnostics.empty(), "A skin in the repository does not load");
    for (const auto* id : {"seed-and-sprocket-a", "seed-and-sprocket-b", "seed-and-sprocket-c",
                           "seed-and-sprocket-d", "seed-and-sprocket-e"}) {
        require(library.skins.contains(id), "A palette skin is missing");
    }
    const auto& wall = library.finish("seed-and-sprocket-a", SkinRole::Wall);
    const auto& roof = library.finish("seed-and-sprocket-a", SkinRole::Roof);
    require(wall.texture >= 0 &&
                library.finish("seed-and-sprocket-a", SkinRole::Wainscot).texture == wall.texture,
            "One image set is registered twice");
    const auto& sheet = library.textures.at(size_t(wall.texture)).registration;
    require(near(sheet.sizeM.x, 5.12) && near(sheet.sizeM.y, 5.12) && near(sheet.reliefM, .006) &&
                sheet.pixels == std::array{512, 512} && sheet.maps.contains("id"),
            "A skin's image set lost the size it was painted at");
    // The palettes paint layered bases in their own colours and weather them a little.
    require(wall.layered && wall.layers[1] >= 0 && wall.layers[2] >= 0 && wall.tint[0] > wall.tint[2] &&
                wall.weathering[1] > 0 && wall.weathering[1] < .2f,
            "A palette wall is not a painted, lightly weathered layered base");
    // Its paint has flaked to older coats of other colours, the outermost first, brushed as the base is.
    require(wall.weathering[3] > .2f && wall.brushwork == 0 && wall.coats[0] != wall.tint &&
                wall.coats[1] != wall.coats[0],
            "A palette wall does not show older coats of other colours");
    std::array<bool, 3> fields{};
    for (std::uint32_t room = 0; room < 64; ++room) {
        fields.at(coatField(SkinRole::Wall, room, 3)) = true;
    }
    require(fields == std::array{true, true, true} && coatField(SkinRole::Wall, 5, 0) == 0,
            "Rooms do not flake in each of the old-coat fields");
    // A rivet's image replaces rivets only, not the springs drawn in the same role.
    const auto& detail = library.finish("seed-and-sprocket-a", SkinRole::Detail);
    require(detail.texture >= 0 && detail.replaces(Material::Rivet) && !detail.replaces(Material::Spring),
            "A fitting's image replaces another fitting");
    // Each room keeps one of a palette's schemes: walls change between rooms, the roof does not.
    require(library.skins.at("seed-and-sprocket-a").schemes == 4, "A palette lost its room schemes");
    const auto& otherWall = library.finish("seed-and-sprocket-a", SkinRole::Wall, 1);
    require(wall.texture >= 0 && otherWall.texture >= 0 && otherWall.texture != wall.texture &&
                library.finish("seed-and-sprocket-a", SkinRole::Roof, 1).texture == roof.texture &&
                &library.finish("seed-and-sprocket-a", SkinRole::Wall, 4) == &wall,
            "Rooms do not take their own scheme");
    // A pattern starts at its own place in each room, across a profile only along it, never in a sprite.
    for (std::uint32_t room : {1u, 77u, 4096u}) {
        require(patternShift(SkinRole::Edge, room)[1] == 0 && patternShift(SkinRole::Detail, room)[0] == 0 &&
                    panelTone(SkinRole::Glass, room, 2) == std::array{1.f, 1.f, 1.f},
                "A profile or fitting lost its registration");
        for (float c : panelTone(SkinRole::Wall, room, 2)) {
            require(c > .9f && c < 1.1f, "Neighbouring sheets differ by more than a tone");
        }
    }
    require(patternShift(SkinRole::Wall, 1) != patternShift(SkinRole::Wall, 2), "Rooms repeat in step");
    // The palettes' maps carry their own gloss; a role may still polish a built-in finish, as nickel.
    require(wall.roughness == 1 && library.finish("smoked-nickel", SkinRole::Structural).roughness < 1,
            "A role's gloss is not its own");
    // Joint plates come in the palette's colours, each image on its own kind of plate.
    const auto& splice = library.finish("seed-and-sprocket-a", SkinRole::Splice);
    const auto& longer = library.finish("seed-and-sprocket-a", SkinRole::SpliceLong);
    require(splice.texture >= 0 && splice.replaces(Material::Splice) && !splice.replaces(Material::Cap) &&
                library.finish("seed-and-sprocket-a", SkinRole::Cap).replaces(Material::Cap) &&
                longer.replaces(Material::SpliceLong) && !longer.replaces(Material::Splice) &&
                library.finish("seed-and-sprocket-a", SkinRole::SpliceTall).replaces(Material::SpliceTall),
            "A joint plate's image replaces another fitting");
    // A skin without a wainscot of its own finishes it as its rear wall.
    const auto& rear = library.finish("foundry-steel", SkinRole::Rear);
    const auto& wainscot = library.finish("foundry-steel", SkinRole::Wainscot);
    require(rear.tint == wainscot.tint && rear.material == wainscot.material && rear.wear == wainscot.wear,
            "A skin without a wainscot does not repeat its rear wall");
}
/// The camera's pixels per metre decide what terrain tiles are painted at, and with it how far the painter
/// fades the rock's details: at Full within a factor of 1.43 of the screen for every scale a level is drawn
/// at, coarser by the detail asked for, and never coarser as the camera comes closer.
void tileLevels() {
    constexpr double unitsPerMetre = 24;
    int before = coarsestTileLevel;
    double logSum = 0;
    int count = 0;
    for (double pxPerMetre = 16; pxPerMetre <= 80; pxPerMetre *= 1.01) {
        const double screen = pxPerMetre / unitsPerMetre;
        const int level = terrainTileLevel(screen, Detail::Full);
        const double ratio = tilePixelsPerUnit(level) / screen;
        require(ratio >= .7 && ratio < 1.4001, "Terrain tiles are not at the screen's resolution");
        require(level >= before, "Terrain tiles become coarser as the camera comes closer");
        require(terrainTileLevel(screen, Detail::Half) == level - 1 &&
                    terrainTileLevel(screen, Detail::Quarter) == level - 2,
                "The detail does not halve the resolution of the tiles");
        before = level;
        logSum += std::log2(ratio);
        ++count;
    }
    require(std::abs(logSum / count) < .15, "Terrain tiles are finer or coarser than the screen on average");
    require(terrainTileLevel(1e-3, Detail::Full) == coarsestTileLevel &&
                terrainTileLevel(1e3, Detail::Full) == finestTileLevel,
            "The tile levels have no end");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc != 3) {
            return 2;
        }
        verify(argv[1], argv[2]);
        depth(argv[1]);
        layers(argv[1]);
        skins(argv[1]);
        tileLevels();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
