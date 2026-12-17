#include "prkos/math/quaternion.hpp"

#include <cmath>
#include <numbers>

namespace prkos::math {

Quat axisAngle(Vec3 axis, double angleRad) {
    const double s = std::sin(angleRad / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angleRad / 2)};
}

Quat rotX(double angleRad) {
    return {std::sin(angleRad / 2), 0, 0, std::cos(angleRad / 2)};
}

Quat rotY(double angleRad) {
    return {0, std::sin(angleRad / 2), 0, std::cos(angleRad / 2)};
}

Quat rotZ(double angleRad) {
    return {0, 0, std::sin(angleRad / 2), std::cos(angleRad / 2)};
}

Quat normalized(Quat q) {
    const double l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    const double k = l != 0 ? l : 1;
    return {q.x / k, q.y / k, q.z / k, q.w / k};
}

Quat nlerp(Quat a, Quat b, double t) {
    const double s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1 : 1;
    return normalized({a.x + (s * b.x - a.x) * t, a.y + (s * b.y - a.y) * t, a.z + (s * b.z - a.z) * t,
                       a.w + (s * b.w - a.w) * t});
}

Quat slerp(Quat a, Quat b, double t) {
    double d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    double s = 1;
    if (d < 0) {
        d = -d;
        s = -1;
    }
    if (d > 0.9995) {
        return nlerp(a, b, t);
    }
    const double th = std::acos(d);
    const double k0 = std::sin((1 - t) * th) / std::sin(th);
    const double k1 = s * std::sin(t * th) / std::sin(th);
    return {a.x * k0 + b.x * k1, a.y * k0 + b.y * k1, a.z * k0 + b.z * k1, a.w * k0 + b.w * k1};
}

Quat expMap(Vec3 v) {
    const double th = std::hypot(v.x, v.y, v.z);
    // sin(th / 2) / th tends to 1/2 - th^2 / 48 near zero, where the quotient itself loses its digits.
    const double k = th < 1e-4 ? 0.5 - th * th / 48 : std::sin(th / 2) / th;
    return {v.x * k, v.y * k, v.z * k, std::cos(th / 2)};
}

Vec3 logMap(Quat q) {
    const double s = q.w < 0 ? -1 : 1;
    const double x = q.x * s;
    const double y = q.y * s;
    const double z = q.z * s;
    const double w = q.w * s;
    const double n = std::hypot(x, y, z);
    if (n < 1e-9) {
        return {2 * x, 2 * y, 2 * z};
    }
    const double k = 2 * std::atan2(n, w) / n;
    return {x * k, y * k, z * k};
}

double twistAngle(Quat q, Vec3 u) {
    const double p = q.x * u.x + q.y * u.y + q.z * u.z;
    double a = 2 * std::atan2(p, q.w);
    if (a > std::numbers::pi) {
        a -= 2 * std::numbers::pi;
    } else if (a <= -std::numbers::pi) {
        a += 2 * std::numbers::pi;
    }
    return a;
}

SwingTwist swingTwist(Quat q, Vec3 u) {
    const double p = q.x * u.x + q.y * u.y + q.z * u.z;
    Quat twist{u.x * p, u.y * p, u.z * p, q.w};
    const double l = std::sqrt(twist.x * twist.x + twist.y * twist.y + twist.z * twist.z + twist.w * twist.w);
    twist = l < 1e-9 ? Quat{} : Quat{twist.x / l, twist.y / l, twist.z / l, twist.w / l};
    return {q * conjugate(twist), twist};
}

Quat fromBasis(Vec3 x, Vec3 y, Vec3 z) {
    // Shepperd's method: divide by the largest of the four candidates, so no branch loses precision.
    const double m00 = x.x, m10 = x.y, m20 = x.z;
    const double m01 = y.x, m11 = y.y, m21 = y.z;
    const double m02 = z.x, m12 = z.y, m22 = z.z;
    const double tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) {
        const double s = std::sqrt(tr + 1) * 2;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, s / 4};
    } else if (m00 > m11 && m00 > m22) {
        const double s = std::sqrt(1 + m00 - m11 - m22) * 2;
        q = {s / 4, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const double s = std::sqrt(1 + m11 - m00 - m22) * 2;
        q = {(m01 + m10) / s, s / 4, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const double s = std::sqrt(1 + m22 - m00 - m11) * 2;
        q = {(m02 + m20) / s, (m12 + m21) / s, s / 4, (m10 - m01) / s};
    }
    return normalized(q);
}

} // namespace prkos::math
