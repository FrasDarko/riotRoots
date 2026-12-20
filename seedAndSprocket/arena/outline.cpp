#include "arena/outline.hpp"

#include "prkos/geometry/contours.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace seedAndSprocket::arena {
namespace {
constexpr double floorToleranceM = 0.04, slopeToleranceM = 0.1;
/// The least a floor's run covers along x, metres: anything shorter is a ledge too small to stand on.
constexpr double leastFloorM = 0.6;
constexpr double floorRise = 0.7;  ///< tan 35 degrees, where a slide down begins.
constexpr double slopeRise = 2.75; ///< tan 70 degrees, the steepest climbed.

enum class Facing { Floor, Slope, Wall };
} // namespace

prkos::Ring playOutline(const prkos::Ring& ring, Encloses inside) {
    const std::size_t n = ring.size();
    if (n < 4) {
        return ring;
    }
    const auto next = [n](std::size_t i) { return i + 1 == n ? 0 : i + 1; };
    double area = 0; // twice the signed area: positive when the ring runs clockwise on the screen
    for (std::size_t i = 0; i < n; ++i) {
        const prkos::WorldPoint a = ring[i], b = ring[next(i)];
        area += (a.x - ring[0].x) * (b.y - ring[0].y) - (b.x - ring[0].x) * (a.y - ring[0].y);
    }
    // Along a clockwise ring round rock an edge that faces up runs to the right.
    const double way = (area > 0) == (inside == Encloses::Rock) ? 1 : -1;
    std::vector<Facing> edges(n);
    for (std::size_t i = 0; i < n; ++i) {
        const prkos::WorldPoint a = ring[i], b = ring[next(i)];
        const double along = (b.x - a.x) * way, rise = std::abs(b.y - a.y);
        edges[i] = along > 0 && rise <= floorRise * along   ? Facing::Floor
                   : along > 0 && rise <= slopeRise * along ? Facing::Slope
                                                            : Facing::Wall;
    }
    // The runs of edges that can be stood on or climbed: one too short is part of the wall it juts from.
    const auto start = std::find(edges.begin(), edges.end(), Facing::Wall);
    if (start != edges.end()) {
        const std::size_t first = static_cast<std::size_t>(start - edges.begin());
        for (std::size_t k = 0; k < n;) {
            std::size_t end = k;
            double along = 0;
            while (end < n && edges[(first + end) % n] != Facing::Wall) {
                const std::size_t i = (first + end) % n;
                along += std::abs(ring[next(i)].x - ring[i].x);
                ++end;
            }
            if (end > k && along < leastFloorM) {
                for (std::size_t e = k; e < end; ++e) {
                    edges[(first + e) % n] = Facing::Wall;
                }
            }
            k = end + 1;
        }
    }
    const auto toleranceOf = [](Facing facing) {
        return facing == Facing::Floor   ? floorToleranceM
               : facing == Facing::Slope ? slopeToleranceM
                                         : outlineToleranceM;
    };
    std::vector<double> tolerances(n);
    for (std::size_t i = 0; i < n; ++i) {
        // (edge i starts at point i)
        tolerances[next(i)] = std::min(toleranceOf(edges[i]), toleranceOf(edges[next(i)]));
    }
    return prkos::geometry::simplifyRing(ring, tolerances);
}

} // namespace seedAndSprocket::arena
