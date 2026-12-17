/// @file
/// @brief Unit quaternions for joint rotations: composition, interpolation, the exponential map and the
/// swing-twist split.
/// @details Conventions: components [x, y, z, w]; `q * v * q^-1` rotates v; `a * b` applies b first, then
/// a. Rotation vectors (axis times angle in radians) are the exponential map's argument (Grassia 1998)
/// and are what joint parameters, limits and springs work in. A rotation splits as swing * twist, the
/// twist about a given unit axis (Dobrowolski 2015). Every function is pure.
///
/// @code
///   using namespace prkos::math;
///   Quat hip = expMap({0, 0, 0.5}) * axisAngle({0, 1, 0}, 0.1);   // swing, then twist about the bone
///   Vec3 knee = rotate(hip, {0, -43.7, 0});
///   SwingTwist parts = swingTwist(hip, {0, 1, 0});
///   double twistRad = twistAngle(parts.twist, {0, 1, 0});          // 0.1
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <cstddef>

namespace prkos::math {

/// @brief A rotation as a unit quaternion; the default is no rotation.
struct Quat {
    double x = 0;
    double y = 0;
    double z = 0;
    double w = 1;
    constexpr double& operator[](std::size_t i) {
        return i == 0 ? x : i == 1 ? y : i == 2 ? z : w;
    }
    constexpr double operator[](std::size_t i) const {
        return i == 0 ? x : i == 1 ? y : i == 2 ? z : w;
    }
    bool operator==(const Quat&) const = default;
};

/// @brief The rotation by `angleRad` about the unit vector `axis`.
Quat axisAngle(Vec3 axis, double angleRad);
Quat rotX(double angleRad);
Quat rotY(double angleRad);
Quat rotZ(double angleRad);
/// @brief Compose two rotations: b first, then a.
constexpr Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
/// @brief The inverse of a unit quaternion.
constexpr Quat conjugate(Quat q) {
    return {-q.x, -q.y, -q.z, q.w};
}
/// @brief Rotate a vector.
constexpr Vec3 rotate(Quat q, Vec3 v) {
    const double tx = 2 * (q.y * v.z - q.z * v.y);
    const double ty = 2 * (q.z * v.x - q.x * v.z);
    const double tz = 2 * (q.x * v.y - q.y * v.x);
    return {v.x + q.w * tx + q.y * tz - q.z * ty, v.y + q.w * ty + q.z * tx - q.x * tz,
            v.z + q.w * tz + q.x * ty - q.y * tx};
}
/// @return q scaled to unit length; q itself when its length is zero.
Quat normalized(Quat q);
/// @brief Normalised linear interpolation along the shorter way (q and -q are one rotation).
Quat nlerp(Quat a, Quat b, double t);
/// @brief Spherical interpolation along the shorter way (Shoemake 1985); nlerp when nearly parallel.
Quat slerp(Quat a, Quat b, double t);
/// @brief Exponential map: a rotation vector (axis times angle, radians) to its quaternion.
Quat expMap(Vec3 rotationVector);
/// @brief Logarithm: the rotation vector of the shorter rotation q stands for.
Vec3 logMap(Quat q);
/// @brief Signed angle of the rotation of q about the unit axis, in (-pi, pi].
double twistAngle(Quat q, Vec3 axis);

/// @brief A rotation split into a swing and a twist: q = swing * twist.
struct SwingTwist {
    Quat swing;
    Quat twist;
};
/// @brief Split q about the unit axis. At a swing of 180 degrees the twist is undefined and returned as
/// no rotation.
SwingTwist swingTwist(Quat q, Vec3 axis);
/// @brief The rotation whose columns are the orthonormal, right-handed vectors x, y, z.
Quat fromBasis(Vec3 x, Vec3 y, Vec3 z);

} // namespace prkos::math
