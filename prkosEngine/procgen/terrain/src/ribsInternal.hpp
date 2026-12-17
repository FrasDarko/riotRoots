// Helpers shared by the source files of the ribs layer (ribs.cpp, ribsFrames.cpp): the JavaScript
// semantics that the option objects of Rock.ribs rely on. See DETERMINISM.md, rule 9.
#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace prkos::terrain::ribs::detail {
inline constexpr double INF = std::numeric_limits<double>::infinity();
inline constexpr double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();

/// JavaScript truthiness of a number: false for 0 and NaN.
inline bool truthy(double v) {
    return v != 0 && !std::isnan(v);
}
/// Truthiness of an optional number: false also for `undefined`.
inline bool truthy(const std::optional<double>& v) {
    return v && truthy(*v);
}
/// `a || b` for numbers.
inline double orElse(double v, double fallback) {
    return truthy(v) ? v : fallback;
}
/// `o.a || b` for an optional number. (`o.a != null ? o.a : b` is `value_or`.)
inline double orElse(const std::optional<double>& v, double fallback) {
    return truthy(v) ? *v : fallback;
}
/// `Math.min(a, b)`: NaN when either is NaN (`std::min` would return one of the two), -0 below +0.
inline double jsMin(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) {
        return NOT_A_NUMBER;
    }
    if (a == 0 && b == 0) {
        return std::signbit(a) ? a : b;
    }
    return a < b ? a : b;
}
/// `Math.max(a, b)`: NaN when either is NaN, +0 above -0.
inline double jsMax(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) {
        return NOT_A_NUMBER;
    }
    if (a == 0 && b == 0) {
        return std::signbit(a) ? b : a;
    }
    return a > b ? a : b;
}
/// `h % 1024 / 1023` of a hash: a number in [0, 1] with 1024 levels.
inline double unit1024(std::uint32_t h) {
    return (h % 1024) / 1023.0;
}
} // namespace prkos::terrain::ribs::detail
