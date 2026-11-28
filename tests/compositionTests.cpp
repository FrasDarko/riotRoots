#include "riot/levelDocument.hpp"
#include "riot/rockComposition.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <set>

namespace {
using namespace riot;
using namespace riot::terrain;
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
void verify(const CompositionInput& input, const RockComposition& scene) {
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
void benchmark(const std::filesystem::path& file, std::ostream& out) {
    using Clock = std::chrono::steady_clock;
    const auto base = CompositionInput::load(file);
    auto edit = base;
    edit.walks.back().points.front().y -= .031;
    for (size_t trial = 0; trial < 101; ++trial) {
        RockComposition scene;
        for (std::string_view action : {"cold", "edit", "warm"}) {
            const auto start = Clock::now();
            const auto work = scene.update(action == "cold" ? base : edit);
            const auto us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            check(work == (action == "cold"   ? base.parts.size()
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
            out << file.stem().string() << ',' << trial << ',' << action << ',' << base.parts.size() << ','
                << work << ',' << vertices << ',' << triangles << ',' << bytes << ',' << us << '\n';
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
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
        check(studies.size() == 6, "Expected six representative compositions");
        for (const auto& file : studies) {
            try {
                if (argc == 3) {
                    benchmark(file, output);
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
