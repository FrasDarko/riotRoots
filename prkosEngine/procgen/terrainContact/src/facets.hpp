// Small helpers for loose triangles (private): their corners, normals and order.
#pragma once
#include "region.hpp"

#include "prkos/procgen/terrain/contactLayer.hpp"
#include "prkos/procgen/terrainContact/traces.hpp"

#include <array>
#include <cmath>

namespace prkos::terrainContact {
/// Smaller triangles are left out, square metres: their corners are closer than a level's floats tell apart.
inline constexpr double smallestTriangleM2 = 1e-6;

using Normal = std::array<double, 3>; ///< x right, y down, z towards the viewer; of any length.

inline double dot3(const Normal& a, const Normal& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline terrain::contact::LooseVertex vertexOf(const Point3& p, const Normal& n, double open = 1) {
    const double l = std::sqrt(dot3(n, n));
    return {
        float(p.x), float(p.y), float(p.z), {float(n[0] / l), float(n[1] / l), float(n[2] / l)}, float(open)};
}
inline Point3 pointOf(const terrain::contact::LooseVertex& v) {
    return {v.x, v.y, v.depthM};
}
/// The normal of a triangle by the order of its corners; twice its area long.
inline Normal faceNormal(const Point3& a, const Point3& b, const Point3& c) {
    const double ux = b.x - a.x, uy = b.y - a.y, uz = -(b.z - a.z), vx = c.x - a.x, vy = c.y - a.y,
                 vz = -(c.z - a.z);
    return {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
}
} // namespace prkos::terrainContact
