/// @file
/// @brief The elementary functions of fdlibm, as the reference JavaScript engine computes them.
/// @details Private to the terrain module: the generator calls these through `jsm::` (jsMath.hpp),
/// never directly. fdlibm is the "Freely Distributable LIBM" of Sun Microsystems. SpiderMonkey, the
/// engine that runs the reference generator, ships its own copy and computes `Math.sin`, `Math.cos`,
/// `Math.tan`, `Math.atan`, `Math.atan2`, `Math.exp`, `Math.log2` and two-argument `Math.hypot`
/// with it instead of the C library. The functions here are that same code, so they return the same
/// 64 bits as the reference on every platform and with every compiler.
///
/// They use only additions, multiplications, divisions and square roots of doubles, which IEEE 754
/// defines exactly, in a fixed order. That order is the whole point: do not rearrange an
/// expression, and keep the module compiled with floating-point contraction off.
///
/// @code
///   double s = prkos::terrain::fdlibm::sin(1e22);   // -0.8522008497671888, as Math.sin(1e22)
/// @endcode
///
/// Derived from FreeBSD msun as imported into Mozilla's `modules/fdlibm`. See fdlibm.cpp for the
/// copyright notice and `assets/licenses/fdlibm.txt` for the origin of each function.
#pragma once

namespace prkos::terrain::fdlibm {
double sin(double x);             ///< `Math.sin`
double cos(double x);             ///< `Math.cos`
double tan(double x);             ///< `Math.tan`
double atan(double x);            ///< `Math.atan`
double atan2(double y, double x); ///< `Math.atan2`
double exp(double x);             ///< `Math.exp`
double log2(double x);            ///< `Math.log2`
double hypot(double x, double y); ///< `Math.hypot` with two arguments
} // namespace prkos::terrain::fdlibm
