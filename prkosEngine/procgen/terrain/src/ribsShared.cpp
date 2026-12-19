// Helpers shared by the rib frames (ribsShared.hpp), moved unchanged from ribsFrames.cpp.
#include "ribsShared.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"

namespace prkos::terrain::ribs::detail {
using core::r2;

double smin(double a, double b, double k) {
    const double h = jsMax(k - std::abs(a - b), 0) / k;
    return jsMin(a, b) - h * h * k / 4;
}

bool validGrid(const FrameOptions& o) {
    if (o.nx < 2 || o.ny < 2) {
        return false;
    }
    const std::size_t N = static_cast<std::size_t>(o.nx) * o.ny;
    return o.mask.size() >= N && (o.cap.empty() || o.cap.size() >= N);
}

Ring holeRing(const Ring& r) {
    Ring out = core::reverseRing(r);
    for (double& v : out) {
        v = r2(v);
    }
    return out;
}

int stepsOf(const FrameOptions& o) {
    return o.steps && *o.steps != 0 ? *o.steps : 5;
}

// OVAL OPENINGS (option oval = radius, see VORONOI): the outline of an opening smoothed like a curve under
// curvature flow over about `radius` world units - the sharp corners of a Voronoi cell round off, its long
// sides stay - and then scaled about its centroid back to its area (the flow shrinks it), so the openings
// keep their size and number. Resampled at ~2 units first; N steps of p += 0.5 * (mean of the two
// neighbours - p) smooth like a Gaussian of sigma = spacing * sqrt(N / 2), so N = 2 * (radius / spacing)^2
Ring ovalRing(const Ring& r, double radius) {
    const int n0 = static_cast<int>(r.size() / 2);
    double per = 0;
    for (int i = 0; i < n0; i++) {
        const int j = (i + 1) % n0;
        per += jsm::hypot(r[2 * j] - r[2 * i], r[2 * j + 1] - r[2 * i + 1]);
    }
    const int n = static_cast<int>(std::max(16.0, jsm::round(per / 2)));
    const double h = per / n;
    std::vector<double> P(2 * static_cast<std::size_t>(n));
    double acc = 0;
    for (int k = 0, i = 0; k < n; k++) { // point k at arc length k * h
        const double want = k * h;
        for (;;) {
            const int j = (i + 1) % n0;
            const double sl = jsm::hypot(r[2 * j] - r[2 * i], r[2 * j + 1] - r[2 * i + 1]);
            if (acc + sl >= want || i >= n0 - 1) {
                const double t = sl > 0 ? std::min(1.0, std::max(0.0, (want - acc) / sl)) : 0;
                P[2 * k] = r[2 * i] + (r[2 * j] - r[2 * i]) * t;
                P[2 * k + 1] = r[2 * i + 1] + (r[2 * j + 1] - r[2 * i + 1]) * t;
                break;
            }
            acc += sl;
            i++;
        }
    }
    const double steps = jsMin(400, std::ceil(2 * ((radius / h) * (radius / h))));
    std::vector<double> Q(2 * static_cast<std::size_t>(n));
    for (double s = 0; s < steps; s++) {
        for (int k = 0; k < n; k++) {
            const int a = (k + n - 1) % n, b = (k + 1) % n;
            Q[2 * k] = P[2 * k] + 0.5 * ((P[2 * a] + P[2 * b]) / 2 - P[2 * k]);
            Q[2 * k + 1] = P[2 * k + 1] + 0.5 * ((P[2 * a + 1] + P[2 * b + 1]) / 2 - P[2 * k + 1]);
        }
        P = Q;
    }
    Ring out = P;
    const double A0 = std::abs(core::ringArea(r)), A1 = std::abs(core::ringArea(out));
    if (!(A1 > 0)) {
        return r;
    }
    double cx = 0, cy = 0;
    for (int k = 0; k < n; k++) {
        cx += out[2 * k];
        cy += out[2 * k + 1];
    }
    cx /= n;
    cy /= n;
    const double f = std::sqrt(A0 / A1);
    for (int k = 0; k < n; k++) {
        out[2 * k] = cx + (out[2 * k] - cx) * f;
        out[2 * k + 1] = cy + (out[2 * k + 1] - cy) * f;
    }
    return out;
}

} // namespace prkos::terrain::ribs::detail
