/// @file
/// @brief Layer 0 of the terrain generator: math and geometry shared by every other layer.
/// @details Port of `src/core.js` of the reference (`Rock.core`). Everything here is pure and
/// deterministic. The random number generator and the hash use 32-bit integer arithmetic and are
/// bit-exact with the reference: the same seed gives the same terrain on every platform.
///
/// Conventions (see also DETERMINISM.md in this module):
/// - world units, x to the right, **y downwards**;
/// - a Ring is a closed polygon stored flat, `[x0, y0, x1, y1, ...]`, last point not repeated,
///   oriented with the solid to the right of the walking direction (positive ringArea = outer ring);
/// - a set of rings is filled with the even-odd rule, so a ring inside a ring is a hole.
///
/// @code
///   using namespace prkos::terrain;
///   core::Mulberry32 random(37);                   // one independent stream per seed
///   double jitter = core::lerp(-2.0, 2.0, random());   // random() is uniform in [0, 1)
///
///   core::MonotoneSampler height({{0, 400}, {600, 250}, {1800, 430}});
///   double y = height(900);                        // smooth, never overshoots the control points
///
///   Ring square{0, 0, 10, 0, 10, 10, 0, 10};
///   bool inside = core::pointInRings({square}, 5, 5);    // true
/// @endcode
#pragma once
#include "prkos/procgen/terrain/jsMath.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace prkos::terrain {
/// @brief Closed polygon as flat coordinates `[x0, y0, x1, y1, ...]`.
using Ring = std::vector<double>;
using Rings = std::vector<Ring>;
/// @brief A point with named coordinates (`{ x, y }` in the reference).
struct Point {
    double x{}, y{};
};

namespace core {
// ---------------------------------------------------------------- scalar helpers
inline double clamp(double v, double a, double b) {
    return v < a ? a : v > b ? b : v;
}
inline double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
inline double smoothstep(double a, double b, double x) {
    double t = (x - a) / (b - a);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

// ---------------------------------------------------------------- random numbers and hashing
/// @brief mulberry32: small fast generator with a 32-bit state, giving numbers in [0, 1).
/// @details The reference returns a closure; pass this object by reference wherever the JavaScript
/// passes the function, so both sides draw from the same stream in the same order.
class Mulberry32 {
public:
    /// @param seed Any number; converted with `| 0` like the reference does on the first call.
    explicit Mulberry32(jsm::Int32 seed = 0) : a(static_cast<std::uint32_t>(seed.value)) {}
    /// @return The next number of the stream: an unsigned 32-bit value divided by 2^32.
    double operator()() {
        a += 0x6D2B79F5u;
        std::uint32_t t = (a ^ (a >> 15)) * (1u | a);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t a;
};
/// @brief Integer hash of a 2D lattice point and a seed. Each argument is converted with `| 0`.
std::uint32_t ihash(jsm::Int32 x, jsm::Int32 y, jsm::Int32 s);
/// @brief Gradient (Perlin) noise, range about [-1, 1].
double perlin(double x, double y, jsm::Int32 s);

// ---------------------------------------------------------------- curves
/// @brief Monotone cubic interpolation (Fritsch-Carlson) through points sorted by x: no overshoot.
/// @details Calling it returns y(x), clamped to the end values outside [x0, xn].
class MonotoneSampler {
public:
    /// @pre `points` is not empty and sorted by x.
    explicit MonotoneSampler(const std::vector<Point>& points);
    double operator()(double x) const;

private:
    std::vector<double> xs, ys, m;
};

// ---------------------------------------------------------------- grids and 1D arrays
/// @brief Chamfer distance transform (1 / sqrt 2): for mask != 0, the distance to the nearest 0.
/// @param unit Distance between two neighbouring cells. Results are stored as 32-bit floats.
std::vector<float> chamferDT(const std::vector<std::uint8_t>& mask, int w, int h, double unit);
/// @brief In-place 1D box blur of radius r with clamped ends. The source is read as 32-bit floats.
void blur1D(std::vector<float>& a, int r);
/// @copydoc blur1D(std::vector<float>&, int)
void blur1D(std::vector<double>& a, int r);

// ---------------------------------------------------------------- polygons
/// @brief Round to two decimals the way the reference does: `Math.round(v * 100) / 100`.
inline double r2(double v) {
    return jsm::round(v * 100) / 100;
}
/// @return Signed area; with y down, positive means clockwise on screen (an outer ring).
double ringArea(const Ring& r);
/// @return `[x0, y0, x1, y1]`: the bounding box.
std::array<double, 4> ringBBox(const Ring& r);
Ring reverseRing(const Ring& r);
/// @brief Even-odd point-in-rings test (crossing number).
bool pointInRings(const Rings& rings, double x, double y);
/// @brief Ramer-Douglas-Peucker for a closed ring. Kept points are rounded with r2.
Ring simplifyRing(const Ring& p, double eps);
/// @brief A rotated ellipse as a ring with n vertices.
Ring ellipseRing(double cx, double cy, double rx, double ry, double rot, int n);
/// @brief An ellipse swept along the vector (sx, sy): the Minkowski sum of the ellipse and the segment.
/// @details Same orientation as ellipseRing; n should be even. The half of the outline whose normal
/// points along the sweep is moved by the sweep; the two points where the normal is perpendicular
/// to it are doubled (they become the straight sides). `wob(t)`, when given, is an offset added to
/// both radii at the parameter t (a wobbly outline).
Ring sweptEllipseRing(double cx, double cy, double rx, double ry, double rot, double sx, double sy, int n,
                      const std::function<double(double)>& wob = {});
} // namespace core
} // namespace prkos::terrain
