/// @file
/// @brief Plain 2D and 3D vectors of doubles and the operations on them.
/// @details No frame or unit is implied: the caller's comments say whether a vector is metres in the
/// world, centimetres in a model frame or a direction. Every function is pure and inline.
///
/// @code
///   using namespace prkos::math;
///   Vec3 shoulder{0, 140, 15.5}, elbow = shoulder + Vec3{0, -27.7, 0};
///   double reach = length(elbow - shoulder);          // 27.7
///   Vec3 forward = normalized(cross({0, 1, 0}, {0, 0, 1}));
/// @endcode
#pragma once
#include <cmath>
#include <cstddef>

namespace prkos::math {

/// @brief A point or direction in a plane.
struct Vec2 {
    double x = 0;
    double y = 0;
    constexpr double& operator[](std::size_t i) {
        return i == 0 ? x : y;
    }
    constexpr double operator[](std::size_t i) const {
        return i == 0 ? x : y;
    }
    bool operator==(const Vec2&) const = default;
};

/// @brief A point or direction in space.
struct Vec3 {
    double x = 0;
    double y = 0;
    double z = 0;
    constexpr double& operator[](std::size_t i) {
        return i == 0 ? x : i == 1 ? y : z;
    }
    constexpr double operator[](std::size_t i) const {
        return i == 0 ? x : i == 1 ? y : z;
    }
    bool operator==(const Vec3&) const = default;
};

constexpr Vec2 operator+(Vec2 a, Vec2 b) {
    return {a.x + b.x, a.y + b.y};
}
constexpr Vec2 operator-(Vec2 a, Vec2 b) {
    return {a.x - b.x, a.y - b.y};
}
constexpr Vec2 operator*(Vec2 a, double s) {
    return {a.x * s, a.y * s};
}
constexpr double dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y;
}
/// @return The z component of the 3D cross product: positive when b lies anticlockwise of a (y up).
constexpr double cross(Vec2 a, Vec2 b) {
    return a.x * b.y - a.y * b.x;
}
inline double length(Vec2 a) {
    return std::hypot(a.x, a.y);
}

constexpr Vec3 operator+(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
constexpr Vec3 operator-(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
constexpr Vec3 operator-(Vec3 a) {
    return {-a.x, -a.y, -a.z};
}
constexpr Vec3 operator*(Vec3 a, double s) {
    return {a.x * s, a.y * s, a.z * s};
}
/// @return a + b * s, the form joint chains and integrators use.
constexpr Vec3 madd(Vec3 a, Vec3 b, double s) {
    return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s};
}
constexpr double dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(Vec3 a) {
    return std::hypot(a.x, a.y, a.z);
}
/// @return a scaled to unit length; a itself when its length is zero.
inline Vec3 normalized(Vec3 a) {
    const double l = std::hypot(a.x, a.y, a.z);
    const double k = l != 0 ? l : 1;
    return {a.x / k, a.y / k, a.z / k};
}
constexpr Vec3 lerp(Vec3 a, Vec3 b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

} // namespace prkos::math
