#include "prkos/collision/solidMap.hpp"

#include "prkos/collision/surface.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace prkos::collision {
using math::Vec2;

SolidMap::SolidMap(double width, double height, int cellsPerUnit, SolidOutside outside)
    : width_(width), height_(height), cellsPerUnit_(cellsPerUnit),
      columns_(static_cast<int>(std::lround(width * cellsPerUnit))),
      rows_(static_cast<int>(std::lround(height * cellsPerUnit))), outside_(outside),
      cells_(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_), 0) {}

void SolidMap::fill(std::span<const std::vector<Vec2>> polygons) {
    std::fill(cells_.begin(), cells_.end(), std::uint8_t{0});
    std::vector<std::pair<double, int>> crossings; // x of an edge on the row's line, and its direction
    for (const auto& polygon : polygons) {
        if (polygon.size() < 3) {
            continue;
        }
        double low = polygon[0].y;
        double high = polygon[0].y;
        for (const Vec2& p : polygon) {
            low = std::min(low, p.y);
            high = std::max(high, p.y);
        }
        const int firstRow = std::max(0, static_cast<int>(std::floor(low * cellsPerUnit_)));
        const int lastRow = std::min(rows_ - 1, static_cast<int>(std::ceil(high * cellsPerUnit_)));
        for (int row = firstRow; row <= lastRow; ++row) {
            const double y = (row + 0.5) / cellsPerUnit_;
            crossings.clear();
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const Vec2 a = polygon[i];
                const Vec2 b = polygon[(i + 1) % polygon.size()];
                // Half-open in y, so a vertex on the line counts for one of its two edges only.
                if ((a.y <= y) == (b.y <= y)) {
                    continue;
                }
                crossings.emplace_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), b.y > a.y ? 1 : -1);
            }
            std::sort(crossings.begin(), crossings.end());
            int winding = 0;
            for (std::size_t i = 0; i + 1 < crossings.size(); ++i) {
                winding += crossings[i].second;
                if (winding == 0) {
                    continue;
                }
                // Cells whose centre lies in [x0, x1).
                const int from =
                    std::max(0, static_cast<int>(std::ceil(crossings[i].first * cellsPerUnit_ - 0.5)));
                const int to =
                    std::min(columns_ - 1,
                             static_cast<int>(std::ceil(crossings[i + 1].first * cellsPerUnit_ - 0.5)) - 1);
                for (int column = from; column <= to; ++column) {
                    cells_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) +
                           static_cast<std::size_t>(column)] = 1;
                }
            }
        }
    }
}

bool SolidMap::solid(double x, double y) const {
    if (x < 0) {
        return outside_.left;
    }
    if (x >= width_) {
        return outside_.right;
    }
    if (y < 0) {
        return outside_.top;
    }
    if (y >= height_) {
        return outside_.bottom;
    }
    const auto row =
        static_cast<std::size_t>(std::min(rows_ - 1, static_cast<int>(std::floor(y * cellsPerUnit_))));
    const auto column =
        static_cast<std::size_t>(std::min(columns_ - 1, static_cast<int>(std::floor(x * cellsPerUnit_))));
    return cells_[row * static_cast<std::size_t>(columns_) + column] == 1;
}

std::optional<double> SolidMap::groundAt(double x, double yNear, double up, double down) const {
    const auto q = surfaceOnLine(*this, {x, yNear}, {0, -1}, up, down);
    return q ? std::optional<double>(q->y) : std::nullopt;
}

std::optional<double> SolidMap::smoothGroundAt(double x, double yNear, double up, double down) const {
    const double half = 0.75;
    const int first = static_cast<int>(std::floor((x - half) * cellsPerUnit_));
    const int last = static_cast<int>(std::floor((x + half) * cellsPerUnit_));
    double sum = 0;
    double weight = 0;
    for (int c = first; c <= last; ++c) {
        const double lo = std::max(x - half, static_cast<double>(c) / cellsPerUnit_);
        const double hi = std::min(x + half, static_cast<double>(c + 1) / cellsPerUnit_);
        if (hi <= lo) {
            continue;
        }
        const auto g = groundAt((c + 0.5) / cellsPerUnit_, yNear, up, down);
        if (!g) {
            continue;
        }
        sum += *g * (hi - lo);
        weight += hi - lo;
    }
    return weight > 0 ? std::optional<double>(sum / weight) : std::nullopt;
}

} // namespace prkos::collision
