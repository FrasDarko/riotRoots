#include "prkos/geometry/worldScale.hpp"
#include <cmath>
#include <limits>

namespace prkos {
bool isResolvableCoordinate(double meters) {
    return std::isfinite(meters) &&
           std::abs(meters) * std::numeric_limits<double>::epsilon() < minimumPointSpacingM / 2;
}

int compareIds(std::u16string_view left, std::u16string_view right) {
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

bool insidePolygon(WorldPoint p, std::span<const WorldPoint> ring) {
    bool hit = false;
    for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        auto a = ring[j], b = ring[i];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            hit = !hit;
        }
    }
    return hit;
}

std::vector<WorldPoint> mergeCollinear(std::span<const WorldPoint> points) {
    // The cutoff is twice the triangle area in square meters, independent of screen scale.
    constexpr double areaTolerance = 1e-8;
    std::vector<WorldPoint> line;
    for (auto point : points) {
        while (line.size() >= 2) {
            const auto& a = line[line.size() - 2];
            const auto& b = line.back();
            const auto area = (b.y - a.y) * (point.x - b.x) - (point.y - b.y) * (b.x - a.x);
            if (std::abs(area) > areaTolerance) {
                break;
            }
            line.pop_back();
        }
        line.push_back(point);
    }
    return line;
}
} // namespace prkos
