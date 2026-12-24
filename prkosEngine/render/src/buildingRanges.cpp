#include "buildingRanges.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace prkos::paint {
void BuildingRanges::prepare(std::span<const BuildingVertex> vertices, double metres) {
    used = 0;
    if (vertices.size() % 3 || vertices.size() > std::numeric_limits<std::uint32_t>::max() || !(metres > 0)) {
        return;
    }
    constexpr auto chunk = 3 * TriangleRuns::trianglesEach;
    for (std::size_t i = 0; i < vertices.size() && used < capacity;) {
        const auto end = std::min(vertices.size(), i + chunk - i % chunk);
        const auto& start = vertices[i];
        BuildingRange box{start.x,      start.x,          start.y, start.y,
                          start.depthM, std::uint32_t(i), 0,       std::uint32_t(i)};
        double largest = 0;
        do {
            for (const auto& v : vertices.subspan(i, 3)) {
                if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.depthM)) {
                    return;
                }
                box.left = std::min(box.left, v.x);
                box.right = std::max(box.right, v.x);
                box.top = std::min(box.top, v.y);
                box.bottom = std::max(box.bottom, v.y);
                box.closest = std::min(box.closest, v.depthM);
            }
            const auto &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
            const double area = std::abs((double(b.x) - a.x) * (double(c.y) - a.y) -
                                         (double(b.y) - a.y) * (double(c.x) - a.x));
            if (area > largest) {
                largest = area;
                box.proxy = std::uint32_t(i);
            }
            i += 3;
            box.count += 3;
        } while (i < end &&
                 (box.count < 3 * 32 ||
                  (box.count < 3 * 128 && std::max(box.right - box.left, box.bottom - box.top) < metres)));
        spans[used++] = box;
    }
}
} // namespace prkos::paint
