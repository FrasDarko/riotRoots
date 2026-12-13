/// @file
/// @brief Identified metric shapes shared by every generator, the level document and the renderer.
/// @details All coordinates are binary64 metres with +X right and +Y down. These are plain value types:
/// copying one copies its vertices, and equality compares every field exactly.
///
/// @code
///   riot::Path deck{u"deck", {{0, 2}, {6, 2}, {10, 1}}};       // open walking line, X increasing
///   riot::Bounds box{.left = 2, .right = 4, .top = 0, .bottom = 2};
///   riot::Reservation keepClear{u"doorway", box};              // space generators must leave open
///   riot::Ring outline = deck.points;                          // same storage, closes implicitly
/// @endcode
#pragma once
#include "riot/core/id.hpp"
#include "riot/geometry/worldScale.hpp"

namespace riot {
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

/// @brief Historical spellings. The structural generator introduced these shapes, so existing code
/// refers to them as `organic::Id`, `organic::Ring` and so on. New code uses the `riot::` names.
namespace organic {
using riot::Bounds;
using riot::Id;
using riot::Path;
using riot::Reservation;
using riot::Ring;
} // namespace organic
} // namespace riot
