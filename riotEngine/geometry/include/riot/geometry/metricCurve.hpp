#pragma once
/// @file
/// @brief Metric parametric curve operations. Geometry uses binary64 metres and positive Y down.
#include "riot/geometry/worldScale.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace riot::geometry {
/// @param p Endpoints at indices 0 and 3, tangent handles at 1 and 2, in world metres.
/// @param t Dimensionless parameter along the segment.
/// @return The metric curve position without sampling or side effects.
/// @brief Evaluate a cubic Bézier with ordered endpoints and tangent handles, 0 <= t <= 1.
inline WorldPoint cubicPoint(const std::array<WorldPoint, 4>& p, double t) {
    const double q = 1 - t;
    auto component = [&](double a, double b, double c, double d) {
        return q * q * q * a + 3 * q * q * t * b + 3 * q * t * t * c + t * t * t * d;
    };
    return {component(p[0].x, p[1].x, p[2].x, p[3].x), component(p[0].y, p[1].y, p[2].y, p[3].y)};
}
/// @brief Append endpoints of a sampled smooth interval to an existing polyline.
/// @details Recursively tests three interior positions against the segment, in metres. This is a chord
/// deviation estimator for low-frequency curves. Call separately at every known join. Fails if the
/// subdivision limit cannot meet tolerance. The caller supplies the initial point and owns the output.
/// @pre Positions and positive tolerance are finite. Start each new interval at recursion depth zero.
/// @return True on success. Discard partial output on failure.
template <class Curve>
bool sampleCurve(const Curve& curve, double from, double to, WorldPoint a, WorldPoint b, double toleranceM,
                 std::vector<WorldPoint>& points, unsigned depth = 0) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    double error = 0;
    WorldPoint middle{};
    for (double u : {.25, .5, .75}) {
        const auto p = curve(std::lerp(from, to, u));
        if (u == .5) {
            middle = p;
        }
        const double station =
            length == 0 ? 0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0., 1.);
        error = std::max(error, std::hypot(p.x - (a.x + dx * station), p.y - (a.y + dy * station)));
    }
    if (error <= toleranceM) {
        points.push_back(b);
        return true;
    }
    if (depth >= 16) {
        return false;
    }
    const auto half = std::midpoint(from, to);
    return sampleCurve(curve, from, half, a, middle, toleranceM, points, depth + 1) &&
           sampleCurve(curve, half, to, middle, b, toleranceM, points, depth + 1);
}
} // namespace riot::geometry
