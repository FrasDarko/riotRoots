#include "view/terrainCanvas.hpp"
#include "riot/level/levelDocument.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
namespace {
using namespace riot;
using namespace riot::legacyTerrain;
using Clock = std::chrono::steady_clock;
// Intersect the published stem with a horizontal line halfway between its measured
// contacts. Sloping contact rows rule out inferring this width from a sweep parameter.
double middleWidth(const Mesh& stem, const Bearing& bearing) {
    const double y = (bearing.crown.y + bearing.foot.y) * .5;
    double left = std::numeric_limits<double>::infinity(), right = -left;
    for (const auto& strip : stem.strips) {
        const std::array corners{strip.a, strip.b, strip.c, strip.d};
        for (size_t i = 0; i < corners.size(); ++i) {
            const auto a = corners[i], b = corners[(i + 1) % corners.size()];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                const auto x = std::lerp(a.x, b.x, (y - a.y) / (b.y - a.y));
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
    }
    return right - left;
}
Document workload(std::string_view scenario, const char* fixture) {
    if (scenario == "reference") {
        return Document::load(fixture);
    }
    Document doc;
    const bool separate = scenario == "independent" || scenario == "sparse";
    const int owners = separate ? 60 : 1;
    for (int i = 0; i < owners; ++i) {
        const double start = i * (scenario == "sparse" ? 100000. : 24.);
        Route bank{std::u16string(u"bank") + char16_t(65 + i), Role::Ground, {}};
        const int segments = separate ? 18 : scenario == "long" ? 1600 : 320;
        for (int j = 0; j <= segments; ++j) {
            bank.points.push_back({start + j * .8, 2 * std::sin(j * .073) + .46 * std::sin(j * .37)});
        }
        doc.routes.push_back(std::move(bank));
    }
    if (scenario == "platforms" || scenario == "connected") {
        for (int i = 0; i < 50; ++i) {
            const double x = 2 + 4.8 * i;
            for (int level = 0; level < (scenario == "connected" ? 3 : 1); ++level) {
                doc.routes.push_back({std::u16string(u"ledge") + char16_t(65 + i) + char16_t(65 + level),
                                      Role::Elevated,
                                      {{x, -5. - level * 3}, {x + 3.6, -5. - level * 3}}});
            }
        }
    }
    return doc;
}
} // namespace
int main(int argc, char** argv) {
    if (argc == 5 && std::string_view(argv[1]) == "--write-workload") {
        const auto data = workload(argv[2], argv[3]);
        nlohmann::json rows = nlohmann::json::array();
        for (const auto& route : data.routes) {
            nlohmann::json points = nlohmann::json::array();
            for (auto point : route.points) {
                points.push_back({point.x, point.y});
            }
            rows.push_back({{"id", riot::idText(route.id)},
                            {"role", route.role == Role::Elevated ? "elevated"
                                     : route.role == Role::Ground ? "ground"
                                                                  : "auto"},
                            {"points", std::move(points)}});
        }
        nlohmann::json boxes = nlohmann::json::array();
        for (const auto& reservation : data.reservations) {
            const auto b = reservation.bounds;
            boxes.push_back(
                {{"id", riot::idText(reservation.id)}, {"bounds", {b.left, b.top, b.right, b.bottom}}});
        }
        std::ofstream out(argv[4]);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << nlohmann::json{{"terrainVersion", 1}, {"routes", rows}, {"reservations", boxes}};
        return 0;
    }
    if ((argc == 3 || argc == 4) && std::string_view(argv[1]) == "--contacts") {
        riot::legacyTerrain::Land model;
        model.update(riot::legacyTerrain::Document::load(argv[2]), riot::legacyTerrain::Style::Branched, 37,
                     argc == 4 && std::string_view(argv[3]) == "wind" ? riot::legacyTerrain::Variation::WindCarved
                     : argc == 4                                      ? riot::legacyTerrain::Variation::Refined
                                                                      : riot::legacyTerrain::Variation::Adaptive);
        for (const auto& [owner, d] : model.decisions()) {
            std::cout << riot::idText(owner) << " / " << riot::idText(d.root) << " / "
                      << (d.reason.empty() ? "grounded" : d.reason) << '\n';
            for (const auto& b : d.bearings) {
                std::cout << "  " << (b.junction ? "junction" : "bearing") << " on "
                          << riot::idText(b.receiver) << " head " << b.crown.x << ' ' << b.crown.y << " foot "
                          << b.foot.x << ' ' << b.foot.y << '\n';
                if (argc == 4 && std::string_view(argv[3]) == "wind") {
                    const auto& stem = &b == &d.bearings.front() ? model.supports().at(owner)
                                                                 : model.branches().at({owner, 1});
                    const auto& route = model.collision().at(owner).vertices;
                    std::cout << "    authored width " << std::abs(route.front().x - route.back().x)
                              << " m, mid-height stem width " << middleWidth(*stem, b) << " m\n";
                }
            }
        }
        return 0;
    }
    if (argc != 4 && argc != 5) {
        std::cerr << "terrain_probe fixture scenario output.csv [baseline|adaptive|refined|wind]\n";
        return 2;
    }
    using namespace riot;
    using namespace riot::legacyTerrain;
    if (argc == 5 && std::string_view(argv[4]) != "adaptive" && std::string_view(argv[4]) != "refined" &&
        std::string_view(argv[4]) != "wind" && std::string_view(argv[4]) != "baseline") {
        return 2;
    }
    const auto variation = argc == 5 && std::string_view(argv[4]) == "wind"       ? Variation::WindCarved
                           : argc == 5 && std::string_view(argv[4]) == "refined"  ? Variation::Refined
                           : argc == 5 && std::string_view(argv[4]) == "adaptive" ? Variation::Adaptive
                                                                                  : Variation::Baseline;
    auto doc = workload(argv[2], argv[1]);
    std::ofstream out(argv[3]);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "sample,operation,routes,points,sections,supports,strips,mesh_capacity_bytes,visible_vertices,"
           "validation_ms,plan_ms,support_ms,construction_ms,mesh_ms,total_ms,projection_ms,built,reused,"
           "support_built,support_reused,junction_ms,solid_vertices,solid_triangles,additional_bearings,"
           "reused_bearing_plans,depth_ms,depth_stations,draws,upload_vertex_bytes,erosion_ms\n";
    size_t points = 0;
    for (const auto& route : doc.routes) {
        points += route.points.size();
    }
    Land land;
    Camera camera;
    Viewport view{1920, 1080, 1920, 1080};
    std::vector<SDL_Vertex> vertices;
    for (int i = 0; i < 202; ++i) {
        const bool cold = i % 2 == 0;
        if (cold) {
            land = Land{};
        }
        auto& route = doc.routes[doc.routes.size() > 20 && doc.routes[1].role == Role::Ground
                                     ? static_cast<size_t>(i / 2) % doc.routes.size()
                                     : 0];
        const auto index = static_cast<size_t>((i / 2) * 71 + 1) % route.points.size();
        const auto original = route.points[index];
        if (!cold) {
            route.points[index].y += .13;
        }
        camera.center = original;
        camera.zoom = .7;
        const auto begin = Clock::now();
        const auto stats = cold ? land.update(doc, Style::Mixed, 37, variation)
                                : land.editHeight(route.id, index, route.points[index].y);
        const auto generated = Clock::now();
        vertices.clear();
        size_t strips = 0, bytes = 0, stations = 0;
        auto project = [&](const auto& objects) {
            for (const auto& [key, mesh] : objects) {
                strips += mesh->strips.size();
                stations += mesh->surface.size();
                bytes += mesh->surface.capacity() * sizeof(SurfaceDepth) + sizeof(Mesh) +
                         mesh->strips.capacity() * sizeof(Strip);
                foundry::projectTerrain(*mesh, camera, view, false, vertices, Depth::Adaptive);
            }
        };
        project(land.supports());
        project(land.sections());
        project(land.branches());
        const auto prepared = Clock::now();
        // Count material triangles after timing projection. Through-space diagnostic quads and
        // collapsed end triangles contribute neither solid area nor production geometry here.
        size_t triangles = 0, verticesInStrips = 0;
        auto inventory = [&](const auto& parts) {
            for (const auto& [id, mesh] : parts) {
                for (const auto& s : mesh->strips) {
                    if (s.layer == Layer::Through) {
                        continue;
                    }
                    auto area = [](auto a, auto b, auto c) {
                        return (b.x - a.x) * (c.y - a.y) != (b.y - a.y) * (c.x - a.x);
                    };
                    triangles += area(s.a, s.b, s.c) + area(s.a, s.c, s.d);
                    verticesInStrips += 4;
                }
            }
        };
        inventory(land.supports());
        inventory(land.sections());
        inventory(land.branches());
        const auto ms = [](auto span) { return std::chrono::duration<double, std::milli>(span).count(); };
        out << i << ',' << (cold ? "cold" : "edit") << ',' << doc.routes.size() << ',' << points << ','
            << land.sections().size() << ',' << land.supports().size() << ',' << strips << ',' << bytes << ','
            << vertices.size() << ',' << stats.validationMs << ',' << stats.planningMs << ','
            << stats.supportMs << ',' << stats.constructionMs << ',' << stats.meshMs << ','
            << ms(generated - begin) << ',' << ms(prepared - generated) << ',' << stats.built << ','
            << stats.reused << ',' << stats.supportBuilt << ',' << stats.supportReused << ','
            << stats.junctionMs << ',' << verticesInStrips << ',' << triangles << ','
            << land.branches().size() << ',' << stats.bearingPlansReused << ',' << stats.depthMs << ','
            << stations << ',' << !vertices.empty() << ',' << vertices.size() * sizeof(SDL_Vertex) << ','
            << stats.erosionMs << '\n';
        route.points[index] = original;
    }
}
