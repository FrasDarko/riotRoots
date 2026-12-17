/// @file
/// @brief Identified metric shapes shared by every generator, the level document and the renderer.
/// @details All coordinates are binary64 metres with +X right and +Y down. These are plain value types:
/// copying one copies its vertices, and equality compares every field exactly.
///
/// @code
///   prkos::Path deck{u"deck", {{0, 2}, {6, 2}, {10, 1}}};       // open walking line, X increasing
///   prkos::Bounds box{.left = 2, .right = 4, .top = 0, .bottom = 2};
///   prkos::Reservation keepClear{u"doorway", box};              // space generators must leave open
///   prkos::Ring outline = deck.points;                          // same storage, closes implicitly
///   auto ground = prkos::solidRegion({{-8, 4}, {8, 4}, {8, 9}, {-8, 9}});  // filled polygon, no holes
///   bool buried = ground.contains({0, 6});                    // true: inside the exterior
/// @endcode
#pragma once
#include "prkos/core/id.hpp"
#include "prkos/geometry/worldScale.hpp"
#include <algorithm>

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

/// @brief Axis-aligned metric bounds. Left precedes right and top precedes bottom.
struct Bounds {
    double left, right, top, bottom;
    bool operator==(const Bounds&) const = default;
};

/// @brief Authored space that generated solids and their blend clearance must leave open.
struct Reservation {
    Id id;
    Bounds bounds;
    bool operator==(const Reservation&) const = default;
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

/// @brief Historical spellings. The structural generator introduced these shapes, so existing code
/// refers to them as `organic::Id`, `organic::Ring` and so on. New code uses the `prkos::` names.
namespace organic {
using prkos::Bounds;
using prkos::Id;
using prkos::Path;
using prkos::Reservation;
using prkos::Ring;
} // namespace organic
} // namespace prkos
