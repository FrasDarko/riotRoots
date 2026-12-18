// Helpers shared by the rib frames of the Legacy look (ribsFrames.cpp) and of OchreV1 (ribsOchre.cpp): the
// distance fields of a frame's grid, the smooth minimum and the smoothing of an opening's outline.
// Moved here unchanged from ribsFrames.cpp; keep the order of floating-point operations (DETERMINISM.md).
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/ribs.hpp"
#include "ribsInternal.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace prkos::terrain::ribs::detail {
/// Smooth minimum of a and b: the corner between the two is rounded with a radius of about k.
double smin(double a, double b, double k);

/// The node grid of the masks with the distance fields of a frame: what `bil`, `Dat`, `Dair` and
/// `Dcap` of the reference close over.
struct Distances {
    int nx{}, ny{};
    double g{}, y0{};
    std::vector<float> D;    ///< distance to the part's outline (world units)
    std::vector<float> airD; ///< with a cap: distance to the open air (outside the part and the cap)
    std::vector<float> capD; ///< with a cap: distance to the cap
    bool hasCap{};           ///< `Dcap != null`

    /// Distance from node `k` to the open air (Dair at a node).
    double airAt(std::size_t k) const {
        return static_cast<double>((hasCap ? airD : D)[k]);
    }

    /// bil(A)(x, y): bilinear interpolation of a node array.
    double bil(const std::vector<float>& A, double x, double y) const {
        const double fx = core::clamp(x / g, 0, nx - 1.001), fy = core::clamp((y - y0) / g, 0, ny - 1.001);
        if (!(fx >= 0) || !(fy >= 0)) {
            return NOT_A_NUMBER; // a NaN point, or a grid of one row / column: the reference reads undefined
        }
        const int i = static_cast<int>(std::floor(fx)), j = static_cast<int>(std::floor(fy));
        const double u = fx - i, v = fy - j;
        const std::size_t k = static_cast<std::size_t>(j) * nx + i;
        return (A[k] * (1 - u) + A[k + 1] * u) * (1 - v) + (A[k + nx] * (1 - u) + A[k + nx + 1] * u) * v;
    }
    double Dat(double x, double y) const {
        return bil(D, x, y);
    }
    double Dair(double x, double y) const {
        return bil(hasCap ? airD : D, x, y);
    }
    double Dcap(double x, double y) const {
        return bil(capD, x, y);
    }

    /// The common start of struts and ribFrame: the distance to the body outline and, with the cap band
    /// given, the distance to the open air (outside the body and the cap) and to the cap. The openings
    /// keep `rim` from the open air but only `capRim` from the cap, joined by a wide smooth minimum: the
    /// struts flare into the cap's underside instead of a beam of rock running along under it.
    void measure(const FrameOptions& o) {
        nx = o.nx;
        ny = o.ny;
        g = o.g;
        y0 = o.y0;
        const std::size_t N = static_cast<std::size_t>(nx) * ny;
        D = core::chamferDT(std::vector<std::uint8_t>(o.mask.begin(), o.mask.end()), nx, ny, g);
        if (!o.cap.empty()) {
            std::vector<std::uint8_t> a(N), c(N);
            for (std::size_t k = 0; k < N; k++) {
                a[k] = o.mask[k] || o.cap[k] ? 1 : 0;
                c[k] = o.cap[k] ? 0 : 1;
            }
            airD = core::chamferDT(a, nx, ny, g);
            capD = core::chamferDT(c, nx, ny, g);
            hasCap = true;
        }
    }
};

/// The masks must cover the grid (a precondition; the reference would read undefined nodes as empty).
bool validGrid(const FrameOptions& o);
/// `ring.map(r2)` of the reversed ring: the outline of a hole.
Ring holeRing(const Ring& r);
/// `o.steps || 5`
int stepsOf(const FrameOptions& o);
/// OVAL OPENINGS: the outline smoothed like a curve under curvature flow over about `radius` world units,
/// then scaled about its centroid back to its area (see the comment in ribsShared.cpp).
Ring ovalRing(const Ring& r, double radius);
} // namespace prkos::terrain::ribs::detail
