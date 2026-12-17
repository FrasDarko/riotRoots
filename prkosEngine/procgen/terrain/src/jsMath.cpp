#include "prkos/procgen/terrain/jsMath.hpp"

#include "fdlibm.hpp"
#include "libmPow.hpp"

#include <limits>

// The reference engine (SpiderMonkey 140, run as gjs) computes these functions with its own copy
// of fdlibm, not with the C library, which differs from it in the last bit in a few percent of the
// calls. The same code is in fdlibm.cpp, so the results are the reference's on every platform.
//
// `Math.pow` is the exception: the engine has rules of its own for the simple cases (js::ecmaPow
// and js::powi in js/src/jsmath.cpp, reproduced below) and calls the C library for the rest. See
// libmPow.hpp for what that means and how it is reproduced.
namespace prkos::terrain::jsm {
namespace {
/// `mozilla::NumberEqualsInt32`: true when `d` is an integer that fits 32 bits (-0 counts as 0).
bool numberEqualsInt32(double d, std::int32_t& integer) {
    if (!(d >= -2147483648.0 && d <= 2147483647.0)) { // false for NaN as well
        return false;
    }
    integer = static_cast<std::int32_t>(d);
    return static_cast<double>(integer) == d;
}
/// `mozilla::NumberEqualsInt64`. The largest double below 2^63 is 2^63 - 1024.
bool numberEqualsInt64(double d, std::int64_t& integer) {
    if (!(d >= -9223372036854775808.0 && d <= 9223372036854774784.0)) {
        return false;
    }
    integer = static_cast<std::int64_t>(d);
    return static_cast<double>(integer) == d;
}
/// `mozilla::CheckedInt64` multiplication: false, leaving `product` alone, when a * b overflows.
bool multiplyChecked(std::int64_t a, std::int64_t b, std::int64_t& product) {
    constexpr std::int64_t max = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t min = std::numeric_limits<std::int64_t>::min();
    if (a != 0 && b != 0) {
        const bool fits =
            a > 0 ? (b > 0 ? a <= max / b : b >= min / a) : (b > 0 ? a >= min / b : b >= max / a);
        if (!fits) {
            return false;
        }
    }
    product = a * b;
    return true;
}
/// `js::powi`: a power with an integer exponent.
double powi(double x, std::int32_t y) {
    // Small exponents are plain multiplications (the engine's compiler emits the same), and an
    // integer base is raised exactly in 64-bit integers for as long as the result fits.
    if (y >= 0) {
        auto n = static_cast<std::uint32_t>(y);
        if (n == 0) {
            return 1;
        }
        if (n == 1) {
            return x;
        }
        if (n == 2) {
            return x * x;
        }
        if (n == 3) {
            return x * x * x;
        }
        if (n == 4) {
            const double z = x * x;
            return z * z;
        }
        std::int64_t i = 0;
        if (numberEqualsInt64(x, i)) {
            if (i == 0) {
                return (n & 1) ? x : 0; // -0 ** odd is -0
            }
            std::int64_t runningSquare = i, result = 1;
            while (true) {
                if ((n & 1) != 0 && !multiplyChecked(result, runningSquare, result)) {
                    break;
                }
                n >>= 1;
                if (n == 0) {
                    return static_cast<double>(result);
                }
                if (!multiplyChecked(runningSquare, runningSquare, runningSquare)) {
                    break;
                }
            }
        }
    }
    return libm::pow(x, static_cast<double>(y));
}
} // namespace

double sin(double x) {
    return fdlibm::sin(x);
}
double cos(double x) {
    return fdlibm::cos(x);
}
double tan(double x) {
    return fdlibm::tan(x);
}
double atan(double x) {
    return fdlibm::atan(x);
}
double atan2(double y, double x) {
    return fdlibm::atan2(y, x);
}
double exp(double x) {
    return fdlibm::exp(x);
}
double log2(double x) {
    return fdlibm::log2(x);
}
// `js::ecmaPow`.
double pow(double base, double exponent) {
    std::int32_t integerExponent = 0;
    if (numberEqualsInt32(exponent, integerExponent)) { // includes +-0: anything ** 0 is 1
        return powi(base, integerExponent);
    }
    // ECMAScript differs from C here: (+-1) ** (+-Infinity or NaN) is NaN.
    if (!std::isfinite(exponent) && (base == 1.0 || base == -1.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // Square roots. pow(x, 0.5) is not sqrt(x) for -0 and -Infinity, so those go the long way.
    if (std::isfinite(base) && base != 0.0) {
        if (exponent == 0.5) {
            return std::sqrt(base);
        }
        if (exponent == -0.5) {
            return 1.0 / std::sqrt(base);
        }
    }
    return libm::pow(base, exponent);
}
double hypot(double x, double y) {
    return fdlibm::hypot(x, y);
}
} // namespace prkos::terrain::jsm
