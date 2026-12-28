/// @file
/// @brief Internal: the plane geometry the steps of planLamp() share. Angles of branches are measured from
/// straight down towards the right (atan2(dx, dy)); normals of outlines are ordinary (cos, sin).
#pragma once
#include "prkos/procgen/lightFixtures/plan.hpp"

#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

namespace prkos::lightFixtures::detail {
inline WorldPoint operator+(WorldPoint a, WorldPoint b) {
    return {a.x + b.x, a.y + b.y};
}
inline WorldPoint operator-(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
inline WorldPoint operator*(WorldPoint a, double k) {
    return {a.x * k, a.y * k};
}
inline double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
inline double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
inline double length(WorldPoint a) {
    return std::hypot(a.x, a.y);
}
inline double distance(WorldPoint a, WorldPoint b) {
    return length(a - b);
}
inline WorldPoint lerp(WorldPoint a, WorldPoint b, double t) {
    return a + (b - a) * t;
}
/// The angle a branch goes at from one point to another.
inline double heading(WorldPoint from, WorldPoint to) {
    return std::atan2(to.x - from.x, to.y - from.y);
}
inline WorldPoint along(WorldPoint from, double angle, double by) {
    return {from.x + std::sin(angle) * by, from.y + std::cos(angle) * by};
}
/// The shortest turn that makes an angle.
inline double turn(double angle) {
    return std::atan2(std::sin(angle), std::cos(angle));
}
/// The unit vector of the k-th of `count` directions all round.
inline WorldPoint direction(std::size_t k, std::size_t count) {
    const double angle = 2 * std::numbers::pi * double(k) / double(count);
    return {std::cos(angle), std::sin(angle)};
}

/// @brief The random numbers of a lamp, from -1 to 1.
class Noise {
public:
    explicit Noise(std::uint32_t seed) : state(seed) {}
    double operator()() {
        state = 1664525u * state + 1013904223u;
        return 2 * double(state) / 4294967296. - 1;
    }

private:
    std::uint32_t state;
};

/// @brief A convex obstacle as the lines round it: outside where dot(p, normal) is more than `at` for one.
struct Obstacle {
    struct Line {
        WorldPoint normal; ///< Outwards, unit.
        double at;
    };
    std::vector<Line> lines;
    /// How far a point lies outside, at least; negative inside.
    double gap(WorldPoint p) const {
        double most = -1e300;
        for (const auto& line : lines) {
            most = std::max(most, dot(p, line.normal) - line.at);
        }
        return most;
    }
    /// Whether a segment that is `radiusA` wide at one end and `radiusB` at the other passes through it.
    bool meets(WorldPoint a, WorldPoint b, double radiusA, double radiusB) const;
};
Obstacle obstacleOf(std::span<const WorldPoint> convex);
/// The same for the outline of a balloon: 24 lines round it.
Obstacle obstacleOf(const Glass& glass);

/// How far an outline reaches along each of the 12 directions balloons are kept apart in.
inline constexpr std::size_t spanAxes = 12;
struct Span {
    double from, to;
};
using Spans = std::array<Span, spanAxes>;
WorldPoint spanAxis(std::size_t k);
Spans spansOf(std::span<const WorldPoint> outline);

/// Steps 1 and 2: the balloons where they hang, with their contacts.
std::vector<Glass> hangBalloons(const PlanInput& input, std::vector<PlanProblem>& problems);
/// Steps 3 to 5, and the seats.
void growBranches(const PlanInput& input, LampPlan& plan);
} // namespace prkos::lightFixtures::detail
