/// @file
/// @brief Affine transforms of 3D space: a linear part and a translation, composed and inverted.
/// @details What places a model's parts: a rotation, a scale and a shift in one value. Columns `x`, `y`
/// and `z` are where the three axes go; `t` is where the origin goes. `a * b` applies `b` first.
///
/// @code
///   using namespace prkos::math;
///   Affine hand = Affine::translation({10, 4, 0}) * Affine::rotation(rotZ(0.5));
///   Vec3 tip = hand.point({0, -8, 0});              // a point of the hand's frame, in the world
///   Affine back = inverse(hand);                    // the world, in the hand's frame
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"

namespace prkos::math {

/// @brief `p -> x * p.x + y * p.y + z * p.z + t`.
struct Affine {
    Vec3 x{1, 0, 0};
    Vec3 y{0, 1, 0};
    Vec3 z{0, 0, 1};
    Vec3 t{};

    /// @brief Where a point goes.
    constexpr Vec3 point(Vec3 p) const {
        return x * p.x + y * p.y + z * p.z + t;
    }
    /// @brief Where a direction goes (no translation).
    constexpr Vec3 direction(Vec3 d) const {
        return x * d.x + y * d.y + z * d.z;
    }
    static constexpr Affine translation(Vec3 by) {
        return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, by};
    }
    static constexpr Affine scaling(Vec3 by) {
        return {{by.x, 0, 0}, {0, by.y, 0}, {0, 0, by.z}, {}};
    }
    static constexpr Affine rotation(Quat q) {
        return {rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1}), {}};
    }
    bool operator==(const Affine&) const = default;
};

constexpr Affine operator*(const Affine& a, const Affine& b) {
    return {a.direction(b.x), a.direction(b.y), a.direction(b.z), a.point(b.t)};
}

/// @brief The determinant of the linear part: the factor volumes grow by, negative for a mirror.
constexpr double determinant(const Affine& a) {
    return dot(a.x, cross(a.y, a.z));
}

/// @brief The transform that undoes `a`. @pre `determinant(a)` is not zero.
constexpr Affine inverse(const Affine& a) {
    const double d = 1 / determinant(a);
    // Rows of the inverse linear part are the cross products of the columns.
    const Vec3 r0 = cross(a.y, a.z) * d;
    const Vec3 r1 = cross(a.z, a.x) * d;
    const Vec3 r2 = cross(a.x, a.y) * d;
    const Affine linear{{r0.x, r1.x, r2.x}, {r0.y, r1.y, r2.y}, {r0.z, r1.z, r2.z}, {}};
    return {linear.x, linear.y, linear.z, -linear.direction(a.t)};
}

} // namespace prkos::math
