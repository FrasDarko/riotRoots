#include "triangleRuns.hpp"

#include <algorithm>
#include <limits>

namespace prkos::paint {
namespace {
constexpr std::size_t verticesEach = 3 * TriangleRuns::trianglesEach;
constexpr double far = std::numeric_limits<double>::infinity();
constexpr Bounds nowhere{far, -far, far, -far};

Bounds joined(const Bounds& a, const Bounds& b) {
    return {std::min(a.left, b.left), std::max(a.right, b.right), std::min(a.top, b.top),
            std::max(a.bottom, b.bottom)};
}
} // namespace

TriangleRuns::TriangleRuns(std::span<const BuildingVertex> vertices) : count(std::uint32_t(vertices.size())) {
    chunks.reserve((vertices.size() + verticesEach - 1) / verticesEach);
    Bounds whole = nowhere;
    for (std::size_t from = 0; from < vertices.size(); from += verticesEach) {
        Bounds box = nowhere;
        for (const auto& v : vertices.subspan(from, std::min(verticesEach, vertices.size() - from))) {
            box = joined(box, {v.x, v.x, v.y, v.y});
        }
        chunks.push_back(box);
        whole = joined(whole, box);
    }
    all = chunks.empty() ? Bounds{} : whole;
}

void TriangleRuns::within(const Bounds& area, std::vector<Run>& found) const {
    found.clear();
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        const auto& box = chunks[i];
        if (box.right < area.left || box.left > area.right || box.bottom < area.top ||
            box.top > area.bottom) {
            continue;
        }
        const auto first = std::uint32_t(i * verticesEach);
        const auto size = std::min(std::uint32_t(verticesEach), count - first);
        if (!found.empty() && found.back().first + found.back().count == first) {
            found.back().count += size;
        } else {
            found.push_back({first, size});
        }
    }
}
} // namespace prkos::paint
