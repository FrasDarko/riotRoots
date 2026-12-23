#include "editing/editSession.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>

namespace {
void require(bool ok, const char* why) {
    if (!ok) {
        throw std::runtime_error(why);
    }
}
template <class F> void rejects(F run) {
    try {
        run();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Invalid planting accepted");
}
void checkGrass(const std::filesystem::path& assets) {
    using namespace prkos;
    auto file = assets / "levels/examples/nursery_grass_lab.json";
    foundry::EditSession session;
    session.replace(LevelDocument::load(file));
    auto scene = [&] {
        return paint::prepareVegetation(session.document().vegetation, 41027, session.builtGround(), assets,
                                        file);
    };
    auto original = scene();
    require(original.patches.size() == 13 && original.field.flowerCount > 0, "Surface binding");
    for (size_t i : {5u, 6u}) {
        require(original.patches[i].patch.mask.hash() == original.patches[4].patch.mask.hash(),
                "The three styles must share an identical local footprint");
    }
    require(original.patches[1].patch.components() == 2 && original.patches[2].patch.components() == 3 &&
                original.patches[3].patch.components() == 1 && original.patches[10].patch.components() == 1,
            "Terrain broke a bridge, ring, slope or seam study");
    auto& hill = original.patches.front().patch;
    auto bare = hill.bare(0, hill.surface.line.back().arc);
    require(bare >= .35 && bare <= .45, "First-view coverage");
    auto settings = session.document().vegetation;
    auto& bed = settings.patches.front();
    bed.style = "wild.grass.json";
    session.setVegetation(settings);
    auto restyled = scene();
    require(restyled.patches.front().patch.style.id == "wild" &&
                restyled.patches.front().patch.mask.hash() == hill.mask.hash(),
            "Restyle altered the mask");
    bed.strokes.push_back(grass::stamp(8, {}, .6, 1));
    session.setVegetation(settings);
    require(scene().patches.front().patch.mask.hash() != hill.mask.hash(), "Missing stamp");
    require(session.undo() && session.undo() && scene().patches.front().patch.mask.hash() == hill.mask.hash(),
            "Grass undo");
    require(session.redo() && session.redo() && session.document().vegetation == settings, "Grass redo");
    auto roundTrip = LevelDocument::parse(session.document().serialize());
    require(roundTrip.vegetation == settings, "Lost brush history");
    settings.patches.push_back(bed);
    roundTrip.vegetation = settings;
    rejects([&] { roundTrip.validate(); });
    session.replace(LevelDocument::load(assets / "levels/examples/nursery_grass_lab_100m.json"));
    auto control = scene();
    require(control.patches.size() == 1, "Control missing");
    auto& p = control.patches.front().patch;
    require(p.mask.pages.size() == 13 && std::abs(p.bare(0, 100)) < 1e-6, "Full grass control has a hole");
    size_t base = 0;
    size_t strips[3]{}, accents[3]{}, vertices[3]{};
    for (auto& [key, section] : p.slices) {
        base += section.base.indices.size() / 3;
        for (int lod = 0; lod < 3; ++lod) {
            for (auto& mesh : section.strips[lod]) {
                require(!mesh.omitted, "Unexpected control omissions");
                strips[lod] += mesh.indices.size() / 3 - mesh.accents;
                accents[lod] += mesh.accents;
                vertices[lod] += mesh.vertices.size() - mesh.accents * 3;
            }
        }
    }
    for (int i = 0; i < 3; ++i) {
        std::cout << "Grass control LOD" << i << " base " << base << " strips " << strips[i] << " vertices "
                  << vertices[i] << " accents " << accents[i] << '\n';
    }
    require(strips[0] > strips[1] && strips[1] > strips[2] && strips[2] >= 400 && !accents[1] && !accents[2],
            "Grass control LODs");
}
void check(const std::filesystem::path& assets, const std::filesystem::path& path) {
    using namespace prkos;
    auto old = LevelDocument::load(assets / "levels/examples/rock-gallery.json");
    require(!old.vegetation.inGame && old.serialize().find("vegetationV1") == std::string::npos,
            "Old level changed");
    auto future =
        LevelDocument::parse(R"({"version":3,"units":"m","vegetationV1":{"inGame":true,"futureTrait":123}})");
    future.vegetation = {};
    require(future.serialize().find("futureTrait") != std::string::npos, "Lost future planting data");
    foundry::EditSession session;
    session.replace(old);
    auto rock = session.terrain();
    auto v = old.vegetation;
    v.inGame = true;
    v.density = 1;
    v.wind = -.4;
    v.seed = 42;
    v.clearings = {{3.251, 4.52, -1, 1}};
    session.setVegetation(v);
    require(session.dirty() && session.terrain() == rock, "Rebuilt unrelated terrain");
    session.document().save(path);
    auto doc = LevelDocument::load(path);
    require(doc.vegetation == v && doc.retainedFields().empty(), "Planting round trip");
    require(session.undo() && !session.dirty() && !session.document().vegetation.inGame, "Undo planting");
    require(session.redo() && session.document().vegetation == v, "Redo planting");
    auto bad = v;
    bad.density = 1.1;
    rejects([&] { session.setVegetation(bad); });
    bad = v;
    bad.library = "../elsewhere.library.json";
    rejects([&] { session.setVegetation(bad); });
    require(session.document().vegetation == v, "Failed edit changed the level");
    GroundSurvey survey;
    survey.walks.push_back({u"ledge", {{0, 0}, {16, 0}}});
    survey.solids[u"roof"] =
        std::make_shared<const SolidRegion>(solidRegion({{6, -2}, {7, -2}, {7, -.12}, {6, -.12}}));
    buildings::Building building;
    building.floors.push_back({u"floor", {{0, 3}, {10, 3}}});
    BuiltGround ground(survey, std::span(&building, 1));
    require(ground.rockWalkCount == 1 && ground.walks.size() == 2, "Surface ownership");
    auto first = paint::prepareVegetation(v, 37, ground, assets, path);
    auto& field = first.field;
    require(field.sourceCount > 1200 && field.sourceCount < 1600, "Clearing did not remove roots");
    for (size_t j = 0; j < field.sourceCount; ++j) {
        auto r = field.roots[j];
        require(r.y == 0 && (r.x < 3.251 || r.x > 4.52), "Building floor or clearing was planted");
        if (r.x > 6.25 && r.x < 6.75) {
            require(r.height < .12, "Grass crossed roof");
        }
    }
    for (auto& [key, patches] : field.cells) {
        for (auto& patch : patches) {
            for (auto range : {patch.soil, patch.grass}) {
                for (unsigned j = 0; j < range.count; j += 3) {
                    double x = 0;
                    for (unsigned k = 0; k < 3; ++k) {
                        x += field.sections[field.indices[range.first + j + k]].root.x / 3.;
                    }
                    require(x < 3.251 || x > 4.52, "Strip or moss bridged a clearing");
                }
            }
        }
    }
    v.library = "local.library.json";
    auto file = path.parent_path() / v.library;
    vegetation::exportLibrary(first.library, file);
    auto second = paint::prepareVegetation(v, 37, ground, assets, path);
    require(field.roots == second.field.roots && field.moss == second.field.moss,
            "Custom library changed planting");
    v.seed++;
    require(field.roots != paint::prepareVegetation(v, 37, ground, assets, path).field.roots,
            "Variation seed ignored");
    v.library = "missing.library.json";
    rejects([&] { paint::prepareVegetation(v, 37, ground, assets, path); });
    require(first.assemblies.empty() && second.assemblies.empty(), "Legacy field allocated assembly rigs");
    v.library = "nursery.garden.json";
    session.setVegetation(v);
    session.document().save(path);
    auto saved = LevelDocument::load(path);
    require(saved.vegetation == v && session.undo() && session.redo(), "Garden edit round trip");
    auto garden = paint::prepareVegetation(saved.vegetation, 37, ground, assets, path);
    require(garden.assemblies.size() == 5 && garden.field.flowerCount > 0, "Missing garden species or roots");
    auto replay = paint::prepareVegetation(v, 37, ground, assets, path);
    require(garden.field.roots == replay.field.roots, "Garden placement is not repeatable");
    for (size_t i = 0; i < garden.assemblies.size(); ++i) {
        auto& source = garden.assemblies[i];
        auto& model = garden.library.flowers.at(i);
        require(model.form == source.rig.form && source.rig.mesh.empty() && !model.far.empty() &&
                    model.near.size() > model.far.size() && model.species.id == source.recipe.species.id,
                "Assembly projections lost alignment");
    }
    garden.view.scale = .1;
    vegetation::select(garden.field, garden.view);
    require(garden.view.coverage[size_t(vegetation::Plane::Ground)], "Garden did not aggregate");
    v.library = "local.assembly.json";
    auto local = path.parent_path() / v.library;
    auto custom = garden.assemblies.front().recipe;
    custom.edits["petal.1"].visible = false;
    vegetation::saveAssembly(custom, local);
    auto single = paint::prepareVegetation(v, 37, ground, assets, path);
    require(single.assemblies.size() == 1 && !single.assemblies[0].rig.find("petal.1")->visible,
            "Lost a local Nursery edit");
    v.library = "bad.garden.json";
    for (auto invalid : {R"(["../local.assembly.json"])", R"(["local.assembly.json","local.assembly.json"])",
                         R"([])", R"(["nested.garden.json"])"}) {
        std::ofstream(path.parent_path() / v.library)
            << R"({"format":"prkos.garden","version":1,"assemblies":)" << invalid << "}";
        rejects([&] { paint::prepareVegetation(v, 37, ground, assets, path); });
    }
    v.library = "../local.assembly.json";
    rejects([&] { session.setVegetation(v); });
    Camera camera;
    camera.center = {3, 4};
    Viewport view{400, 200, 800, 400};
    first.place(camera, view, 3.);
    require(first.view.centre == vegetation::Vec2{3, 4} && first.view.width == 800 &&
                first.view.scale == camera.pixelsPerMeter(view) && first.view.mossOverlay && !first.view.soil,
            "Incorrect canvas alignment");
}
} // namespace
int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected assets and scratch level");
        check(argv[1], argv[2]);
        checkGrass(argv[1]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
