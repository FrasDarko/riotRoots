/// @file
/// @brief Identified metric shapes shared by every generator, the level document and the renderer.
/// @details All coordinates are binary64 metres with +X right and +Y down. These are plain value types:
/// copying one copies its vertices, and equality compares every field exactly.
///
/// @code
///   prkos::Path deck{u"deck", {{0, 2}, {6, 2}, {10, 1}}};       // open walking line, X increasing
///   prkos::Bounds box{.left = 2, .right = 4, .top = 0, .bottom = 2};
///   prkos::Ring outline = deck.points;                          // same storage, closes implicitly
///   auto ground = prkos::solidRegion({{-8, 4}, {8, 4}, {8, 9}, {-8, 9}});  // filled polygon, no holes
///   bool buried = ground.contains({0, 6});                    // true: inside the exterior
/// @endcode
#pragma once
#include "prkos/core/id.hpp"
#include "prkos/geometry/worldScale.hpp"
#include <algorithm>
#include <cstddef>
#include <span>

namespace prkos {
/// Ordered metric vertices. Contour and aperture rings close implicitly from last to first.
/// The same storage holds open polylines where specified.
using Ring = std::vector<WorldPoint>;

/// @brief An authored, open gameplay surface with strictly increasing X coordinates.
struct Path {
    Id id;
    Ring points;
    bool operator==(const Path&) const = default;
};

/// @return The height of a line at an x: of its nearer end beyond them.
/// @pre At least two points, x increasing.
inline double heightOn(std::span<const WorldPoint> line, double x) {
    std::size_t k = 1;
    while (k + 1 < line.size() && line[k].x < x) {
        ++k;
    }
    const auto a = line[k - 1], b = line[k];
    return a.y + (b.y - a.y) * std::clamp((x - a.x) / (b.x - a.x), 0., 1.);
}

/// @brief Axis-aligned metric bounds. Left precedes right and top precedes bottom.
struct Bounds {
    double left, right, top, bottom;
    bool operator==(const Bounds&) const = default;
};

/// @brief A filled metric polygon with optional holes, such as solid ground that generators must respect.
/// @details The exterior and every hole close implicitly and may use either winding. `bounds` is the
/// axis-aligned box of the exterior; consumers use it to skip distant regions. Build one with
/// solidRegion() to keep the box consistent.
struct SolidRegion {
    Ring exterior;
    std::vector<Ring> holes;
    Bounds bounds{};
    /// @return True if the point lies inside the exterior and outside every hole.
    bool contains(WorldPoint point) const {
        return insidePolygon(point, exterior) &&
               std::ranges::none_of(holes, [&](const auto& ring) { return insidePolygon(point, ring); });
    }
    bool operator==(const SolidRegion&) const = default;
};
/// @brief Assemble a solid region and compute its bounds from the exterior.
/// @pre The exterior has at least one vertex.
inline SolidRegion solidRegion(Ring exterior, std::vector<Ring> holes = {}) {
    Bounds box{exterior.front().x, exterior.front().x, exterior.front().y, exterior.front().y};
    for (const auto p : exterior) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return {std::move(exterior), std::move(holes), box};
}

} // namespace prkos
