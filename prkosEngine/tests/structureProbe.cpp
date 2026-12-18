// Prints how the buildings of a level hold each other up, as JSON: every building's cast section, every
// support's graph (nodes, ribs, contacts, feet), its outline and what it stands on, and the places left
// unsupported. A developer's tool for looking at the placement of supports: draw the output with any script.
//
//   structure_probe level.json [--ground x y x y ...] [--surfaces] > structure.json
//
// The rock is what lies under the polyline given with --ground (left to right), or under the level's
// ground line and the curves of its terrain when none is given (the generated rock is not made here).
// --surfaces solves the supports' surfaces too and prints their triangle counts and how long that took.
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::string text(const prkos::Id& id) {
    std::string out;
    for (const char16_t c : id) {
        out.push_back(c < 128 ? char(c) : '?');
    }
    return out;
}
void ring(const prkos::Ring& points) {
    std::printf("[");
    for (size_t k = 0; k < points.size(); ++k) {
        std::printf("%s[%.4f,%.4f]", k ? "," : "", points[k].x, points[k].y);
    }
    std::printf("]");
}
void rings(const std::vector<prkos::Ring>& all) {
    std::printf("[");
    for (size_t k = 0; k < all.size(); ++k) {
        std::printf("%s", k ? "," : "");
        ring(all[k]);
    }
    std::printf("]");
}
// The height of a polyline at x, or none outside it.
bool heightAt(const prkos::Ring& line, double x, double& y) {
    for (size_t k = 0; k + 1 < line.size(); ++k) {
        const auto a = line[k], b = line[k + 1];
        if ((a.x <= x && x <= b.x) || (b.x <= x && x <= a.x)) {
            y = a.x == b.x ? std::min(a.y, b.y) : a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
            return true;
        }
    }
    return false;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: structure_probe level.json [--ground x y x y ...] [--surfaces]\n");
        return 2;
    }
    try {
        const auto doc = prkos::LevelDocument::load(argv[1]);
        std::vector<prkos::Ring> ground;
        bool surfaces = false;
        for (int i = 2; i < argc; ++i) {
            if (!std::strcmp(argv[i], "--surfaces")) {
                surfaces = true;
            } else if (!std::strcmp(argv[i], "--ground")) {
                prkos::Ring line;
                while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) {
                    line.push_back({std::atof(argv[i + 1]), std::atof(argv[i + 2])});
                    i += 2;
                }
                ground.push_back(std::move(line));
            } else {
                throw std::invalid_argument(std::string("unknown option ") + argv[i]);
            }
        }
        std::vector<prkos::Path> walks;
        if (doc.terrain) {
            walks = doc.terrain->curves;
        }
        if (ground.empty() && doc.terrain) {
            ground.push_back({{-1e5, doc.terrain->groundY}, {1e5, doc.terrain->groundY}});
            for (const auto& curve : doc.terrain->curves) {
                ground.push_back(curve.points);
            }
        }
        prkos::buildings::Surroundings around;
        around.rock = [&](prkos::WorldPoint p) {
            for (const auto& line : ground) {
                double y = 0;
                if (heightAt(line, p.x, y) && p.y >= y) {
                    return true;
                }
            }
            return false;
        };
        around.draft = !surfaces;
        const auto start = std::chrono::steady_clock::now();
        const auto built =
            prkos::buildings::generate(doc.buildingRooms, doc.buildingStyle, doc.buildingOpenings, walks,
                                       doc.buildingTunnels, doc.buildingPlatforms, around);
        const double ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

        std::printf("{\"generateMs\":%.1f,\"ground\":", ms);
        rings(ground);
        std::printf(",\"platforms\":[");
        for (size_t p = 0; p < doc.buildingPlatforms.size(); ++p) {
            const auto& platform = doc.buildingPlatforms[p];
            std::printf("%s{\"id\":\"%s\",\"thickness\":%.3f,\"points\":", p ? "," : "",
                        text(platform.id).c_str(), platform.thicknessM);
            ring(platform.points);
            std::printf("}");
        }
        std::printf("],\"rooms\":[");
        for (size_t r = 0; r < doc.buildingRooms.size(); ++r) {
            const auto& room = doc.buildingRooms[r];
            std::printf("%s{\"id\":\"%s\",\"box\":[%.3f,%.3f,%.3f,%.3f]}", r ? "," : "",
                        text(room.id).c_str(), room.bounds.left, room.bounds.top, room.bounds.right,
                        room.bounds.bottom);
        }
        std::printf("],\"buildings\":[");
        for (size_t b = 0; b < built.size(); ++b) {
            const auto& building = built[b];
            std::printf("%s{\"section\":[", b ? "," : "");
            for (size_t k = 0; k < building.section.size(); ++k) {
                std::printf("%s", k ? "," : "");
                ring(building.section[k].ring);
            }
            std::printf("],\"platforms\":[");
            for (size_t k = 0; k < building.platforms.size(); ++k) {
                std::printf("%s\"%s\"", k ? "," : "", text(building.platforms[k]).c_str());
            }
            std::printf("],\"rooms\":%zu,\"unsupported\":[", building.rooms.size());
            for (size_t k = 0; k < building.unsupported.size(); ++k) {
                std::printf("%s[%.3f,%.3f]", k ? "," : "", building.unsupported[k].at.x,
                            building.unsupported[k].at.y);
            }
            std::printf("],\"supports\":[");
            for (size_t s = 0; s < building.supports.size(); ++s) {
                const auto& support = building.supports[s];
                std::printf("%s{\"platform\":\"%s\",\"layout\":%d,\"standsOn\":%d,\"nodes\":", s ? "," : "",
                            text(support.platform).c_str(), int(support.layout),
                            support.standsOn ? int(*support.standsOn) : -1);
                ring(support.graph.nodes);
                std::printf(",\"edges\":[");
                for (size_t e = 0; e < support.graph.edges.size(); ++e) {
                    const auto& edge = support.graph.edges[e];
                    std::printf("%s[%zu,%zu,%.4f]", e ? "," : "", edge.from, edge.to, edge.widthM);
                }
                std::printf("],\"contacts\":[");
                for (size_t c = 0; c < support.graph.contacts.size(); ++c) {
                    std::printf("%s%zu", c ? "," : "", support.graph.contacts[c]);
                }
                std::printf("],\"feet\":[");
                for (size_t f = 0; f < support.graph.feet.size(); ++f) {
                    std::printf("%s{\"node\":%zu,\"surface\":", f ? "," : "", support.graph.feet[f].node);
                    ring(support.graph.feet[f].surface);
                    std::printf("}");
                }
                std::printf("],\"outline\":");
                rings(support.outline);
                std::printf(",\"joined\":");
                rings(support.depth.joined);
                std::printf(",\"joints\":[");
                for (size_t j = 0; j < support.depth.joints.size(); ++j) {
                    const auto& joint = support.depth.joints[j];
                    std::printf("%s[%.3f,%.3f,%.3f]", j ? "," : "", joint.at.x, joint.at.y, joint.blendM);
                }
                std::printf("],\"triangles\":%zu}", support.surface.size() / 3);
            }
            std::printf("]}");
        }
        std::printf("]}\n");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "structure_probe: %s\n", error.what());
        return 1;
    }
    return 0;
}
