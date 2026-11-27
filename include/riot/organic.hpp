#pragma once
#include "riot/world_scale.hpp"
#include <cstdint>

namespace riot::organic {
using Id = std::u16string;
using Ring = std::vector<WorldPoint>;
struct Path {
    Id id;
    Ring points;
};
struct Bounds {
    double left, right, top, bottom;
};
struct Reservation {
    Id id;
    Bounds bounds;
};
struct Input {
    std::uint32_t seed{};
    std::vector<Path> paths;
    std::vector<Mount> anchors;
    std::vector<Reservation> reservations;
};
struct GuidePoint : WorldPoint {
    double s;
};
struct Part {
    Id id;
    std::string kind;
    Ring outline;
    std::vector<Ring> holes;
    std::vector<GuidePoint> guide;
    std::optional<double> neckY;
    static constexpr bool collision = false;
};
struct Node {
    Id id;
    std::string kind;
    WorldPoint position;
    int required{};
    Id anchorId;
};
struct Edge {
    Id id;
    std::string kind;
    Id from, to;
    Ring points;
};
struct Graph {
    std::vector<Node> nodes;
    std::vector<Edge> edges;
};
struct Decision {
    Id pathId;
    std::string rejection;
    std::vector<Id> anchors;
    int arches{}, branches{}, contacts{};
};
struct Structure {
    std::uint32_t seed{};
    Graph graph;
    std::vector<Part> parts;
    std::vector<Ring> contours;
    std::vector<Id> built;
    std::vector<Decision> decisions;
    std::vector<Path> gameplay;
};
struct Timings {
    double planningMs{}, sectionsMs{}, graphMs{}, unionMs{}, totalMs{};
};
// All lengths are meters. Unsupported paths remain in gameplay and carry a rejection decision.
Structure generate(const Input& input, Timings* timings = nullptr);
std::vector<Id> invalidSupports(const Graph& graph, std::span<const Mount> anchors);
std::vector<Ring> unite(std::span<const Part> parts);
} // namespace riot::organic
