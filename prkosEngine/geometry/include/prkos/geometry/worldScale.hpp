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

/// @brief A requested X with an optional surface height. A missing height denotes an uncovered interval.
struct ProfileSample {
    double x;
    std::optional<double> y;
};

/// @brief Test whether binary64 precision at this magnitude resolves half the minimum spacing.
bool isResolvableCoordinate(double meters);
/// @brief Return true for the historical heavy structural profile tag.
bool isHeavyProfile(std::string_view profile);
/// @return Negative, zero or positive according to JS lexicographic UTF-16 code-unit order.
int compareIds(std::u16string_view left, std::u16string_view right);
/// @brief Apply the 4.2 nested maximum/minimum, preserving NaN, signed zero and reversed-bound behavior.
double clampValue(double value, double lower, double upper);
/// @brief Linearly interpolate a metric profile, including its endpoints.
/// @pre Successive vertices have strictly increasing X.
/// @return World Y in meters, or an empty optional if no segment covers x.
std::optional<double> sampleSurface(std::span<const WorldPoint> profile, double x);
/// @brief Sample a strictly increasing profile in metres and clamp outside it to the nearest endpoint.
/// @pre At least two finite points with distinct X values. The caller retains the span.
/// @return The original Y verbatim at authored stations, or the interpolated segment height.
double profileHeight(std::span<const WorldPoint> profile, double x);
/// @brief Return owned vertices after removing consecutive collinear interiors.
/// @note The reference uses a twice-triangle-area cutoff of 1e-8 square meters.
std::vector<WorldPoint> mergeCollinear(std::span<const WorldPoint> points);
/// @brief Test a metric point against an implicitly closed ring with an even-odd horizontal ray.
/// @note Accepts either winding and an empty ring. Crossing uses a half-open vertical interval.
bool insidePolygon(WorldPoint p, std::span<const WorldPoint> ring);
/// @brief Sample each boundary and retain the authored vertices strictly between them.
/// @see sampleSurface
std::vector<ProfileSample> bridgeBay(std::span<const WorldPoint> profile, double left, double right);

/// @brief Authored bearing or local socket with a stable, unnormalized UTF-16 identifier.
struct Mount {
    std::u16string id;
    WorldPoint position;
    std::string kind = "mount";        ///< Organic generation requires an explicitly confirmed mount.
    std::u16string justification = {}; ///< Optional authored provenance preserved with the mount.
    bool operator==(const Mount&) const = default;
};
/// @brief Static instance transform and owned sockets in the module's local frame.
struct ModulePlacement {
    std::u16string id;
    WorldPoint position; ///< World-space location of the module origin.
    double rotationRad;  ///< Clockwise rotation in radians in a +Y-down frame.
    std::vector<Mount> sockets;
};
/// @brief Rotate a local point about the local origin, then translate it into world space.
WorldPoint transformPoint(WorldPoint local, WorldPoint origin, double rotationRad);
/// @brief Copy authored bearings, then append transformed module sockets in declaration order.
/// @return Owned world-space mounts. Each socket receives the stable JSON pair of module and socket IDs.
std::vector<Mount> placedAnchors(std::span<const Mount> authored, std::span<const ModulePlacement> modules);
} // namespace prkos
