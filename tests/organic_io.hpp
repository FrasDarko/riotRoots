#pragma once
#include "../src/organic/sections.hpp"
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace probe {
using namespace riot;
using namespace riot::organic;
// IDs enter as hexadecimal UTF-16 code units, including otherwise unrepresentable lone surrogates.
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
inline WorldPoint point() {
    WorldPoint p{};
    std::cin >> p.x >> p.y;
    return p;
}
inline size_t count(size_t limit) {
    size_t n{};
    std::cin >> n;
    if (n > limit) {
        throw std::invalid_argument("Input exceeds reference budget");
    }
    return n;
}
inline Path path() {
    Path p{readId(), {}};
    const auto n = count(256);
    for (size_t i = 0; i < n; ++i) {
        p.points.push_back(point());
    }
    return p;
}
inline Mount anchor() {
    return {readId(), point()};
}
inline void json(const Id& s) {
    std::cout << '"';
    for (char16_t unit : s) {
        std::cout << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(unit);
    }
    std::cout << std::dec << '"';
}
inline void json(WorldPoint p) {
    std::cout << "{\"x\":" << p.x << ",\"y\":" << p.y << "}";
}
inline void json(const GuidePoint& p) {
    std::cout << "{\"x\":" << p.x << ",\"y\":" << p.y << ",\"s\":" << p.s << "}";
}
template <class T> void json(const std::vector<T>& values);
inline void json(const Part& p);
inline void json(const Path& p);
inline void json(const Edge& e);
inline void json(const Node& n);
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
    std::cout << ",\"collision\":false";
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
} // namespace probe
