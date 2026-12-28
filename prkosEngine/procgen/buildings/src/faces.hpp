/// @file
/// @brief Internal to the buildings module: how the faces that run back from a cast section are shaped, for
/// what draws them (extrusion.cpp) and what describes them (shell.cpp).
/// @details From every edge of a section a face runs back into the depth. Where it leaves the front it is
/// rounded by the structure's thickness there, and where a rear wall stands behind it, it ends in a cove.
/// Both are found per point of the ring, so that the two users cannot disagree.
///
/// @code
///   const auto refined = withEndPoints(building.section);
///   const Thickness thickness(refined);
///   const auto faces = facesOf(refined, 0, thickness, building.interior, style);
///   faces.roundM[k];                    // how round the front's edge is at point k
///   faces.coveM[k];                     // the cove behind the edge from k to k + 1; 0: no wall behind it
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace prkos::buildings::detail {
/// The exponent of the front's rounding, a superellipse in depth.
inline constexpr double roundPower = 2.8;
/// A rounded edge, a cove and the edge of a window are drawn in this many steps.
inline constexpr int roundSteps = 4, coveSteps = 4, windowRoundSteps = 3;
/// The structure is probed for its thickness this far in from an edge, at most.
inline constexpr double thickestM = 3;
/// Where a ring turns less than this between two edges (the cosine), the two are one curve drawn in chords
/// and are shaded as one; a sharper corner is an edge, and each face keeps its own normal up to it.
inline constexpr double smoothCorner = .866; // 30 degrees

/// @brief The normals of a ring whose solid lies on its right, out of the solid: one per edge, and one per
/// corner between the two edges meeting there, for smooth shading of a curve.
struct RingNormals {
    std::vector<WorldPoint> edges, corners;
};
RingNormals normalsOf(const Ring& ring);
/// @return Whether the rings wind round `p` an odd number of times.
bool insideEvenOdd(std::span<const Ring> rings, WorldPoint p);
/// @return The section with a few points more along the first and the last half metre of every edge longer
/// than both together. What is measured at a ring's points runs evenly along its edges: without these, what
/// happens at the end of a long straight edge would show along all of it.
std::vector<SectionRing> withEndPoints(std::span<const SectionRing> section);

/// @brief How thick the structure of a section is at each point of its rings.
class Thickness {
public:
    /// @param section Must outlive this.
    explicit Thickness(std::span<const SectionRing> section);
    /// Twice the radius of the largest disc inside the solid that touches the ring at vertex `k` and lies
    /// along `inward`: the thickness of the final volume there, not how far a ray runs (which, at the end
    /// of a slab or in a cove, measures the length of the piece). At most `thickestM`.
    double at(size_t r, size_t k, WorldPoint inward) const;

private:
    static constexpr double cellM = .5;
    static long cellOf(double v) {
        return long(std::floor(v / cellM));
    }
    static std::uint64_t key(long x, long y) {
        return std::uint64_t(std::uint32_t(x)) << 32 | std::uint32_t(y);
    }
    std::span<const SectionRing> section_;
    std::unordered_map<std::uint64_t, std::vector<std::pair<size_t, size_t>>> cells_;
};

/// @brief The faces running back from one ring of a section, by point and by edge (from point k to k + 1).
struct RingFaces {
    RingNormals normals;
    /// By point: how far the front's edge is rounded, along the face and into the depth alike; 0 where the
    /// style has flat fronts.
    std::vector<double> roundM;
    /// By edge: how far the cove into the rear wall behind it reaches; 0 where no wall stands behind it.
    std::vector<double> coveM;
    /// By point: the share of it there. It fades out where a smooth curve leads out of the building.
    std::vector<double> coveShare;
    /// By point: whether the ring runs on in one curve there.
    std::vector<bool> smooth;
};
/// @param section The refined section (withEndPoints()). @param thickness Of the same.
RingFaces facesOf(std::span<const SectionRing> section, size_t r, const Thickness& thickness,
                  std::span<const Interior> interior, const Style& style);
} // namespace prkos::buildings::detail
