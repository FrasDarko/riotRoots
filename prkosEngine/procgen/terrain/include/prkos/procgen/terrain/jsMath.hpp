/// @file
/// @brief JavaScript number semantics, reproduced exactly.
/// @details The terrain generator was first written in JavaScript, and its fixtures pin the results
/// of JavaScript arithmetic, so that the same seed makes the same decisions on every platform. Three
/// things differ between JavaScript and plain C++ arithmetic and are wrapped here: rounding
/// (`Math.round` rounds halves towards +infinity), 32-bit integer conversion (`x | 0`, `x >>> 0`,
/// `Math.imul`), and the transcendental functions, which go through one place so that every platform
/// can share one implementation (see DETERMINISM.md in this module).
///
/// @code
///   using namespace prkos::terrain;
///   double cents = jsm::round(-2.5);              // -2, where std::round gives -3
///   std::uint32_t h = jsm::toUint32(seed * 2654435761.0) ^ 0x51a7eu;   // (seed * K ^ C) >>> 0
///   std::int32_t  m = jsm::imul(a, b);            // Math.imul(a, b)
///   double s = jsm::sin(angle);                   // Math.sin(angle)
/// @endcode
#pragma once
#include <cmath>
#include <cstdint>

namespace prkos::terrain::jsm {
inline constexpr double PI = 3.141592653589793;     ///< Math.PI
inline constexpr double SQRT2 = 1.4142135623730951; ///< Math.SQRT2

/// @brief `Math.round`: the nearest integer, halves towards +infinity. Keeps the sign of zero.
inline double round(double x) {
    if (!std::isfinite(x)) {
        return x;
    }
    const double lower = std::floor(x);
    const double result = (x - lower >= 0.5) ? lower + 1.0 : lower;
    return (result == 0.0 && std::signbit(x)) ? -0.0 : result;
}
/// @brief `x | 0` (ECMAScript ToInt32): truncate, then wrap modulo 2^32 into the signed range.
inline std::int32_t toInt32(double x) {
    if (!std::isfinite(x)) {
        return 0;
    }
    double wrapped = std::fmod(std::trunc(x), 4294967296.0);
    if (wrapped < 0) {
        wrapped += 4294967296.0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapped));
}
/// @brief `x >>> 0` (ECMAScript ToUint32).
inline std::uint32_t toUint32(double x) {
    return static_cast<std::uint32_t>(toInt32(x));
}
/// @brief `Math.imul(a, b)`: the low 32 bits of the product, as a signed integer.
inline std::int32_t imul(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}
/// @brief A function argument that the reference converts with `| 0`.
/// @details Functions such as `ihash(x, y, s)` accept any number and truncate it to 32 bits. Taking
/// this type makes the port do the same whether it is handed an integer or a double expression
/// (`seed * 7919 + 13` may exceed 32 bits; JavaScript wraps it, a plain cast would be undefined).
/// Other integer widths are ambiguous on purpose: decide at the call site which value is meant.
struct Int32 {
    std::int32_t value;
    // Implicit on purpose: call sites read like the reference, `ihash(x, y, seed)`.
    // NOLINTBEGIN(google-explicit-constructor)
    constexpr Int32(std::int32_t v) : value(v) {}
    constexpr Int32(std::uint32_t v) : value(static_cast<std::int32_t>(v)) {}
    Int32(double v) : value(toInt32(v)) {}
    // NOLINTEND(google-explicit-constructor)
};
/// @brief `Math.sign`.
inline double sign(double x) {
    return x > 0 ? 1.0 : x < 0 ? -1.0 : x;
}

/// @name Transcendental functions
/// `Math.sin` and friends. Every call in the generator goes through these, never through `std::`.
/// They return the same 64 bits as the reference engine on every platform: they do not call the C
/// library but the engine's own algorithms (fdlibm; for `pow` the engine's rules for integer and
/// half exponents, then the `pow` of the reference machine's C library, reproduced in software).
/// `hypot` is the two-argument form. terrain_math_tests holds them to recorded reference results.
/// @{
double sin(double x);
double cos(double x);
double tan(double x);
double atan(double x);
double atan2(double y, double x);
double exp(double x);
double log2(double x);
double pow(double base, double exponent);
double hypot(double x, double y);
/// @}
} // namespace prkos::terrain::jsm
