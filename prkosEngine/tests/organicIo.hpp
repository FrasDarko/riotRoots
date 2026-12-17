/// @file
/// @brief Development-only single-request stream adapter for the JS comparison harness.
/// @details Reads whitespace-delimited metric input from stdin. Writes ordered reference JSON to
/// stdout with UTF-16 code-unit escapes. Callers configure stream exceptions and binary64 precision.
/// The probe runs single-threaded and retains no borrowed data after a request.
#pragma once
#include "prkos/procgen/structure/sections.hpp"
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace probe {
using namespace prkos;
using namespace prkos::organic;
/// @brief Decode a nonempty hexadecimal UTF-16 token, including isolated surrogates.
inline Id readId() {
    std::string token;
    std::cin >> token;
    if (token.empty() || token.size() % 4) {
        throw std::invalid_argument("Invalid ID encoding");
    }
    Id result;
    for (size_t i = 0; i < token.size(); i += 4) {
        result += static_cast<char16_t>(std::stoul(token.substr(i, 4), nullptr, 16));
    }
    return result;
}
/// @brief Read two binary64 coordinates in world meters.
inline WorldPoint point() {
    WorldPoint p{};
    std::cin >> p.x >> p.y;
    return p;
}
/// @brief Read a bounded group size before allocating or consuming its elements.
inline size_t count(size_t limit) {
    size_t n{};
    std::cin >> n;
    if (n > limit) {
        throw std::invalid_argument("Input exceeds reference budget");
    }
    return n;
}
/// @brief Read an owned, ordered tread in meters.
inline Path path() {
    Path p{readId(), {}};
    const auto n = count(256);
    for (size_t i = 0; i < n; ++i) {
        p.points.push_back(point());
    }
    return p;
}
/// @brief Read the stable ID and world coordinates of a confirmed bearing.
inline Mount anchor() {
    auto id = readId();
    std::string kind;
    std::cin >> kind;
    return {std::move(id), point(), std::move(kind)};
}
/// @brief Write a JSON string without normalizing UTF-16 or losing lone surrogates.
inline void json(const Id& s) {
    std::cout << '"';
    for (char16_t unit : s) {
        std::cout << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(unit);
    }
    std::cout << std::dec << '"';
}
/// @brief Write world coordinates in reference field order.
inline void json(WorldPoint p) {
    std::cout << "{\"x\":" << p.x << ",\"y\":" << p.y << "}";
}
/// @brief Write the point and cumulative metric guide distance.
inline void json(const GuidePoint& p) {
    std::cout << "{\"x\":" << p.x << ",\"y\":" << p.y << ",\"s\":" << p.s << "}";
}
/// @brief Write an array recursively, preserving insertion order.
template <class T> void json(const std::vector<T>& values);
/// @brief Write the casting and optional neck height in the 4.2 schema.
inline void json(const Part& p);
/// @brief Write the authored tread in the 4.2 schema.
inline void json(const Path& p);
/// @brief Write the directed graph limb in the 4.2 schema.
inline void json(const Edge& e);
/// @brief Write the support node with optional anchor identity in the 4.2 schema.
inline void json(const Node& n);
/// @brief Write the committed bearings or unresolved draft reason in the 4.2 schema.
inline void json(const Decision& d);
template <class T> void json(const std::vector<T>& values) {
    std::cout << '[';
    bool first = true;
    for (const auto& value : values) {
        if (!first) {
            std::cout << ',';
        }
        json(value);
        first = false;
    }
    std::cout << ']';
}
inline void json(const Part& p) {
    std::cout << "{\"id\":";
    json(p.id);
    std::cout << ",\"kind\":" << std::quoted(p.kind) << ",\"outline\":";
    json(p.outline);
    std::cout << ",\"holes\":";
    json(p.holes);
    std::cout << ",\"guide\":";
    json(p.guide);
    std::cout << ",\"collision\":" << (p.collision ? "true" : "false");
    if (p.neckY) {
        std::cout << ",\"neckY\":" << *p.neckY;
    }
    std::cout << '}';
}
inline void json(const Path& p) {
    std::cout << "{\"id\":";
    json(p.id);
    std::cout << ",\"points\":";
    json(p.points);
    std::cout << '}';
}
inline void json(const Node& n) {
    std::cout << "{\"id\":";
    json(n.id);
    std::cout << ",\"kind\":" << std::quoted(n.kind) << ",\"x\":" << n.position.x << ",\"y\":" << n.position.y
              << ",\"required\":" << n.required;
    if (!n.anchorId.empty()) {
        std::cout << ",\"anchorId\":";
        json(n.anchorId);
    }
    std::cout << '}';
}
inline void json(const Edge& e) {
    std::cout << "{\"id\":";
    json(e.id);
    std::cout << ",\"kind\":" << std::quoted(e.kind) << ",\"from\":";
    json(e.from);
    std::cout << ",\"to\":";
    json(e.to);
    std::cout << ",\"points\":";
    json(e.points);
    std::cout << '}';
}
inline void json(const Decision& d) {
    std::cout << "{\"pathId\":";
    json(d.pathId);
    if (d.rejection.empty()) {
        std::cout << ",\"status\":\"built\",\"anchors\":";
        json(d.anchors);
        std::cout << ",\"arches\":" << d.arches << ",\"branches\":" << d.branches
                  << ",\"contacts\":" << d.contacts;
    } else {
        std::cout << ",\"status\":\"draft\",\"reason\":" << std::quoted(d.rejection);
    }
    std::cout << '}';
}
/// @brief Write the complete approved output schema in canonical property and traversal order.
inline void json(const Structure& world) {
    std::cout << R"({"version":"4.2","units":"m","seed":)" << world.seed << R"(,"graph":{"nodes":)";
    json(world.graph.nodes);
    std::cout << R"(,"edges":)";
    json(world.graph.edges);
    std::cout << R"(},"parts":)";
    json(world.parts);
    std::cout << R"(,"contours":)";
    json(world.contours);
    std::cout << R"(,"built":)";
    json(world.built);
    std::cout << R"(,"decisions":)";
    json(world.decisions);
    std::cout << R"(,"gameplay":)";
    json(world.gameplay);
    std::cout << '}';
}
} // namespace probe
