#include "editing/editSession.hpp"
#include "riot/procgen/legacyTerrain/compositionShape.hpp"
#include "riot/geometry/camera.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/procgen/legacyTerrain/rockSegmentation.hpp"
#include "riot/level/spatialSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <stdexcept>
namespace {
using foundry::EditSession;
using riot::LevelDocument;
using Json = nlohmann::json;
void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
template <class Operation> void rejected(Operation operation) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Invalid document or edit accepted");
}
auto result(const EditSession& s, const riot::organic::Id& id) {
    return s.islands().assemblies().at(id).world;
}
void morphologyEdits(const std::filesystem::path& folder, bool measure) {
    using Scope = EditSession::MorphologyScope;
    using Clock = std::chrono::steady_clock;
    const std::array sources{"06-landscape", "03-branches", "06-landscape", "02-platforms",
                             "06-landscape", "03-branches", "03-branches",  "06-landscape"};
    EditSession session;
    for (size_t i = 0; i < sources.size(); ++i) {
        const auto base = LevelDocument::load(folder / (std::string(sources[i]) + ".json"));
        session.replace(base);
        riot::legacyTerrain::RockComposition::Surfaces low;
        for (const double value : {0., .5, 1.}) {
            riot::TerrainMorphology prefs;
            prefs.*riot::morphologyAxes[i].value = value;
            if (i == 2) {
                prefs.guideAdherence = .25;
            }
            auto proposal = session.previewMorphology(Scope::Document, {}, prefs);
            const auto& plan = proposal.geometry().geology();
            require(plan.rejections().empty(), "Parameter sweep lost a walk");
            for (const auto& guide : base.authored.paths) {
                const auto& physical = *plan.walkProfile(guide.id);
                require(physical.front() == guide.points.front() && physical.back() == guide.points.back(),
                        "Crest endpoint drifted");
                if (prefs.guideAdherence == 1.) {
                    require(physical == guide.points, "Maximum adherence moved a guide");
                }
            }
            if (i == 4 && value == 1.) {
                const auto ridge =
                    std::ranges::find(plan.parts(), u"rock/surface-2", &riot::legacyTerrain::RockPart::id);
                require(ridge != plan.parts().end() && !ridge->mouths.empty(),
                        "High erosion lost a viable arch to oversized spring setbacks");
            }
            if (value == 0.) {
                low = plan.surfaces();
            }
            if (value == 1.) {
                require(std::ranges::any_of(plan.surfaces(),
                                            [&](const auto& entry) {
                                                return !low.contains(entry.first) ||
                                                       low.at(entry.first)->triangles !=
                                                           entry.second->triangles;
                                            }),
                        "Slider failed to affect the physical mesh");
            }
            session.commitMorphology(std::move(proposal));
            require(session.document().authored.paths == base.authored.paths &&
                        LevelDocument::parse(session.document().serialize()).morphology == prefs,
                    "Lost authored morphology");
            require(session.undo() && session.redo(), "Missing slider history");
        }
    }
    const auto remote = session.addSurface({{100., 4.}, {113., 3.}}, riot::SurfaceGenerator::Geological);
    auto remoteMesh = session.geology().surfaces().at(u"rock/" + remote);
    const auto id = session.document().authored.paths.back().id;
    session.lockFormation(id, true);
    auto prefs = riot::TerrainMorphology{};
    prefs.massiveness = .15;
    auto stale = session.previewMorphology(Scope::Brush, {}, prefs);
    auto local = session.previewMorphology(Scope::Formation, u"surface-5", prefs);
    require(local.geometry().geology().surfaces().at(u"rock/" + remote)->triangles == remoteMesh->triangles &&
                local.measurements().generated == 1,
            "Local preview rebuilt unrelated terrain");
    session.commitMorphology(std::move(local));
    rejected([&] { session.commitMorphology(std::move(stale)); });
    rejected([&] { session.reshape(id, {{100., 1.}, {113., 1.}}); });
    rejected([&] { session.previewMorphology(Scope::Formation, id, prefs); });
    const auto saved = session.document().serialize();
    session.replace(LevelDocument::parse(saved));
    require(session.document().settings.at(id).formationLocked, "Lost lock on reload");
    session.commitMorphology(session.previewMorphology(Scope::Brush, {}, prefs));
    auto added = session.addSurface({{150., 3.}, {164., 4.}}, riot::SurfaceGenerator::Geological);
    require(session.document().settings.at(added).morphology == prefs, "Brush inheritance failed");
    session.lockFormation(id, false);
    session.commitMorphology(session.previewMorphology(Scope::Formation, id, std::nullopt));
    require(!session.document().settings.at(id).morphology, "Auto failed to restore inheritance");
    prefs.perforation = 2.;
    rejected([&] { session.previewMorphology(Scope::Document, {}, prefs); });
    // Surface brush settings round-trip independently of document and formation.
    require(LevelDocument::parse(session.document().serialize()).brushMorphology ==
                session.document().brushMorphology,
            "Brush preference lost on reopen");
    EditSession mixed;
    const auto bank = mixed.addSurface({{-30., 4.}, {30., 4.}}, riot::SurfaceGenerator::Geological);
    mixed.addSurface({{-6., -1.}, {6., -1.}}, riot::SurfaceGenerator::Industrial);
    require(!mixed.islands().assemblies().begin()->second.world->built.empty(),
            "Expected a rock-supported industrial deck");
    const auto before = mixed.geology().surfaces().at(u"rock/" + bank);
    const auto revision = mixed.currentRevision();
    riot::TerrainMorphology bowed;
    bowed.guideAdherence = 0.;
    rejected([&] { mixed.previewMorphology(Scope::Formation, bank, bowed); });
    require(mixed.geology().surfaces().at(u"rock/" + bank) == before && mixed.currentRevision() == revision,
            "Rejected bearing edit disturbed the published scene");
    // Exercise a designated passage and an unmarked ravine at both ends of every slider.
    for (const bool reserved : {false, true}) {
        const riot::organic::Reservation air{u"clearance", reserved
                                                               ? riot::organic::Bounds{-3.8, -1.8, .1, 2.6}
                                                               : riot::organic::Bounds{-2.5, 1.5, -2., 11.8}};
        auto scene = LevelDocument::load(folder / (reserved ? "04-bridge.json" : "05-ravine.json"));
        if (reserved) {
            scene.authored.reservations.push_back(air);
        }
        session.replace(scene);
        for (const auto axis : riot::morphologyAxes) {
            for (const double value : {0., 1.}) {
                riot::TerrainMorphology extreme;
                extreme.*axis.value = value;
                const auto preview = session.previewMorphology(Scope::Document, {}, extreme);
                const auto& plan = preview.geometry().geology();
                require(plan.rejections().empty() &&
                            std::ranges::none_of(plan.surfaces(),
                                                 [&](const auto& entry) {
                                                     return riot::legacyTerrain::detail::blocksSpace(*entry.second,
                                                                                               air);
                                                 }),
                        "Extreme setting filled a gameplay opening");
            }
        }
    }
    if (measure) {
        session.replace(LevelDocument::load(folder / "06-landscape.json"));
        std::puts("trial,scope,preview_ms,commit_ms,rebuilt");
        for (const auto scope : {Scope::Formation, Scope::Document}) {
            for (int i = 0; i < 101; ++i) {
                riot::TerrainMorphology timing;
                timing.massiveness = i % 2 ? .23 : .78;
                const auto start = Clock::now();
                auto trial = session.previewMorphology(scope, u"surface-5", timing);
                const auto count = trial.measurements().generated;
                const auto prepared = Clock::now();
                session.commitMorphology(std::move(trial));
                const auto done = Clock::now();
                std::printf("%d,%s,%.5f,%.5f,%zu\n", i, scope == Scope::Formation ? "formation" : "document",
                            std::chrono::duration<double, std::milli>(prepared - start).count(),
                            std::chrono::duration<double, std::milli>(done - prepared).count(), count);
            }
        }
    }
}

void geologicalEdits() {
    LevelDocument doc;
    doc.authored.paths = {
        {u"floor", {{-20, 5}, {20, 5}}}, {u"left", {{-8, -3}, {-2, -3}}}, {u"right", {{1, -3}, {7, -3}}}};
    EditSession session;
    session.replace(doc);
    const auto industrial = session.islands().assemblies().size();
    session.setGeology(true, 13.);
    require(session.geology().parts().size() == 2 && session.islands().assemblies().empty(),
            "Geological mode did not share a stem");
    riot::SurfaceSettings choice;
    choice.separateStem = true;
    session.configureSurface(u"left", choice);
    require(session.geology().parts().size() == 3, "Separate stem override ignored");
    auto copy = LevelDocument::parse(session.document().serialize());
    require(copy.geological && copy.bedrockY == 13. && copy.settings.at(u"left").separateStem,
            "Authored geological settings lost on save");
    require(session.undo() && session.geology().parts().size() == 2 && session.undo() &&
                !session.document().geological && session.islands().assemblies().size() == industrial,
            "Undo failed to reconstruct both generators");
    require(session.redo() && session.redo() && session.geology().parts().size() == 3,
            "Redo lost local override");
    session.replace(copy);
    session.reserve({-1.9, .9, -3.1, 4.9});
    require(session.geology().rejections().empty() && session.geology().parts().size() == 3,
            "Independent stems obstructed a passage");
    choice.separateStem = false;
    session.configureSurface(u"left", choice);
    require(session.geology().parts().size() == 3, "Automatic fork filled a protected gap");
    auto regionDoc = session.document();
    regionDoc.regions.push_back(
        {u"clear-sky", {-8.1, -7.8, -1., 1.}, "keep-open", "auto", "gameplay", false, true, {}});
    session.replace(regionDoc);
    require(session.geology().rejections().contains(u"left") &&
                !session.geology().rejections().contains(u"right"),
            "Gameplay region failed to protect the sky above its bounds");
    // A saved contour-1 project keeps its original interpretation until an explicit upgrade.
    auto legacy = copy;
    legacy.versions.contextualGeology = false;
    session.replace(LevelDocument::parse(legacy.serialize()));
    const auto oldParts = session.geology().parts();
    require(!session.document().versions.contextualGeology, "Implicitly upgraded an old landscape");
    session.setGeology(true, legacy.bedrockY, true);
    require(LevelDocument::parse(session.document().serialize()).versions.contextualGeology &&
                session.geology().parts() != oldParts,
            "Explicit composition upgrade failed to reach the planner");
    require(session.undo() && session.geology().parts() == oldParts && session.redo() &&
                session.document().versions.contextualGeology,
            "Composition upgrade lost its revision history");
    LevelDocument empty;
    session.replace(empty);
    session.setGeology(true, 12.);
    require(session.geology().surfaces().empty(), "Empty world generated rock");
    auto id = session.addSurface({{-.1, 1}, {0, 0}, {.1, 1}});
    choice.roundingM = .025;
    session.configureSurface(id, choice);
    require(session.document().settings.at(id).roundingM == .025, "Fine rounded gameplay samples rejected");
}
void mixedEdits() {
    using riot::SurfaceGenerator;
    EditSession session;
    const auto bank = session.addSurface({{-30, 4}, {30, 4}}, SurfaceGenerator::Geological);
    const auto source = session.geology().surfaces().at(u"rock/" + bank);
    const auto face = session.islands().rockSections().at(u"rock/" + bank).layers.front();
    const auto deck = session.addSurface({{-6, -1}, {6, -1}}, SurfaceGenerator::Industrial);
    const auto& casting = *session.islands().assemblies().at(deck).world;
    require(casting.built == std::vector{deck} && !casting.decisions.front().anchors.empty(),
            "Mixed deck failed to use the grounded rock bank");
    for (const auto& root : casting.graph.nodes) {
        if (!root.anchorId.empty()) {
            require(root.position.y == 4, "Bearing escaped the authored rock contact");
        }
    }
    const auto ledge = session.addSurface({{54, 1}, {62, 1}}, SurfaceGenerator::Geological);
    require(session.geology().surfaces().at(u"rock/" + bank) == source &&
                session.islands().rockSections().at(u"rock/" + bank).layers.front() == face,
            "Unrelated editing invalidated the rock or its paint");
    const auto published = session.islands().assemblies().at(deck).world;
    const auto mixed = session.document().serialize();
    require(mixed.find("rock-seat") == std::string::npos, "Derived receiver leaked into the document");
    session.assignGenerator({bank, ledge}, SurfaceGenerator::Industrial);
    require(session.geology().parts().empty() && session.document().authored.paths.size() == 3 &&
                session.islands().assemblies().at(bank).world->built.empty(),
            "A missing rock receiver survived group conversion");
    require(session.undo() && session.document().serialize() == mixed && session.redo() && session.undo(),
            "Group assignment did not form one undoable revision");
    session.replace(LevelDocument::parse(mixed));
    require(*session.islands().assemblies().at(deck).world == *published &&
                session.geology().surfaces().at(u"rock/" + bank)->triangles == source->triangles,
            "Reload changed the mixed assembly or rock");
    const auto evidence = riot::SpatialSurvey::measure(session.document(), session.islands());
    require(!evidence.naturalFaces.empty() && !evidence.faces.empty(), "Shared survey omitted a generator");
    // Place a separate explicit root below the rock. Its casting must remain an authored draft.
    const auto buried = session.addSurface({{-4, 5.5}, {4, 5.5}}, SurfaceGenerator::Industrial);
    session.addAnchor({0, 10}, buried);
    const auto& mixedWorld = *session.islands().assemblies().begin()->second.world;
    const auto buriedDecision =
        std::ranges::find(mixedWorld.decisions, buried, &riot::organic::Decision::pathId);
    require(buriedDecision != mixedWorld.decisions.end() && !buriedDecision->rejection.empty() &&
                std::ranges::find(mixedWorld.built, deck) != mixedWorld.built.end(),
            "Buried geometry was accepted or an unrelated deck was removed");
}
std::vector<const riot::organic::Ring*> walkingProfiles(const riot::ConstructionIslands& world,
                                                        const riot::legacyTerrain::RockPart& part) {
    std::vector<const riot::organic::Ring*> walks;
    for (const auto& id : part.walks) {
        walks.push_back(world.geology().walkProfile(id));
    }
    return walks;
}
// Independently intersect orthographic rays with cached polygon triangles. Check the
// foremost height and facet classification, including samples with a second hidden surface.
void verifyPlateProjection(const riot::legacyTerrain::RockField& field) {
    using riot::legacyTerrain::PlateFace;
    const auto& map = field.relief;
    std::array<unsigned, 3> hits{};
    unsigned overlaps = 0;
    auto intersect = [&](double px, double py) {
        double front = -1, back = -1;
        PlateFace visible{};
        for (const auto& facet : field.facets) {
            const auto& p = facet.points;
            auto cross = [&](int a, int b) {
                return (p[a].x - px) * (p[b].y - py) - (p[a].y - py) * (p[b].x - px);
            };
            const double u = cross(1, 2), v = cross(2, 0), w = cross(0, 1);
            if (std::min({u, v, w}) < 0. && std::max({u, v, w}) > 0.) {
                continue;
            }
            const double sum = u + v + w;
            if (std::abs(sum) < 1e-9) {
                continue;
            }
            const double z = (u * p[0].z + v * p[1].z + w * p[2].z) / sum;
            if (z > front) {
                back = front;
                front = z;
                visible = facet.face;
            } else {
                back = std::max(z, back);
            }
        }
        if (front < 0) {
            return std::pair{0., 0.};
        }
        overlaps += back >= 0 && front - back > .025;
        ++hits[size_t(visible)];
        return std::pair{front, visible == PlateFace::Wall ? 1. : visible == PlateFace::Bevel ? .36 : 0.};
    };
    for (unsigned y = 2; y < map.height; y += 5) {
        for (unsigned x = 2; x < map.width; x += 5) {
            double height = 0, exposure = 0;
            for (const double sy : {.25, .75}) {
                for (const double sx : {.25, .75}) {
                    const auto [z, wall] =
                        intersect((x + sx) * (field.bounds.right - field.bounds.left) / map.width,
                                  (y + sy) * (field.bounds.bottom - field.bounds.top) / map.height);
                    height += .25 * z;
                    exposure += .25 * wall;
                }
            }
            const size_t i = 4 * (size_t(y) * map.width + x);
            require(std::abs(2. * map.rgba[i] / 255. - height) <= .0041 &&
                        std::abs(field.surface.rgba[i + 2] / 255. - exposure) < .0021,
                    "Polygon height or exposed fracture coverage disagrees with supersampled rays");
        }
    }
    require(std::ranges::all_of(hits, [](auto n) { return n > 0; }) && overlaps > 0,
            "Projection did not expose tops, bevels, fracture walls and overlapping plates");
}
void verifyBoundaryField() {
    using namespace riot;
    // A flat crest above a square erosion window gives exact independent distance oracles.
    legacyTerrain::RockSurface rock;
    rock.bounds = {0, 12, 0, 7};
    rock.exterior = {{0, 0}, {12, 0}, {12, 7}, {0, 7}};
    rock.holes = {{{4, 2}, {8, 2}, {8, 5}, {4, 5}}};
    const organic::Ring crest{{0, 0}, {12, 0}};
    const std::array walks{&crest};
    const std::array strips{legacyTerrain::Strip{{0, 0}, {12, 0}, {12, 7}, {0, 7}, legacyTerrain::Layer::Rock}};
    const auto field = legacyTerrain::segmentRock(rock, walks, strips, false, 27);
    verifyPlateProjection(field);
    const auto& map = field.boundary;
    const auto b = field.bounds;
    for (unsigned y = 0; y < map.height; ++y) {
        for (unsigned x = 0; x < map.width; ++x) {
            const double px = std::lerp(b.left, b.right, (x + .5) / map.width);
            const double py = std::lerp(b.top, b.bottom, (y + .5) / map.height);
            auto rectangle = [&](double l, double r, double t, double bottom) {
                const double dx = std::max({l - px, 0., px - r}), dy = std::max({t - py, 0., py - bottom});
                return dx + dy > 0 ? -std::hypot(dx, dy) : std::min({px - l, r - px, py - t, bottom - py});
            };
            const double outer = rectangle(0, 12, 0, 7), hole = rectangle(4, 8, 2, 5);
            const size_t i = 4 * (size_t(y) * map.width + x);
            const double walk = std::hypot(px - std::clamp(px, 0., 12.), py);
            require(std::abs(map.rgba[i] * 8. / 255. - 4. - std::clamp(std::min(outer, -hole), -4., 4.)) <
                            .017 &&
                        std::abs(map.rgba[i + 1] * 4. / 255. - std::min(walk, 4.)) < .009 &&
                        std::abs(map.rgba[i + 2] * 4. / 255. - std::min(std::abs(outer), 4.)) < .009 &&
                        std::abs(map.rgba[i + 3] * 4. / 255. - std::min(std::abs(hole), 4.)) < .009,
                    "Signed mask, walk, exterior or hole distance failed its metric oracle");
        }
    }
    auto alternate = legacyTerrain::segmentRock(rock, walks, strips, false, 28);
    require(alternate.boundary == field.boundary && alternate.relief != field.relief,
            "Changing the plate seed altered the mask or failed to alter the cells");
    // A crest changes shallow splits on this flat bank. Removing the walk must not
    // perturb the deep parent and child diagrams when there is no erosion opening.
    rock.holes.clear();
    const auto capped = legacyTerrain::segmentRock(rock, walks, strips, false, 27);
    const auto bare = legacyTerrain::segmentRock(rock, {}, strips, false, 27);
    int suppressed = 0, upperDark = 0, bareDark = 0;
    for (unsigned y = 0; y < capped.relief.height; ++y) {
        const auto py = std::lerp(b.top, b.bottom, (y + .5) / capped.relief.height);
        for (unsigned x = 0; x < capped.relief.width; ++x) {
            const size_t i = 4 * (size_t(y) * capped.relief.width + x);
            if (py > 1.4) {
                require(std::equal(capped.relief.rgba.begin() + i, capped.relief.rgba.begin() + i + 4,
                                   bare.relief.rgba.begin() + i),
                        "Crest changed deep bedding");
            } else if (py >= 0 && py < .45) {
                upperDark += capped.relief.rgba[i + 2];
                bareDark += bare.relief.rgba[i + 2];
                suppressed += capped.relief.rgba[i + 2] < bare.relief.rgba[i + 2];
            }
        }
    }
    require(suppressed > 0 && upperDark < bareDark, "Walking crest retained all secondary fracture depth");
    // A shelf only 55 cm deep must retain exposed rock beneath its authored walking cap.
    rock.bounds.bottom = .55;
    rock.holes.clear();
    rock.exterior[2].y = rock.exterior.back().y = .55;
    auto thinStrips = strips;
    thinStrips[0].c.y = thinStrips[0].d.y = .55;
    const auto shelf = legacyTerrain::segmentRock(rock, walks, thinStrips, false, 27);
    const auto centre =
        4 * (size_t(shelf.surface.height / 2) * shelf.surface.width + shelf.surface.width / 2);
    require(std::abs(2. * shelf.surface.rgba[centre + 3] / 255. - .42 * .55) < .005,
            "Cap depth did not respect the local solid interval");
}
// Measure only the CPU publication payload. File loading, planning, rendering and timed
// output run outside each interval so the segmentation cost can be compared across owners.
void measureRockPlates(const std::filesystem::path& file) {
    const auto doc = LevelDocument::load(file);
    riot::ConstructionIslands world;
    world.update(doc);
    for (const auto& part : world.geology().parts()) {
        const auto& face = *world.rockSections().at(part.id).layers.front();
        const auto seed = riot::localSeed(part.seed.value_or(doc.authored.seed), {part.id});
        const auto walks = walkingProfiles(world, part);
        for (int trial = 0; trial < 51; ++trial) {
            const auto start = std::chrono::steady_clock::now();
            const riot::legacyTerrain::RockBake recipe(world.rockSections().at(part.id).source, walks, face.strips,
                                                 !part.bank, seed, world.rockSections().at(part.id).contacts);
            const auto ready = std::chrono::steady_clock::now();
            const auto& field = recipe.get();
            const auto done = std::chrono::steady_clock::now();
            require(field == face.field->get() && &field == &recipe.get(),
                    "Benchmark changed or repeated the cached bake");
            std::printf("%s,%s,%d,%.3f,%.3f,%zu,%zu,%zu\n", file.stem().string().c_str(),
                        riot::idText(part.id).c_str(), trial,
                        std::chrono::duration<double, std::micro>(ready - start).count(),
                        std::chrono::duration<double, std::micro>(done - ready).count(),
                        field.relief.rgba.size() / 4,
                        field.relief.rgba.capacity() + field.boundary.rgba.capacity() +
                            field.surface.rgba.capacity() +
                            field.facets.capacity() * sizeof(riot::legacyTerrain::RockFacet),
                        field.facets.size());
        }
    }
}
void verifyRockSections(const std::filesystem::path& file) {
    const auto doc = LevelDocument::load(file);
    riot::ConstructionIslands world;
    world.update(doc);
    auto doubledArea = [](riot::WorldPoint a, riot::WorldPoint b, riot::WorldPoint c) {
        return std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
    };
    size_t supported = 0;
    for (const auto& [id, island] : world.assemblies()) {
        supported += island.world->built.size();
        for (const auto& d : island.world->decisions) {
            require(d.rejection.empty() && !d.anchors.empty(), "Unsupported gallery deck");
        }
    }
    for (const auto& part : world.geology().parts()) {
        supported += part.walks.size();
        const auto& section = world.rockSections().at(part.id);
        double reference = 0, painted = 0;
        for (const auto& t : section.source->triangles) {
            reference += doubledArea(t[0], t[1], t[2]);
        }
        for (const auto& s : section.layers.front()->strips) {
            painted += doubledArea(s.a, s.b, s.c) + doubledArea(s.a, s.c, s.d);
        }
        require(reference > 0 && std::abs(reference - painted) < 1e-7 * reference,
                "Paint sections changed the occupied G7 contour area");
        const auto& face = *section.layers.front();
        const auto& field = face.field->get();
        const auto seed = riot::localSeed(part.seed.value_or(doc.authored.seed), {part.id});
        const auto walks = walkingProfiles(world, part);
        require(field == riot::legacyTerrain::segmentRock(*section.source, walks, face.strips, !part.bank, seed,
                                                    section.contacts),
                "Distance and relief fields changed on identical input");
        for (const auto* map : {&field.boundary, &field.relief, &field.surface}) {
            require(map->rgba.size() == 4ull * map->width * map->height && map->width >= 2 &&
                        map->height >= 2,
                    "Malformed cached field");
        }
        // Both owners must select the same world-space material at a bearing midpoint. Their
        // independent atlas origins, sizes and seeds may differ.
        for (const auto& bearing : section.contacts) {
            for (size_t i = 1; i < bearing.size(); ++i) {
                const auto p = std::midpoint(bearing[i - 1].x, bearing[i].x);
                const auto q = std::midpoint(bearing[i - 1].y, bearing[i].y);
                const auto b = field.bounds;
                const auto x = unsigned((p - b.left) * field.relief.width / (b.right - b.left));
                const auto y = unsigned((q - b.top) * field.relief.height / (b.bottom - b.top));
                require(x < field.relief.width && y < field.relief.height &&
                            field.relief.rgba[4 * (size_t(y) * field.relief.width + x) + 3] == 255,
                        "A shared bearing retained a discontinuous owner-local material");
            }
        }
        for (size_t i = 0; i < part.walks.size(); ++i) {
            const auto& profile = *world.geology().walkProfile(part.walks[i]);
            require(!section.layers[i + 1]->field, "Segmentation reached the walking band");
            for (const auto& station : section.layers[i + 1]->surface) {
                const auto y = riot::sampleSurface(profile, station.contact.x);
                require(y && std::abs(*y - station.contact.y) < 1e-9 && station.frontM >= 0 &&
                            station.rearM >= 0,
                        "Visual depth moved the walking line");
            }
        }
    }
    require(supported == doc.authored.paths.size(), "A gallery walk was duplicated or unsupported");
    require(world.update(doc).generated == 0, "Unchanged mixed document rebuilt geometry");
    if (file.stem() == "01-slender-platforms") {
        // Moving only the west cap relocates its contact on the same approved bank. Repaint
        // that receiver and the edited cap, preserving the independent eastern material cache.
        const auto bank = world.rockSections().at(u"rock/valley-floor");
        const auto east = world.rockSections().at(u"rock/east-cap").layers.front();
        const auto& west = world.rockSections().at(u"rock/west-cap");
        require(!west.contacts.empty() &&
                    std::ranges::find(bank.contacts, west.contacts.front()) != bank.contacts.end(),
                "The cap and receiver did not share their surveyed bearing");
        auto edited = doc;
        for (auto& path : edited.authored.paths) {
            if (path.id == u"west-cap") {
                for (auto& p : path.points) {
                    p.x += .23;
                }
            }
        }
        world.update(edited);
        const auto& changed = world.rockSections().at(u"rock/valley-floor");
        require(changed.contacts != bank.contacts && changed.layers.front() != bank.layers.front() &&
                    changed.source == bank.source &&
                    world.rockSections().at(u"rock/east-cap").layers.front() == east,
                "A moved bearing did not limit repainting to the touching owners");
    }
    if (file.stem() == "03-bank") {
        const auto owner = world.geology().parts().front().id;
        const auto prior = world.rockSections().at(owner).layers;
        const auto b = prior.front()->bounds;
        const double x = std::midpoint(b.left, b.right);
        auto edited = doc;
        edited.authored.reservations.push_back({u"overhead", {x - 1., x + 1., b.top - .9, b.top - .15}});
        world.update(edited);
        const auto& layers = world.rockSections().at(owner).layers;
        require(layers.front() == prior.front() && layers.at(1) != prior.at(1),
                "A clearance-only edit did not retain the segmented face and update its tread");
    }
}
void reconstructed(const LevelDocument& doc) {
    const auto bytes = doc.serialize();
    auto reopened = LevelDocument::parse(bytes);
    require(reopened.serialize() == bytes, "Serialized authored intent changed after reopening");
    riot::ConstructionIslands original, restored;
    original.update(doc);
    restored.update(reopened);
    require(original.assemblies().size() == restored.assemblies().size(), "Island count changed");
    for (const auto& [id, a] : original.assemblies()) {
        const auto& b = restored.assemblies().at(id);
        require(a.input == b.input && a.required == b.required && *a.world == *b.world,
                "Reconstruction changed geometry, graph or decisions");
    }
}
void documents(const std::filesystem::path& dir) {
    LevelDocument empty;
    reconstructed(empty);
    auto raw = Json::parse(empty.serialize());
    auto invalid = [&](const char* key, Json value) {
        auto broken = raw;
        broken[key] = std::move(value);
        rejected([&] { LevelDocument::parse(broken.dump()); });
    };
    invalid("version", 4);
    invalid("version", 2);
    invalid("units", "px");
    invalid("paths", nullptr);
    rejected([] { LevelDocument::parse("{"); });
    rejected([] { LevelDocument::parse(R"({"version":3,"version":2})"); });
    auto wrong = raw;
    wrong["generation"]["structure"] = "4.1";
    rejected([&] { LevelDocument::parse(wrong.dump()); });
    auto doc = LevelDocument::load(dir / "workshop.json");
    auto original = Json::parse(doc.serialize());
    original["futureExtension"] = {{"id", "surface-1"}, {"value", 1}};
    original["paths"][0]["points"][0]["socket"] = "retained";
    original["architectureOverrides"] = {{"wall", "glass"}};
    original["elementOverrides"]["Podest"] = {{"variant", 15}, {"future", true}};
    original["externalModules"] =
        Json::array({{{"id", "gantry"},
                      {"resource", "test/gantry"},
                      {"positionM", {{"x", 0}, {"y", 5}}},
                      {"rotationRad", 0},
                      {"anchors", Json::array({{{"id", "socket"}, {"x", 1}, {"y", 0}}})}}});
    doc = LevelDocument::parse(original.dump());
    require(doc.allocateId("surface") == u"surface-2", "Allocator collided with retained owner");
    doc.authored.paths[0].points.front().y += .5;
    doc.settings.at(u"Podest").variant = 80;
    doc.settings.at(u"Podest").roundingM = .15;
    doc.beds.front().top += .2;
    auto saved = Json::parse(doc.serialize());
    require(saved["futureExtension"] == original["futureExtension"] &&
                saved["environment"] == original["environment"] &&
                saved["architectureOverrides"] == original["architectureOverrides"] &&
                saved["paths"][0]["points"][0]["socket"] == "retained" &&
                saved["elementOverrides"]["Podest"]["future"] == true,
            "Opaque legacy data lost");
    require(saved["elementOverrides"]["Podest"]["variant"] == 80 &&
                saved["foundationBeds"][0]["top"] == 5.2 && saved["paths"][0]["rounding"] == .15,
            "Typed settings not persisted");
    require(doc.moduleMounts().at(0).position == riot::WorldPoint{1, 5}, "Module socket misplaced");
    reconstructed(doc);
    std::reverse(doc.authored.paths.begin(), doc.authored.paths.end());
    reconstructed(doc);
    auto platform = LevelDocument::load(dir / "platform.json");
    EditSession s;
    s.replace(platform);
    require(result(s, platform.authored.paths[0].id)->built.size() == 1,
            "Confirmed bed failed to carry legacy platform");
    platform.beds.clear();
    s.replace(platform);
    require(result(s, platform.authored.paths[0].id)->decisions.front().rejection == "no-anchor",
            "Reference ground invented a foundation");
    auto duplicate = original;
    duplicate["paths"][1]["id"] = duplicate["paths"][0]["id"];
    rejected([&] { LevelDocument::parse(duplicate.dump()); });
}
void sharedDependencies() {
    LevelDocument doc;
    doc.authored.paths = {{u"front", {{-2, 0}, {2, 0}}}, {u"rear", {{-2, 0}, {2, 0}}}};
    doc.settings[u"rear"].rear = true;
    riot::ConstructionIslands islands;
    require(islands.update(doc).generated == 2, "Depth layers merged");
    doc.authored.anchors.push_back({u"shared", {0, 5}});
    require(islands.update(doc).generated == 2, "Shared physical mount missed a plane");
    doc.authored.reservations.push_back({u"cut", {-1, 1, -1, 1}});
    doc.reservationLayers[u"cut"] = "background";
    require(islands.update(doc).reused == 1 && islands.assemblies().at(u"rear").world->built.empty(),
            "Background reservation affected wrong planes");
    doc.reservationLayers[u"cut"] = "gameplay";
    require(islands.update(doc).generated == 1 && islands.assemblies().at(u"front").world->built.empty(),
            "Gameplay reservation missed front plane");
}
void bearingIdentity() {
    LevelDocument doc;
    doc.authored.paths = {{u"deck", {{-1, 0}, {1, 0}}}};
    doc.beds = {{u"bed", -2.5, 2.5, 5, 1}};
    riot::ConstructionIslands islands;
    islands.update(doc);
    const auto id = islands.assemblies().at(u"deck").input.anchors.at(0).id;
    doc.authored.anchors.push_back({id, {200, 5}});
    islands.update(doc);
    require(islands.assemblies().at(u"deck").world->built.empty(),
            "Distant explicit owner aliased a derived bed station");
    doc.authored.anchors.clear();
    doc.beds = {{u"bed", -1000, 1000, 5, 1}};
    doc.authored.paths.push_back({u"long draft", {{0, -2}, {900, -2}}});
    islands.update(doc);
    const auto& assembly = islands.assemblies().at(u"deck");
    require(assembly.input.anchors.size() < 5 &&
                assembly.world->decisions.back().rejection == "organic-range",
            "Overlong profile exhausted the valid deck's bed station budget");
}
void edits(const std::filesystem::path& file) {
    EditSession s;
    auto left = s.addSurface({{-2, -1}, {1, -1}});
    require(result(s, left)->decisions.front().rejection == "no-anchor", "Unsupported intent disappeared");
    s.addAnchor({0, 5});
    auto accepted = result(s, left);
    require(accepted->built.size() == 1, "Mount did not commit a support");
    auto right = s.addSurface({{23, 0}, {26, -.5}});
    s.addAnchor({24, 5});
    auto distant = result(s, right);
    require(distant->built.size() == 1 && s.stats().generated == 1 && s.stats().reused == 1,
            "Independent assembly not isolated");
    s.reshape(left, {{-3, -2}, {1, -1}});
    require(result(s, right) == distant, "Remote result replaced by endpoint edit");
    auto moved = result(s, left);
    s.reshape(left, {{-2, -1}, {2, 0}});
    require(s.undo() && *result(s, left) == *moved, "Move undo changed full result");
    require(s.redo() && s.undo(), "Redo or undo unavailable");
    auto bridge = s.addSurface({{9, -2}, {11, -2}});
    require(!s.redo(), "A new edit retained the abandoned redo branch");
    require(s.islands().assemblies().size() == 1 && s.stats().generated == 1,
            "Intervals failed to merge through a bridge");
    s.erase(bridge);
    require(s.islands().assemblies().size() == 2 && s.stats().generated == 2 && *result(s, right) == *distant,
            "Disconnect failed to reconstruct independent islands");
    s.reserve({-.2, .2, 1, 3});
    require(s.stats().generated == 1 && s.stats().reused == 1, "Local reservation rebuilt remote island");
    s.reserve({-2, 26, -1.5, -.5});
    require(s.stats().generated == 2, "Spanning reservation did not invalidate both");
    const auto mountId = s.document().authored.anchors.front().id;
    const auto spaceId = s.document().authored.reservations.back().id;
    const auto original = s.document().serialize();
    s.translate(mountId, {1, 2});
    require(s.document().authored.anchors.front().position == riot::WorldPoint{1, 7},
            "Mount translation failed");
    s.translate(spaceId, {2, 3});
    require(s.document().authored.reservations.back().bounds.left == 0, "Reservation translation failed");
    s.erase(mountId);
    s.erase(spaceId);
    require(s.document().authored.anchors.size() == 1 && s.document().authored.reservations.size() == 1,
            "Element removal failed");
    for (int i = 0; i < 4; ++i) {
        require(s.canUndo() && s.undo(), "Missing element edit history");
    }
    require(s.canRedo() && s.document().serialize() == original, "Element undo lost authored data");
    s.setSeed(91);
    require(s.stats().generated == 2, "Global seed missed an island");
    auto before = s.document().serialize();
    rejected([&] { s.reshape(left, {{1, 0}, {0, 0}}); });
    require(before == s.document().serialize(), "Failed edit changed document");
    s.document().save(file);
    s.markSaved();
    auto savedWorld = result(s, right);
    auto opened = LevelDocument::load(file);
    require(opened.serialize() == before, "Disk save changed authored intent");
    reconstructed(opened);
    s.erase(right);
    require(s.dirty() && s.undo() && !s.dirty() && *result(s, right) == *savedWorld,
            "Deleting then undoing failed");
    s.document().save(file);
    s.replace(opened);
    require(!s.undo() && !s.redo() && !s.dirty(), "Open retained old history");
    const auto fixed = result(s, right);
    riot::Viewport view{800, 600, 1600, 1200};
    riot::Camera camera;
    camera.pan({20, 30}, view);
    camera.zoomAt({180, 90}, -3, view);
    view = {700, 300, 700, 300};
    camera.project({1, 2}, view);
    require(result(s, right) == fixed, "Camera changed world");
    auto scoped = s.document();
    scoped.settings[left].requiredAnchor = u"missing";
    s.replace(scoped);
    require(result(s, left)->decisions.back().rejection == "missing-anchor", "Pinned mount ignored");
    auto tooLong = s.addSurface({{200, 0}, {310, 0}});
    require(result(s, tooLong)->decisions.front().rejection == "organic-range",
            "Overlong authored intent hidden");
}
void roomPassageEdits(bool measure = false) {
    EditSession session;
    LevelDocument base;
    base.beds = {{u"quay", -20, 22, 3., 1.}, {u"annex", 98, 120, 3., 1.}};
    session.replace(base);
    const auto remote = session.addRegion({100, 115, -3, 3}, "storage", true);
    const auto remotePlan = session.islands().architectureSites().at(remote).plan;
    const auto west = session.addRegion({-8, 0, -3, 3}, "hall", true);
    const auto east = session.addRegion({0, 8, -3, 3}, "workshop", true);
    auto room = [&](const auto& id) {
        return *std::ranges::find(session.document().regions, id, &riot::architecture::Region::id);
    };
    auto clearance = [&](const auto& owner, const auto& peer) {
        for (const auto& [key, site] : session.islands().architectureSites()) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& o : building.openings) {
                    if (!o.window && o.owner == owner && o.peer == peer) {
                        return o.boundary == "floor" ? o.b.x - o.a.x : o.b.y - o.a.y;
                    }
                }
            }
        }
        return 0.;
    };
    const auto intent = room(west).envelope->passages;
    require(intent.size() == 1 && intent.front().peer == east && intent.front().side == "right" &&
                intent.front().clearanceM == clearance(west, east),
            "Automatic passage was not measured and retained");
    const auto joined = session.document().serialize();
    auto extended = Json::parse(joined);
    auto& joint = extended["environment"]["areas"][1]["roomEnvelopeV1"]["passages"][0];
    joint["extension"] = "bearing survey";
    require(Json::parse(LevelDocument::parse(extended.dump()).serialize()) == extended,
            "Passage extension was lost on roundtrip");
    joint["clearanceM"] = 0;
    rejected([&] { LevelDocument::parse(extended.dump()); });
    session.translate(east, {1.5, 0});
    require(clearance(west, east) == 0 && room(west).envelope->passages == intent,
            "Moving the room erased the missing passage");
    const auto separated = session.document().serialize();
    require(session.undo() && session.document().serialize() == joined && session.redo() &&
                session.document().serialize() == separated,
            "Room geometry and connection history diverged");
    require(session.islands().architectureSites().at(remote).plan == remotePlan,
            "Local room edit rebuilt the distant annex");
    session.replace(LevelDocument::parse(separated));
    session.translate(east, {-1.5, 0});
    require(clearance(west, east) == intent.front().clearanceM,
            "Reconnecting after reload lost the aperture");
    auto close = room(east);
    close.envelope->boundaries["left"].opening = "closed";
    session.updateRegion(close);
    require(!clearance(west, east) && room(west).envelope->passages.empty(),
            "Explicit closure retained a ghost requirement");
    session.undo();
    const auto upper = session.addRegion({0, 8, -7, -3}, "storage", true);
    require(!clearance(upper, east), "Stacking alone cut the walking slab");
    auto next = room(upper);
    next.envelope->boundaries["floor"].opening = "shaft";
    session.updateRegion(next);
    require(clearance(upper, east) > 1. && room(upper).envelope->passages.size() == 1,
            "Shaft relationship missing");
    session.erase(east);
    require(room(upper).envelope->passages.empty() && room(west).envelope->passages.empty() && session.undo(),
            "Deleted room left an orphaned relationship");
    auto tower = room(west);
    tower.bounds.top = -9.;
    session.updateRegion(tower);
    std::set<riot::organic::Id> neighbours;
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            if (building.owner == west) {
                for (const auto& piece : building.shell) {
                    if (piece.boundary == "right") {
                        neighbours.insert(piece.peer);
                    }
                }
            }
        }
    }
    require(neighbours.contains(east) && neighbours.contains(upper) &&
                neighbours.contains(riot::organic::Id{}),
            "Partial-height seam lost an exterior interval or a neighbouring storey");
    session.undo();
    // Build the rooms first, then draw their common footing. The footing edit owns both the new
    // support and the newly valid passage, including when both are undone.
    EditSession late;
    late.addRegion({-8, 0, -3, 3}, "hall", true);
    late.addRegion({0, 8, -3, 3}, "workshop", true);
    require(late.document().regions.front().envelope->passages.empty(), "Unsupported rooms invented access");
    late.addSurface({{-12, 3}, {12, 3}}, riot::SurfaceGenerator::Geological);
    require(late.document().regions.front().envelope->passages.size() == 1 && late.undo() &&
                late.document().regions.front().envelope->passages.empty() && late.redo() &&
                late.document().regions.front().envelope->passages.size() == 1,
            "Footing edit lost passage history");
    if (measure) {
        const auto remoteBefore = session.islands().architectureSites().at(remote).plan;
        std::vector<double> samples;
        for (int i = 0; i < 120; ++i) {
            auto resize = room(west);
            resize.bounds.left = (i % 2) ? -8. : -8.5;
            const auto start = std::chrono::steady_clock::now();
            session.updateRegion(resize);
            samples.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            require(clearance(west, east) == intent.front().clearanceM &&
                        session.islands().architectureSites().at(remote).plan == remoteBefore,
                    "Resize changed passage or distant site");
        }
        std::ranges::sort(samples);
        std::printf("120 commits, three connected rooms and a remote annex. Resize latency (ms) p50 %.3f, "
                    "p95 %.3f, p99 %.3f, max %.3f. Remote plan reused 120/120.\n",
                    samples[59], samples[113], samples[118], samples.back());
    }
}
void functionalEdits() {
    LevelDocument doc;
    doc.beds = {{u"West", -27, 27, 5, 1}, {u"East", 80, 130, 5, 1}};
    doc.authored.paths = {{u"West gallery", {{-18, 1}, {12, 0}}}, {u"East gallery", {{85, 1}, {120, 1}}}};
    EditSession session;
    session.replace(doc);
    const auto west = session.addRegion({-20, 21, -21, 5});
    const auto east = session.addRegion({83, 124, -21, 5});
    const auto& sites = session.islands().architectureSites();
    auto remote = sites.at(east).plan;
    auto primary = result(session, u"West gallery");
    require(!sites.at(west).plan->buildings.empty(), "Independent workshop roof lacked real bearings");
    const auto& h = sites.at(west).plan->buildings.front();
    auto frame = h.frame;
    auto field = h.panels.front().id;
    session.correctField(field, "solid");
    require(sites.at(west).plan->buildings.front().panels.front().role == "solid",
            "Field override lost its identity");
    require(sites.at(east).plan == remote && result(session, u"West gallery") == primary &&
                sites.at(west).plan->buildings.front().frame == frame &&
                session.stats().architecture.framesBuilt == 0,
            "Local correction invalidated unrelated outputs");
    auto corrected = session.document().serialize();
    auto region = session.document().regions.front();
    region.bounds.left -= 1.75;
    region.bounds.top += 1.25;
    session.updateRegion(region);
    require(sites.at(east).plan == remote && session.stats().generated == 0,
            "Region resize reached remote structure");
    session.erase(west);
    require(sites.size() == 1 && session.undo() && session.undo() &&
                session.document().serialize() == corrected,
            "Undo failed to recover stable corrected field");
    require(session.redo() && session.undo(), "Region redo failed");
    session.replace(LevelDocument::parse(corrected));
    require(sites.at(west).plan->buildings.front().panels.front().id == field,
            "Reopened field identity changed");
    session.correctField(field, "");
    require(session.document().fieldCorrections.empty(), "Automatic selection retained an override");
    // A role lock follows the historical field key, including the room and both axis owners.
    auto matching = [&]() -> const riot::architecture::Panel* {
        for (const auto& [id, site] : sites) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& panel : building.panels) {
                    if (panel.id == field) {
                        return &panel;
                    }
                }
            }
        }
        return nullptr;
    };
    require(matching() && !matching()->crossing && matching()->daylightEligible,
            "Expected an optional lit field");
    auto automatic = matching()->role;
    session.setFieldChoice(field, "", {automatic, false, 73});
    auto locked = session.document().serialize();
    auto recess = matching()->recess;
    session.setSeed(4242);
    require(!matching() && session.document().fieldChoices.contains(field),
            "A changed bearing axis must leave the original correction unresolved");
    session.setSeed(38);
    require(matching() && matching()->role == automatic && matching()->recess == recess,
            "Compatible lock or opening seed lost");
    auto peer = sites.at(east).plan;
    session.setFieldChoice(field, "", {"", true, {}});
    require(matching() && matching()->role == "solid" && matching()->rim.empty() &&
                sites.at(east).plan == peer && session.stats().changedStructures.empty() &&
                session.stats().changedSites == std::vector{west},
            "Suppression escaped its field dependencies");
    require(session.undo() && matching()->role == automatic && session.redo() && matching()->role == "solid",
            "Suppression history mismatch");
    session.correctField(field, "");
    require(session.document().fieldChoices.empty() && matching()->role == automatic,
            "Reset retained a hidden lock");
    session.replace(LevelDocument::parse(locked));
    require(matching() && matching()->role == automatic && matching()->recess == recess,
            "Reopen lost local variation");
    auto moved = session.document().regions.front();
    moved.bounds.top -= .25;
    session.updateRegion(moved);
    require(matching() && matching()->role == automatic, "A compatible resize lost the lock");
    session.translateMany({west, u"West gallery"}, {.1, 0});
    require(matching() && session.undo() && session.document().regions.front().bounds == moved.bounds,
            "Group movement was not one transaction");
    auto bridge = session.addSurface({{13, 0}, {84, 0}});
    require(session.islands().assemblies().size() == 1 && session.document().fieldChoices.contains(field),
            "Merge discarded choice");
    session.erase(bridge);
    require(session.islands().assemblies().size() == 2 && matching() && matching()->role == automatic,
            "Split failed to recover field identity");
    moved.purpose = "passage";
    session.updateRegion(moved);
    require(!matching() && session.document().fieldChoices.contains(field),
            "Closed a protected open passage");
    const auto& records = sites.at(west).plan->decisions;
    require(std::any_of(records.begin(), records.end(),
                        [&](const auto& d) { return d.owner == field && d.reason == "unresolved"; }),
            "Incompatible choice lacked a diagnostic");
    session.erase(west);
    auto unresolved = session.document().serialize();
    require(LevelDocument::parse(unresolved).fieldChoices.contains(field) && session.undo() &&
                session.undo() && matching(),
            "Absent field did not survive save or restore");
    auto future = Json::parse(locked);
    future["nativeFieldChoicesV1"][riot::idText(field)]["future"] = 42;
    session.replace(LevelDocument::parse(future.dump()));
    rejected([&] { session.correctField(field, ""); });
    require(Json::parse(session.document().serialize())["nativeFieldChoicesV1"] ==
                future["nativeFieldChoicesV1"],
            "Unknown field-choice extension changed");
    auto opaque = Json::parse(corrected);
    for (const auto& table :
         {Json::array({"future-table"}), Json{{riot::idText(field), Json{{"futureRole", "screen"}}}}}) {
        opaque["organicFields"] = table;
        session.replace(LevelDocument::parse(opaque.dump()));
        rejected([&] { session.correctField(field, "solid"); });
        require(Json::parse(session.document().serialize()).at("organicFields") == table && !session.dirty(),
                "Editing a retained field format corrupted source data or created edit history");
    }
    // A suspended surveyed slab is decoration until a rock and every intermediate shelf carry it.
    // The declaration order deliberately lists the upper slab first.
    auto survey = Json::parse(doc.serialize());
    survey["foundationBeds"] = Json::array();
    auto solid = [](std::string id, std::string kind, double top, double bottom) -> Json {
        return {{"id", id},
                {"kind", kind},
                {"bounds", {{"left", -27}, {"right", 27}, {"top", top}, {"bottom", bottom}}}};
    };
    auto& solids = survey["environment"]["solids"];
    solids = Json::array({solid("Upper", "slab", 5, 6), solid("Base", "barrier", 6, 7)});
    session.replace(LevelDocument::parse(survey.dump()));
    require(result(session, u"West gallery")->built.empty(), "An unsupported slab became a foundation");
    solids.push_back(solid("Ground", "rock", 7, 9));
    session.replace(LevelDocument::parse(survey.dump()));
    const auto& mounts = session.islands().assemblies().at(u"West gallery").input.anchors;
    require(
        std::any_of(mounts.begin(), mounts.end(), [](const auto& mount) { return mount.position.y == 5; }),
        "Rooted stacked survey failed to expose the upper bearing surface");
    auto old = Json::parse(corrected);
    old["generation"]["architecture"] = "industrija-1.2";
    session.replace(LevelDocument::parse(old.dump()));
    require(sites.empty() &&
                Json::parse(session.document().serialize()).at("environment") == old.at("environment"),
            "Historical architecture silently activated or discarded");
    rejected([&] { session.addRegion({0, 5, 0, 5}); });
}
void spatialReference(const std::filesystem::path& fixtures) {
    std::ifstream input(fixtures.parent_path() / "spatial-survey.json");
    const auto reference = Json::parse(input);
    auto raw = Json::parse(LevelDocument{}.serialize());
    raw["foundationY"] = 7;
    raw["environment"]["solids"] = reference.at("input");
    raw["environment"]["reservations"] = reference.at("reservations");
    EditSession session;
    session.replace(LevelDocument::parse(raw.dump()));
    auto survey = riot::SpatialSurvey::measure(session.document(), session.islands());
    require(survey.spaces.size() == reference.at("regions").size(),
            "Measured volume count differs from reference");
    for (const auto& expected : reference.at("regions")) {
        // Read each field as text first: comparing std::string with a JSON value directly is
        // ambiguous under C++20 reversed operators in newer nlohmann/json releases.
        const auto text = [&](const char* field) { return expected.at(field).get<std::string>(); };
        const auto space = std::find_if(survey.spaces.begin(), survey.spaces.end(),
                                        [&](const auto& s) { return s.key == text("id"); });
        require(space != survey.spaces.end() && space->classification == text("type") &&
                    space->floor == text("floor") && space->ceiling == text("ceiling") &&
                    space->leftOpening == expected.at("left").get<double>() &&
                    space->rightOpening == expected.at("right").get<double>(),
                "Stable volume, boundaries or side evidence differ from JavaScript");
    }
    require(!survey.growth.empty() && !survey.faces.empty(), "Missing soil or attachment evidence");
    auto conflicts = Json::array();
    for (const auto& c : survey.conflicts) {
        conflicts.push_back({riot::idText(c.object), riot::idText(c.reservation), c.effect});
    }
    require(conflicts == reference.at("conflicts"),
            "Transverse passages and partial geometric overlaps differ from the integrated survey");
    const auto key = survey.spaces.front().key;
    session.classifySpace(key, "ServiceArea");
    auto reopened = LevelDocument::parse(session.document().serialize());
    require(riot::SpatialSurvey::measure(reopened, session.islands()).spaces.front().classification ==
                "ServiceArea",
            "Lost manual survey label");
    session.undo();
    require(session.document().spatialOverrides.empty(), "Survey classification was not one undo step");
    session.replace({});
    const auto route = session.addSurface({{0, 2}, {3, 0}, {6, 2}});
    riot::SurfaceSettings settings;
    settings.roundingM = 3;
    settings.seed = riot::localSeed(session.document().authored.seed, {route, u"terrain"}) % 1000000;
    session.configureSurface(route, settings);
    const auto& curve = session.islands().assemblies().at(route).input.paths.front().points;
    require(curve.size() > 3 && *riot::sampleSurface(curve, 3) > .4 &&
                curve == riot::roundedSurface(session.document().authored.paths.front().points, 3),
            "Editable and generated rounded tread diverged");
    session.setSeed(89);
    require(session.document().settings.at(route).seed == riot::localSeed(89, {route, u"terrain"}) % 1000000,
            "Imported automatic route seed became a local override");
    session.addAnchor({3, 5}, route);
    require(session.document().settings.at(route).requiredAnchor ==
                session.document().authored.anchors.back().id,
            "New bearing was not pinned");
    session.undo();
    require(session.document().authored.anchors.empty() &&
                session.document().settings.at(route).requiredAnchor.empty(),
            "Creating and pinning a bearing needed more than one undo");
    auto region = session.addRegion({-1, 7, -3, 6}, "tower");
    require(session.document().regions.back().id == region &&
                session.document().regions.back().purpose == "tower",
            "Region creation discarded the preselected purpose");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--room-edit-bench") {
            roomPassageEdits(true);
            return 0;
        }
        if (argc >= 3 && std::string_view(argv[1]) == "--morphology") {
            morphologyEdits(argv[2], argc == 4);
            return 0;
        }
        if (argc >= 3 && std::string_view(argv[1]) == "--plate-bench") {
            std::puts("layout,owner,trial,recipe_us,generation_us,relief_texels,capacity_bytes,triangles");
            for (int i = 2; i < argc; ++i) {
                measureRockPlates(argv[i]);
            }
            return 0;
        }
        if (argc >= 3 && std::string_view(argv[1]) == "--mixed") {
            verifyBoundaryField();
            mixedEdits();
            for (int i = 2; i < argc; ++i) {
                verifyRockSections(argv[i]);
            }
            return 0;
        }
        if (argc < 3) {
            throw std::runtime_error("Expected fixture directory and output file");
        }
        spatialReference(argv[1]);
        auto points =
            Json::parse(LevelDocument::load(std::filesystem::path(argv[1]) / "platform.json").serialize());
        auto& vertices = points["paths"][0]["points"];
        vertices[1]["socket"] = "original";
        EditSession topology;
        topology.replace(LevelDocument::parse(points.dump()));
        const auto route = topology.document().authored.paths.front();
        topology.editVertex(route.id, 1,
                            riot::WorldPoint{(route.points[0].x + route.points[1].x) / 2, route.points[0].y});
        auto split = Json::parse(topology.document().serialize())["paths"][0]["points"];
        require(!split[1].contains("socket") && split[2]["socket"] == "original",
                "Inserted vertex inherited another vertex's extension");
        topology.editVertex(route.id, 1, std::nullopt);
        require(Json::parse(topology.document().serialize())["paths"][0]["points"] == vertices &&
                    topology.undo() && topology.redo(),
                "Vertex removal lost source metadata or history");
        // Full-document revisions age out of the hot window in both directions. The temporary archive
        // must reconstruct every old revision and the original extension-bearing vertex.
        auto archiveFixture = Json::parse(LevelDocument{}.serialize());
        archiveFixture["paths"] = Json::array({points.at("paths").front()});
        topology.replace(LevelDocument::parse(archiveFixture.dump()));
        auto initial = topology.document().serialize();
        for (unsigned seed = 100; seed < 240; ++seed) {
            topology.setSeed(seed);
        }
        for (unsigned i = 0; i < 140; ++i) {
            require(topology.undo(), "Cold undo missing");
        }
        require(topology.document().serialize() == initial, "Archived undo lost imported data");
        for (unsigned seed = 100; seed < 240; ++seed) {
            require(topology.redo() && topology.document().authored.seed == seed, "Cold redo lost revision");
        }
        const auto key = riot::idText(route.id);
        for (const auto& overrideTable : {Json::array({"future"}), Json{{key, Json::array({"opaque"})}},
                                          Json{{key, {{"variant", "future-rules"}}}}}) {
            auto foreign = points;
            foreign["elementOverrides"] = overrideTable;
            topology.replace(LevelDocument::parse(foreign.dump()));
            auto settings = topology.document().settings.at(route.id);
            settings.variant = 1;
            rejected([&] { topology.configureSurface(route.id, settings); });
            require(Json::parse(topology.document().serialize())["elementOverrides"] == overrideTable,
                    "A structural variant destroyed a foreign source record");
        }
        auto orphan = Json::parse(LevelDocument{}.serialize());
        orphan.erase("nextObjectId");
        const auto roomKey = Json::array({"region-1", 0}).dump();
        const auto fieldKey = Json::array({roomKey, "mount-2", "edge"}).dump();
        orphan["nativeFieldChoicesV1"][fieldKey] = {{"lock", "glass"}};
        auto legacyCursor = LevelDocument::parse(orphan.dump());
        require(legacyCursor.allocateId("region") != u"region-1",
                "A new room inherited an orphan field lock");
        legacyCursor = LevelDocument::parse(orphan.dump());
        legacyCursor.allocateId("surface");
        require(legacyCursor.allocateId("mount") != u"mount-2",
                "A new mount inherited an orphan bounding axis");
        documents(argv[1]);
        edits(argv[2]);
        geologicalEdits();
        roomPassageEdits();
        functionalEdits();
        sharedDependencies();
        bearingIdentity();
        for (int i = 3; i < argc; ++i) {
            auto doc = LevelDocument::load(argv[i]);
            reconstructed(doc);
            std::printf("Reconstructed %s\n", argv[i]);
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
