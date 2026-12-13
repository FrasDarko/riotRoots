#include "riot/procgen/legacyTerrain/compositionShape.hpp"
#include "riot/level/geologicalPlan.hpp"
#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <set>

namespace {
using namespace riot;
using namespace riot::legacyTerrain;
void check(bool valid, const std::string& reason) {
    if (!valid) {
        throw std::runtime_error(reason);
    }
}
double cross(WorldPoint origin, WorldPoint a, WorldPoint b) {
    return (a.x - origin.x) * (b.y - origin.y) - (a.y - origin.y) * (b.x - origin.x);
}
double ringArea(const organic::Ring& ring) {
    double area = 0;
    auto last = ring.back();
    for (auto p : ring) {
        area += cross(ring.front(), last, p);
        last = p;
    }
    return std::abs(area);
}
void verify(const CompositionInput& input, const auto& scene) {
    for (const auto& part : input.parts) {
        const auto& s = *scene.surfaces().at(part.id);
        double solid = ringArea(s.exterior), area = 0;
        for (const auto& hole : s.holes) {
            solid -= ringArea(hole);
        }
        for (const auto& t : s.triangles) {
            const auto a = cross(t[0], t[1], t[2]);
            check(a > 0 && std::isfinite(a), "Invalid triangle");
            area += a;
            const WorldPoint center{(t[0].x + t[1].x + t[2].x) / 3, (t[0].y + t[1].y + t[2].y) / 3};
            for (const auto& hole : s.holes) {
                // Microscopic terminal slivers have no distinguishable centroid in binary64.
                if (a > 1e-11) {
                    check(!insidePolygon(center, hole), "Triangle in erosion opening");
                }
            }
            for (const auto& space : input.reservations) {
                const auto [l, r, top, bottom] = space.bounds;
                check(!(center.x >= l && center.x <= r && center.y >= top && center.y <= bottom),
                      "Protected air contains rock");
            }
        }
        check(area > 0 && std::abs(solid - area) < 1e-8 * area,
              "Mesh area differs from exterior minus holes");
        for (const auto& id : part.walks) {
            const auto& path = *std::find_if(input.walks.begin(), input.walks.end(),
                                             [&](const auto& p) { return p.id == id; });
            // Every *segment* of the gameplay line must remain on the positive boundary.
            for (size_t i = 1; i < path.points.size(); ++i) {
                auto a = path.points[i - 1], b = path.points[i];
                if (a.x > b.x) {
                    std::swap(a, b);
                }
                const auto it = std::find(s.exterior.begin(), s.exterior.end(), a);
                check(it != s.exterior.end() && std::next(it) != s.exterior.end() && *std::next(it) == b,
                      "Moved or bridged a walk");
            }
        }
    }
}
void rejection(RockComposition& scene, const CompositionInput& invalid) {
    const auto original = scene.surfaces();
    try {
        scene.update(invalid);
    } catch (const std::invalid_argument&) {
        check(scene.surfaces() == original, "Published partial edit");
        return;
    }
    throw std::runtime_error("An invalid edit was accepted");
}
void test(const std::filesystem::path& file) {
    auto in = CompositionInput::load(file);
    RockComposition scene;
    check(scene.update(in) == in.parts.size(), "Cold generation skipped an owner");
    verify(in, scene);
    const auto before = scene.surfaces();
    check(scene.update(in) == 0 && scene.surfaces() == before, "Repeated input changed cached meshes");
    auto reordered = in;
    std::reverse(reordered.parts.begin(), reordered.parts.end());
    std::reverse(reordered.walks.begin(), reordered.walks.end());
    for (auto& walk : reordered.walks) {
        std::reverse(walk.points.begin(), walk.points.end());
    }
    RockComposition cold;
    cold.update(reordered);
    for (const auto& [id, mesh] : before) {
        check(cold.surfaces().at(id)->triangles == mesh->triangles, "Input order changed geometry");
    }
    auto edit = in;
    auto& leaf = edit.walks.back();
    leaf.points.front().y -= .031;
    check(scene.update(edit) == 1, "A leaf edit rebuilt an unrelated owner");
    RockComposition fresh;
    fresh.update(edit);
    for (const auto& [id, mesh] : scene.surfaces()) {
        check(mesh->triangles == fresh.surfaces().at(id)->triangles, "Local and cold result differ");
    }
    check(scene.update(in) == 1, "Restore rebuilt unrelated geometry");
    auto broken = in;
    broken.parts.front().receiver = broken.parts.back().walks.front();
    rejection(scene, broken);
    broken = in;
    broken.parts.back().rightRootX = 150;
    rejection(scene, broken);
    broken = in;
    broken.parts.back().receiver = u"missing";
    rejection(scene, broken);
    broken = in;
    broken.parts.back().cells.push_back({{140, -10}, 2, 1, 0, 0});
    rejection(scene, broken);
    broken = in;
    broken.parts.back().mouths.push_back({-200, 200, -8, 0, 0});
    rejection(scene, broken);
    broken = in;
    auto t = before.at(in.parts.back().id)->triangles.front();
    const auto p = t[0];
    broken.reservations.push_back({u"blocked", {p.x - .05, p.x + .05, p.y - .05, p.y + .05}});
    rejection(scene, broken);
    if (file.filename() == "01-slender-platforms.json") {
        // Independent G2 contour and seed ownership are exactly retained by the multi-owner assembler.
        const auto& part = in.parts[1];
        StemInput stem{in.walks[1],
                       in.walks[0],
                       {},
                       std::midpoint(part.leftRootX, part.rightRootX),
                       part.rightRootX - part.leftRootX,
                       part.neckRatio,
                       part.waistDepth,
                       in.seed};
        RockStem g2;
        check(g2.update(stem, StemMethod::Independent).triangles == before.at(part.id)->triangles,
              "Selected G2 morphology changed");
        broken = in;
        auto copy = broken.parts[1];
        copy.id = u"duplicate-mass";
        copy.walks = {u"overlap"};
        auto walk = in.walks[1];
        walk.id = copy.walks.front();
        broken.parts.push_back(copy);
        broken.walks.push_back(walk);
        rejection(scene, broken);
    }
    if (file.filename() == "03-erosion-openings.json") {
        // Traverse both chambers beneath the hanging rib. A full-height web or
        // a filled arch would divide this aperture even with valid triangle area.
        const auto& ridge = *before.at(in.parts.back().id);
        for (double x = -15; x <= -4; x += .125) {
            check(!insidePolygon({x, 1.55}, ridge.exterior),
                  "Erosion chambers lost their communicating throat");
        }
        check(insidePolygon({.1, .67}, ridge.exterior), "Neighbouring arches lost their shared pier");
    }
    if (file.filename() == "04-branching-levels.json") {
        const auto center = in.parts[1].cells.front().center;
        auto open = in;
        open.reservations.push_back(
            {u"through-cell", {center.x - .02, center.x + .02, center.y - .02, center.y + .02}});
        check(scene.update(open) == 0, "Checking protected air replaced an existing mesh");
        broken = in;
        broken.parts[1].cells.push_back(in.parts[1].cells.front());
        rejection(scene, broken);
        broken = in;
        broken.parts[1].saddleDepthsM.clear();
        rejection(scene, broken);
        auto parentEdit = in;
        parentEdit.walks[2].points.back().y -= .025;
        check(scene.update(parentEdit) == 2, "Changing the receiving walk must rebuild both fork and summit");
    }
}
template <class Scene, class Input>
void benchmark(const std::filesystem::path& file, std::ostream& out, const Input& base, const Input& edit) {
    using Clock = std::chrono::steady_clock;
    for (size_t trial = 0; trial < 101; ++trial) {
        Scene scene;
        for (std::string_view action : {"cold", "edit", "warm"}) {
            const auto start = Clock::now();
            const auto work = scene.update(action == "cold" ? base : edit);
            const auto us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            check(work == (action == "cold"   ? scene.surfaces().size()
                           : action == "edit" ? 1u
                                              : 0u),
                  "Unexpected regeneration in benchmark");
            size_t vertices = 0, triangles = 0, bytes = 0;
            for (const auto& [id, s] : scene.surfaces()) {
                vertices += s->exterior.size();
                triangles += s->triangles.size();
                bytes += s->exterior.capacity() * sizeof(WorldPoint) +
                         s->triangles.capacity() * sizeof(s->triangles.front());
                for (const auto& h : s->holes) {
                    vertices += h.size();
                    bytes += h.capacity() * sizeof(WorldPoint);
                }
            }
            out << file.stem().string() << ',' << trial << ',' << action << ',' << scene.surfaces().size()
                << ',' << work << ',' << vertices << ',' << triangles << ',' << bytes << ',' << us << '\n';
        }
    }
}
void automatic(const std::filesystem::path& file, std::ostream* measurements) {
    auto doc = LevelDocument::load(file);
    GeologicalPlan scene;
    scene.update(doc);
    for (const auto& part : scene.parts()) {
        std::cout << idText(part.id) << " on " << idText(part.receiver) << " at " << part.leftRootX << ".."
                  << part.rightRootX << " walks " << part.walks.size() << " arches " << part.mouths.size()
                  << " cells " << part.cells.size() << '\n';
    }
    for (const auto& [id, why] : scene.rejections()) {
        std::cout << idText(id) << " unresolved: " << why << '\n';
    }
    check(scene.rejections().empty(), "A representative walk lost its formation");
    CompositionInput inspection;
    inspection.parts = scene.parts();
    inspection.walks = doc.authored.paths;
    inspection.reservations = doc.authored.reservations;
    verify(inspection, scene);
    std::map<organic::Id, const RockPart*> carriers;
    for (const auto& part : scene.parts()) {
        for (const auto& walk : part.walks) {
            check(carriers.emplace(walk, &part).second, "Duplicate walk ownership");
        }
    }
    for (const auto& [walk, part] : carriers) {
        std::set<organic::Id> visited;
        for (auto link = part; !link->onWorldBedrock; link = carriers.at(link->receiver)) {
            check(visited.insert(link->id).second, "Support cycle");
            const auto receiver = std::ranges::find(doc.authored.paths, link->receiver, &organic::Path::id);
            check(receiver != doc.authored.paths.end() && link->leftRootX >= receiver->points.front().x &&
                      link->rightRootX <= receiver->points.back().x,
                  "Unsupported contact interval");
        }
    }
    const auto name = file.stem().string();
    if (name.starts_with("02")) {
        check(carriers.at(u"bridge-walk")->mouths.size() == 1, "Lost primary bridge");
    }
    if (name.starts_with("03")) {
        const auto& mouths = carriers.at(u"ridge")->mouths;
        check(mouths.size() >= 2 &&
                  std::ranges::any_of(mouths, [](const auto& m) { return m.spurDepth > 0; }),
              "Lost communicating erosion chambers");
    }
    if (name.starts_with("04")) {
        check(carriers.at(u"west-arm") == carriers.at(u"east-arm") &&
                  carriers.at(u"summit")->receiver == u"east-arm",
              "Lost shared fork or stacked receiver");
    }
    if (name.starts_with("05")) {
        check(!carriers.at(u"cape")->bank && !carriers.at(u"cape")->mouths.empty(),
              "Lost undercut cantilever");
    }
    if (name.starts_with("06")) {
        check(carriers.at(u"eastern-head")->receiver == u"long-stratum" &&
                  !carriers.at(u"long-stratum")->mouths.empty(),
              "Lost connected landscape");
    }
    if (name.starts_with("07")) {
        check(carriers.at(u"landing")->receiver == u"west" && carriers.at(u"step")->receiver == u"east" &&
                  carriers.at(u"west") != carriers.at(u"east"),
              "Bridged the absent ravine floor");
    }
    if (name.starts_with("08")) {
        check(!carriers.at(u"roof")->mouths.empty() && carriers.at(u"lookout")->receiver == u"roof",
              "Tunnel or upper contact missing");
    }
    if (name.starts_with("09")) {
        check(carriers.at(u"high")->receiver == u"ledge", "Skipped the nearest terrace");
    }
    auto edited = doc;
    edited.authored.paths.back().points.front().y -= .031;
    if (measurements) {
        benchmark<GeologicalPlan>(file, *measurements, doc, edited);
        return;
    }
    const auto original = scene.surfaces();
    auto permuted = doc;
    std::ranges::reverse(permuted.authored.paths);
    std::ranges::reverse(permuted.authored.reservations);
    check(scene.update(permuted) == 0 && scene.surfaces() == original, "Order changed stable owners");
    GeologicalPlan fresh;
    fresh.update(edited);
    check(scene.update(edited) == 1, "Leaf edit invalidated unrelated surfaces");
    for (const auto& [id, mesh] : fresh.surfaces()) {
        check(mesh->triangles == scene.surfaces().at(id)->triangles, "Incremental output differs from cold");
    }
    if (name.starts_with("01")) {
        auto bankEdit = edited;
        bankEdit.authored.paths.front().points.front().y += .03;
        check(scene.update(bankEdit) == 1 && scene.update(edited) == 1,
              "Remote bank samples invalidated a local receiver interval");
    }
    // Adding a disjoint loaded region must not change a receiver or mesh in this neighbourhood.
    edited.authored.paths.push_back({u"remote", {{500, 4}, {527, 3}}});
    const auto local = scene.surfaces();
    check(scene.update(edited) == 1, "Remote region invalidated local geometry");
    for (const auto& [id, mesh] : local) {
        check(mesh == scene.surfaces().at(id), "Remote edit replaced a local mesh");
    }
    // Authored IDs may resemble a generated mass or the world datum. Loading them must
    // leave the older region and its externally visible owner names untouched.
    auto named = edited;
    named.authored.paths.back().id = u"world-bedrock";
    named.authored.paths.push_back({u"rock/remote", {{503, -1}, {509, -1}}});
    scene.update(named);
    const auto leaf = std::ranges::find(scene.parts(), u"rock/rock/remote", &RockPart::id);
    check(leaf != scene.parts().end() && !leaf->onWorldBedrock && leaf->receiver == u"world-bedrock" &&
              scene.walkProfile(u"rock/remote"),
          "Lost authored receiver to an internal name collision");
    for (const auto& [id, mesh] : local) {
        check(mesh == scene.surfaces().at(id), "Name collision renamed unrelated rock");
    }
    scene.update(edited);
    // A reservation covering a route forces a local rejection while unrelated rock remains present.
    const auto p = edited.authored.paths.back().points.front();
    edited.authored.reservations.push_back({u"blocked", {p.x - .1, p.x + .1, p.y - .1, p.y + .1}});
    scene.update(edited);
    check(scene.rejections().contains(u"remote") && scene.surfaces() == local,
          "Rejected edit damaged other owners");
}
// The inputs are real Surface-tool saves. Each history prefix must reproduce the
// same occupied geometry from disk and retain every individual authored segment.
void strokes(const std::filesystem::path& file, std::ostream* measurements) {
    const auto doc = LevelDocument::load(file);
    check(doc.versions.contextualGeology, "Missing contextual composition version");
    auto partial = doc;
    partial.authored.paths.clear();
    partial.settings.clear();
    GeologicalPlan scene;
    for (const auto& path : doc.authored.paths) {
        partial.authored.paths.push_back(path);
        partial.settings[path.id] = doc.settings.at(path.id);
        scene.update(partial);
        check(scene.rejections().empty(), "Rejected ordinary stroke " + idText(path.id));
        GeologicalPlan reopened;
        reopened.update(LevelDocument::parse(partial.serialize()));
        check(reopened.parts() == scene.parts() && scene.update(partial) == 0,
              "History changed an interpretation");
        CompositionInput inspection;
        inspection.parts = scene.parts();
        inspection.walks = partial.authored.paths;
        std::map<organic::Id, const RockPart*> carriers;
        for (const auto& part : scene.parts()) {
            for (const auto& id : part.walks) {
                check(carriers.emplace(id, &part).second, "Walk carried twice");
            }
        }
        for (const auto& walk : partial.authored.paths) {
            const RockPart* part = carriers.at(walk.id);
            std::set<organic::Id> chain;
            while (!part->onWorldBedrock) {
                check(chain.insert(part->id).second, "Cyclic geological support");
                part = carriers.at(part->receiver);
            }
        }
        verify(inspection, scene);
        for (const auto& [id, rock] : scene.surfaces()) {
            check(rock->triangles == reopened.surfaces().at(id)->triangles, "Reopened geometry changed");
        }
    }
    const auto name = file.stem().string();
    auto air = [&](organic::Bounds bounds) {
        for (const auto& [id, rock] : scene.surfaces()) {
            check(!detail::blocksSpace(*rock, {u"test-air", bounds}), "Rock occupied the measured opening");
        }
    };
    if (name == "01-bank") {
        check(scene.parts().size() == 1 && scene.parts().front().bank &&
                  scene.parts().front().walks.size() == 3,
              "Joined crest failed to form one grounded bank");
        // Pull the west stroke away by 25 cm. The new seam must stay open through
        // the rock, even though the three original strokes shared one mesh.
        auto split = doc;
        auto& end = split.authored.paths.front().points.back();
        end.x -= .25;
        scene.update(split);
        check(scene.rejections().empty() && scene.parts().size() == 2, "Narrow gameplay gap lost");
        air({end.x + .08, end.x + .17, end.y, doc.bedrockY - .1});
        scene.update(doc);
    } else if (name == "02-platforms") {
        check(std::ranges::any_of(scene.parts(), [](const auto& p) { return p.bank && !p.onWorldBedrock; }) &&
                  std::ranges::any_of(scene.parts(), [](const auto& p) { return !p.bank; }),
              "Shallow shelf and high ledges all received the same support");
    } else if (name == "04-bridge") {
        const organic::Bounds passage{-3.8, -1.8, .1, 2.6};
        check(std::ranges::any_of(scene.parts(), [](const auto& p) { return !p.mouths.empty(); }),
              "No bridge opening");
        air(passage);
        partial.authored.reservations.push_back({u"clearance", passage});
        scene.update(partial);
        check(scene.rejections().empty(), "Protected passage removed its roof");
        air(passage);
        scene.update(doc);
    } else if (name == "05-ravine") {
        air({-2.5, 1.5, -2., 11.8});
        check(std::ranges::count(scene.parts(), true, &RockPart::bank) >= 2,
              "Opposed banks lost their overhangs");
    } else if (name == "03-branches") {
        const auto fork =
            std::ranges::find_if(scene.parts(), [](const auto& p) { return p.walks.size() == 2; });
        check(fork != scene.parts().end(), "No common fork");
        auto independent = doc;
        independent.settings[fork->walks.back()].separateStem = true;
        scene.update(independent);
        check(scene.rejections().empty() &&
                  std::ranges::none_of(scene.parts(), [](const auto& p) { return p.walks.size() > 1; }),
              "Local separate-stem override lost");
        scene.update(doc);
        GeologicalPlan reversed;
        reversed.update(LevelDocument::load(file.parent_path() / "03-reverse.json"));
        check(scene.surfaces().size() == reversed.surfaces().size(), "Creation order changed owner count");
        for (const auto& [id, rock] : scene.surfaces()) {
            check(std::ranges::any_of(
                      reversed.surfaces(),
                      [&](const auto& entry) { return rock->triangles == entry.second->triangles; }),
                  "Creation order changed the occupied rock");
        }
    } else if (name == "06-landscape") {
        GeologicalPlan varied;
        varied.update(LevelDocument::load(file.parent_path() / "06-seed.json"));
        check(std::ranges::any_of(scene.parts(),
                                  [&](const auto& p) {
                                      const auto mate =
                                          std::ranges::find(varied.parts(), p.id, &RockPart::id);
                                      return mate == varied.parts().end() ||
                                             mate->mouths.size() != p.mouths.size() ||
                                             std::abs(mate->leftRootX - p.leftRootX) > .35 ||
                                             mate->cells.size() != p.cells.size();
                                  }),
              "Seed changed only surface noise");
    }
    auto distant = doc;
    distant.authored.paths.push_back({u"outcrop", {{200., 2.}, {221., 1.}}});
    const auto retained = scene.surfaces();
    check(scene.update(distant) == 1, "Distant stroke regenerated existing rock");
    for (const auto& [id, rock] : retained) {
        check(scene.surfaces().at(id) == rock, "Lost remote mesh identity");
    }
    distant.settings[u"outcrop"].variant = 17;
    scene.update(distant);
    const auto pinned = scene.surfaces().at(u"rock/outcrop");
    ++distant.authored.seed;
    scene.update(distant);
    check(scene.surfaces().at(u"rock/outcrop") == pinned, "World reseed rebuilt a pinned outcrop");
    if (measurements) {
        scene.update(doc);
        auto edit = doc;
        // Edit the rightmost free endpoint, even if its stroke was drawn first.
        std::set<organic::Id> receivers;
        for (const auto& part : scene.parts()) {
            if (!part.onWorldBedrock) {
                receivers.insert(part.receiver);
            }
        }
        organic::Path* leaf = nullptr;
        for (auto& path : edit.authored.paths) {
            if (!receivers.contains(path.id) && (!leaf || path.points.back().x > leaf->points.back().x)) {
                leaf = &path;
            }
        }
        check(leaf != nullptr, "Expected a free crest for the edit benchmark");
        leaf->points.back().y -= .031;
        benchmark<GeologicalPlan>(file, *measurements, doc, edit);
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        const bool planning = argc > 1 && std::string_view(argv[1]) == "--automatic";
        const bool interactive = argc > 1 && std::string_view(argv[1]) == "--strokes";
        if (planning || interactive) {
            --argc;
            ++argv;
        }
        if (argc < 2 || argc > 3) {
            return 2;
        }
        std::ofstream output;
        if (argc == 3) {
            output.exceptions(std::ios::failbit | std::ios::badbit);
            output.open(argv[2]);
            output << "study,trial,action,owners,rebuilt,vertices,triangles,retained_geometry_bytes,"
                      "generation_us\n";
        }
        std::set<std::filesystem::path> studies;
        for (const auto& file : std::filesystem::directory_iterator(argv[1])) {
            if (file.path().extension() == ".json") {
                studies.insert(file.path());
            }
        }
        check(studies.size() == (interactive ? 8u : planning ? 9u : 6u), "Unexpected layout count");
        for (const auto& file : studies) {
            try {
                if (interactive) {
                    strokes(file, argc == 3 ? &output : nullptr);
                } else if (planning) {
                    automatic(file, argc == 3 ? &output : nullptr);
                } else if (argc == 3) {
                    auto base = CompositionInput::load(file);
                    auto edited = base;
                    edited.walks.back().points.front().y -= .031;
                    benchmark<RockComposition>(file, output, base, edited);
                } else {
                    test(file);
                }
                std::cout << file.filename().string() << " passed\n";
            } catch (const std::exception& e) {
                throw std::runtime_error(file.filename().string() + ": " + e.what());
            }
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
