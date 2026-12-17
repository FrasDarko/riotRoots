// Private to the layout port (src/layout*.cpp): what the generator (layoutGenerate.cpp,
// layoutErosion.cpp) shares with the point classification (layout.cpp).
#pragma once
#include "prkos/procgen/terrain/layout.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::terrain::layout::detail {
// pixel types of the classification (classifyAt)
enum Pixel : int { AIR = 0, ROCK = 1, WALL = 2, BACK = 3, BLOCK = 4, DEEP = 5, CEIL = 6 };

// an undercut (the upper half of an ellipse at the foot of a cliff) only cuts above its floor and never
// in front of the foot of its cliff (e.foot: distance from the face to the lower end of the steep part;
// UNDER_SIDE: margin) - that is the open space below the drop. It stays below the cap (depth = below the
// top of the owning surface `si`), except for the steep part of its own surface between the face and the
// foot, which it removes whole (see underClipped)
inline constexpr double UNDER_SIDE = 2;

/// @brief A `Float32Array` of the reference on top of a `std::vector<float>`.
/// @details Reading an element gives a double and `set` rounds to float, exactly as JavaScript does.
/// Going through this view keeps C++ from combining two elements in float precision
/// (`a[i] - b[i]`, `a[i] - 8`), which would differ from the reference in the last bits.
/// The view does not own the data: it is invalid once the vector is resized.
class F32 {
public:
    F32() = default;
    explicit F32(std::vector<float>& values) : data(values.data()) {}
    double operator[](std::ptrdiff_t i) const {
        return static_cast<double>(data[i]);
    }
    void set(std::ptrdiff_t i, double value) const {
        data[i] = static_cast<float>(value);
    }

private:
    float* data{};
};
/// @brief Read-only F32.
class CF32 {
public:
    CF32() = default;
    explicit CF32(const std::vector<float>& values) : data(values.data()) {}
    double operator[](std::ptrdiff_t i) const {
        return static_cast<double>(data[i]);
    }

private:
    const float* data{};
};

/// @brief `x | 0` for the indices of the reference, without the cost of the general conversion.
inline std::int32_t toInt(double x) {
    return (x > -2147483648.0 && x < 2147483648.0) ? static_cast<std::int32_t>(x) : jsm::toInt32(x);
}

/// @brief Working state of the point queries.
/// @details The reference keeps these in module-level variables (STK_*, R_FLOOR, T_PLATE, E_LX / E_LY,
/// C_*). Here every query owns one, so queries are reentrant and safe from several threads.
struct Probe {
    // surface stack in column x (stackAt): surfaces covering x, sorted top to bottom
    static constexpr int stackMax = 32;
    std::int32_t stkS[stackMax]; ///< STK_S: index of the surface
    std::int32_t stkP[stackMax]; ///< STK_P: index of its slab in this column (in Layout::plates)
    double stkT[stackMax];       ///< STK_T: top of the surface
    double stkC[stackMax];       ///< STK_C: ceiling of the gallery above it, NaN = none
    int stkN = 0;                ///< STK_N
    int rFloor = -1;             ///< R_FLOOR: stack index of the gallery floor (resolveY returned -2)
    // local normalised coordinates of the last ellFront call
    double eLx = 0, eLy = 0;
    // result of classifyAt
    int cT = AIR;      ///< C_T: pixel type
    int cId = -1;      ///< C_ID: block, surface (gallery), cavity or slab the point belongs to
    bool cGal = false; ///< C_GAL: the point lies in a gallery
    double cDepth = 0; ///< C_DEPTH: depth below the top of the owning surface
    double cBed = 0;   ///< C_BED: depth below the bedding datum
};

// ---------------------------------------------------------------- ellipses (cavities)
Void makeVoid(VoidKind kind, double cx, double cy, double rx, double ry, double rot, double noiseAmp,
              core::Mulberry32& rnd);
/// @return < 1 inside. Stores the local coordinates in the probe for ellBack.
double ellFront(Probe& q, const Void& e, double x, double y);
/// @brief The back opening; uses the local coordinates of the last ellFront call.
double ellBack(const Probe& q, const Void& e);
Point ellPoint(const Void& e, double th);
/// @brief Offset of the tunnel's back opening (in units of the mean radius, world direction).
void setBackOffset(Void& e, double ux, double uy);
bool underClipped(const Void& e, double x, double y, double depth, int si);
bool inCove(const Void& e, double x, double y);

// ---------------------------------------------------------------- top face and surface stack
/// @param tPlate Receives the index of the slab at x within the surface (T_PLATE).
double topSurf(const Surface& S, double x, int& tPlate);
int stackAt(Probe& q, const Layout& L, double x);
/// @return -1 = air, -2 = gallery (q.rFloor = stack index of the floor), >= 0 = stack index of the
/// surface owning the mass.
int resolveY(Probe& q, double y);

// ---------------------------------------------------------------- erosion and classification
// The erosion data is an argument (nullptr = none) instead of being read from L.erode: the generator
// classifies before L.erode exists, while it is being built, and (closedPockets) as if there were none.
/// @brief Worn back? (x, y) = a FRONT point at `depth` below its surface, `bdepth` below its datum.
bool eroded(const Layout& L, const Erode* E, double x, double y, double depth, double bdepth);
void classifyAt(Probe& q, const Layout& L, const Erode* E, double x, double y, bool needStack);
Region regionCode(const Probe& q, const Layout& L);
Region regionAt(Probe& q, const Layout& L, const Erode* E, double x, double y);
void regionColumn(Probe& q, const Layout& L, const Erode* E, double x, std::span<const double> ys,
                  std::span<Region> out, std::span<double> depths, std::span<double> bdepths);

// ---------------------------------------------------------------- generate, step 11 (layoutErosion.cpp)
/// @brief Differential erosion: fills L.erode. Called last by generate, with the spatial indices built.
/// @param underCount The undercuts are the first `underCount` elements of L.voids.
void differentialErosion(Layout& L, std::size_t underCount);
} // namespace prkos::terrain::layout::detail
