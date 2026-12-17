/// @file
/// @brief `pow` exactly as the reference JavaScript engine computes it on the reference machine.
/// @details Private to the terrain module: the generator calls `jsm::pow` (jsMath.hpp), which
/// applies the JavaScript rules and comes here for everything that is not a trivial case.
///
/// Unlike the other elementary functions (fdlibm.hpp), SpiderMonkey does not carry its own `pow`:
/// `Math.pow` ends in the `pow` of the C library, so its last bit depends on the machine. The golden
/// files of the generator were recorded with gjs on x86-64 Linux, where that is the `pow` of the GNU
/// C library (2.28 and later) in its build for processors with fused multiply-add. This file
/// reproduces that function bit for bit, on every platform and without the C library, so that
/// the port follows the recorded reference and gives the same terrain everywhere.
///
/// @code
///   double v = prkos::terrain::libm::pow(0.3, 2.7);   // 0.03874..., the bits of Math.pow(0.3, 2.7)
/// @endcode
///
/// Derived from ARM Optimized Routines (MIT licence), the origin of the GNU C library's `pow`. See
/// libmPow.cpp for the notice and `assets/licenses/arm-optimized-routines.txt`.
#pragma once

namespace prkos::terrain::libm {
/// @brief `x` to the power `y` with the C rules for special values (for example `pow(1, NaN)` is 1).
double pow(double x, double y);
} // namespace prkos::terrain::libm
