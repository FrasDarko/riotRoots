/// @file
/// @brief Hermite axes and swept profiles. Use splineSurface(recipe, 640, .5) for a 640 px organ.
#pragma once
#include "prkos/procgen/construction/mesh.hpp"
#include <optional>

namespace prkos::construction {
struct Recipe;
/// Coordinates and optional derivatives per segment in units of organ length.
struct AxisPoint {
    Vec3 point{};
    std::optional<Vec3> tangent{};
    bool operator==(const AxisPoint&) const = default;
};
/// Basic profiles interpolate on the same longitudinal grid as the two half widths.
enum class Profile { Flat, VFold, Concave, Convex };
struct Section {
    double at = 0;
    Profile profile = Profile::Flat;
    double left = 1, right = 1, curve = 0, fold = 0, twist = 0, lift = 0, curl = 0, thickness = 0;
    bool operator==(const Section&) const = default;
};
/// Empty vectors select the default straight axis or flat sections.
struct SplineSurface {
    std::vector<AxisPoint> axis{};
    std::vector<Section> sections{};
    bool operator==(const SplineSurface&) const = default;
};
/// Precomputed vector cubic in Horner form, t in [0,1].
struct Hermite {
    Vec3 a, b, c, d;
    Vec3 point(double t) const;
    Vec3 derivative(double t) const;
};
std::vector<Hermite> hermite(std::span<const AxisPoint> axis);
/// Move a unit transverse axis between two unit tangents without introducing roll.
Vec3 transport(Vec3 side, Vec3 from, Vec3 to);
struct Sweep {
    Patch mesh;
    std::vector<Vec2> uv;
    bool closed = false;
};
/// Discrete detail tier used with Library::prepare.
int splineDetail(double pixels);
void validateSpline(const SplineSurface& s);
Sweep splineSurface(const Recipe& r, double pixels, double error);
} // namespace prkos::construction