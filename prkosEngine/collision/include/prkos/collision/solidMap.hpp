/// @file
/// @brief A level's solid as a bitmap: filled from polygons, asked point by point.
/// @details The simplest thing that answers a `SolidQuery`, and a fast one: a rectangle of cells, each
/// inside the level or not. A test course drawn with the mouse is one; a generated level can be
/// rasterised into one where its exact collision is too slow to ask thousands of times a frame.
/// Coordinates are the caller's units, x to the right and y downwards, from (0, 0) at the map's top left.
///
/// @code
///   prkos::collision::SolidMap map(1200, 400, /*cellsPerUnit=*/2);          // 2 cm cells at 4 cm a unit
///   std::vector<std::vector<prkos::math::Vec2>> polygons = {{{0, 330}, {1200, 330}, {1200, 400}, {0, 400}}};
///   map.fill(polygons);
///   bool inside = map.solid(600, 350);                                        // true
///   auto top = map.groundAt(600, 300);                                        // 330
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace prkos::collision {

/// @brief What lies beyond each side of a map.
struct SolidOutside {
    bool left = true;    ///< A wall left of x = 0.
    bool right = true;   ///< A wall right of the width.
    bool top = false;    ///< Open sky above y = 0.
    bool bottom = false; ///< An open pit below the height.
};

/// @brief An occupancy bitmap. Reading is safe from several threads while nothing fills it.
class SolidMap {
public:
    /// @param width,height Size in units.
    /// @param cellsPerUnit Cells along one unit; 2 gives the prototype's 2 cm cells.
    SolidMap(double width, double height, int cellsPerUnit, SolidOutside outside = {});

    /// @brief Replace the content by the union of closed polygons, each filled by the non-zero rule.
    /// A cell is solid when its centre is inside. Polygons of fewer than three points are skipped.
    void fill(std::span<const std::vector<math::Vec2>> polygons);

    /// @return True inside the level; outside the map as `SolidOutside` says.
    bool solid(double x, double y) const;
    bool operator()(double x, double y) const {
        return solid(x, y);
    }

    /// @brief The top of the ground on the vertical through x near the height `yNear`: up while inside
    /// (at most `up`, a step; more is a wall), else down while outside (at most `down`; more is a gap).
    std::optional<double> groundAt(double x, double yNear, double up = 16, double down = 24) const;
    /// @brief `groundAt` averaged over a window of 1.5 units by each cell column's overlap: a slope's
    /// staircase of cells becomes its line, and the answer changes continuously with x.
    std::optional<double> smoothGroundAt(double x, double yNear, double up, double down) const;

    double width() const {
        return width_;
    }
    double height() const {
        return height_;
    }
    int cellsPerUnit() const {
        return cellsPerUnit_;
    }

private:
    double width_;
    double height_;
    int cellsPerUnit_;
    int columns_;
    int rows_;
    SolidOutside outside_;
    std::vector<std::uint8_t> cells_; // rows_ x columns_, 1 = solid
};

} // namespace prkos::collision
