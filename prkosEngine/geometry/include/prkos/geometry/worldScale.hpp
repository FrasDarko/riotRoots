/// @file
/// @brief Shared binary64 metric geometry for Foundry and the runtime.
/// @details All coordinates are meters, +X right and +Y down. Pure operations borrow their inputs
/// for the call, retain no references and may be called concurrently with independent outputs.
#pragma once
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos {
/// Minimum authored separation of neighboring profile X coordinates in meters.
inline constexpr double minimumPointSpacingM = 0.025;
/// Default editor snapping interval in meters.
inline constexpr double editorGridM = 0.25;

/// @brief A local or world-space position in meters, expressed in the caller's frame.
struct WorldPoint {
    double x;
    double y;
    bool operator==(const WorldPoint&) const = default;
};

/// @brief Test whether binary64 precision at this magnitude resolves half the minimum spacing.
bool isResolvableCoordinate(double meters);
/// @return Negative, zero or positive according to JS lexicographic UTF-16 code-unit order.
int compareIds(std::u16string_view left, std::u16string_view right);
/// @brief Return owned vertices after removing consecutive collinear interiors.
/// @note The reference uses a twice-triangle-area cutoff of 1e-8 square meters.
std::vector<WorldPoint> mergeCollinear(std::span<const WorldPoint> points);
/// @brief Test a metric point against an implicitly closed ring with an even-odd horizontal ray.
/// @note Accepts either winding and an empty ring. Crossing uses a half-open vertical interval.
bool insidePolygon(WorldPoint p, std::span<const WorldPoint> ring);
} // namespace prkos
