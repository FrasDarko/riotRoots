/// @file
/// @brief An editable easing curve: a cubic Bézier in the unit square, usable as a function of time and
/// as its inverse.
/// @details The same kind of curve as a CSS easing: B(s) = (time fraction, value fraction), from (0, 0)
/// to (1, 1) when rising and from (0, 1) to (1, 0) when falling, shaped by two handles kept in the
/// square. Both coordinates are then monotonic in s, so the curve is a function of time with an inverse.
/// Speed-up, braking and jump curves are pairs of these; an editor drags the handles.
///
/// @code
///   prkos::math::UnitCurve rise({0.42, 0, 0.58, 1}, /*falling=*/false);   // slow, fast, slow
///   double speed = topSpeed * rise.at(elapsed / riseTime);
///   double sinceStart = riseTime * rise.inverse(speed / topSpeed);         // where a speed lies on it
/// @endcode
#pragma once
#include <array>

namespace prkos::math {

/// @brief The two inner control points of a unit Bézier: [x1, y1, x2, y2], each within 0..1.
using UnitCurveHandles = std::array<double, 4>;

/// @brief A sampled unit Bézier. Cheap to copy (two tables of 257 doubles); build it when the handles
/// change, not per frame.
class UnitCurve {
public:
    /// The number of table intervals; the prototype's and the tests' resolution.
    static constexpr int intervals = 256;

    UnitCurve() : UnitCurve({1.0 / 3, 1.0 / 3, 2.0 / 3, 2.0 / 3}, false) {}
    /// @param handles Inner control points; values outside 0..1 give a curve that is not a function.
    /// @param falling From (0, 1) to (1, 0) instead of from (0, 0) to (1, 1).
    UnitCurve(const UnitCurveHandles& handles, bool falling);

    /// @return The value fraction at time fraction `u`; the end values outside 0..1.
    double at(double u) const;
    /// @return The time fraction at which the curve passes value fraction `y`.
    double inverse(double y) const;
    bool falling() const {
        return falling_;
    }
    const UnitCurveHandles& handles() const {
        return handles_;
    }

private:
    UnitCurveHandles handles_;
    bool falling_;
    std::array<double, intervals + 1> xs_;
    std::array<double, intervals + 1> ys_;
};

} // namespace prkos::math
