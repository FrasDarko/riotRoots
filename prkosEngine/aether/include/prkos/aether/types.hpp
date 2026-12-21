/// @file
/// @brief Small value types every part of Aether shares: linear colours, rectangles of the plane and grids.
/// @details Positions are metres in the gameplay plane, x to the right and y downwards, as everywhere in the
/// engine (`prkos::WorldPoint`). Colours are linear light, never sRGB; `Rgba` is premultiplied by its alpha.
/// A `Grid<T>` is a row-major image whose row 0 is the top row of its rectangle, which is also the row SDL's
/// GPU textures start with, so no axis is flipped between the CPU and the GPU.
///
/// @code
///   using namespace prkos::aether;
///   PlaneRect view{-8, -5, 8, 5};                       // 16 x 10 m around the camera
///   PlaneRect simulated = view.expanded(2);             // with a margin for sources just outside
///   Grid<float> density({480, 270});                    // zero everywhere
///   density.at(10, 4) = 0.5f;
///   Rgb flame = Rgb{1, .45f, .1f} * 6;                  // HDR: brighter than white is fine
/// @endcode
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace prkos::aether {
/// @brief A linear-light colour. Components may exceed 1 (HDR) and are never negative in valid data.
struct Rgb {
    float r = 0, g = 0, b = 0;
    constexpr Rgb operator+(Rgb o) const {
        return {r + o.r, g + o.g, b + o.b};
    }
    constexpr Rgb operator*(Rgb o) const {
        return {r * o.r, g * o.g, b * o.b};
    }
    constexpr Rgb operator*(float s) const {
        return {r * s, g * s, b * s};
    }
    constexpr Rgb& operator+=(Rgb o) {
        r += o.r;
        g += o.g;
        b += o.b;
        return *this;
    }
    /// @return The largest component: what decides whether a colour is visible at all.
    constexpr float peak() const {
        return r > g ? (r > b ? r : b) : (g > b ? g : b);
    }
    bool operator==(const Rgb&) const = default;
};

/// @brief A linear-light colour premultiplied by its coverage `a` (0 to 1).
/// @details Premultiplied so that additive light (a = 0, colour above 0) and covering paint mix in one
/// operation: `result = source + (1 - source.a) * destination`.
struct Rgba {
    float r = 0, g = 0, b = 0, a = 0;
    constexpr Rgb rgb() const {
        return {r, g, b};
    }
    bool operator==(const Rgba&) const = default;
};

/// @brief Put premultiplied `top` over `bottom`.
constexpr Rgba over(Rgba top, Rgba bottom) {
    const float k = 1 - top.a;
    return {top.r + k * bottom.r, top.g + k * bottom.g, top.b + k * bottom.b, top.a + k * bottom.a};
}

/// @brief An axis-aligned rectangle of the gameplay plane, metres. `left < right`, `top < bottom` when valid.
struct PlaneRect {
    double left = 0, top = 0, right = 0, bottom = 0;
    constexpr double width() const {
        return right - left;
    }
    constexpr double height() const {
        return bottom - top;
    }
    constexpr bool empty() const {
        return !(right > left && bottom > top);
    }
    constexpr bool contains(double x, double y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
    /// @return The rectangle grown by `margin` metres on every side.
    constexpr PlaneRect expanded(double margin) const {
        return {left - margin, top - margin, right + margin, bottom + margin};
    }
    /// @return Whether the two rectangles share any area.
    constexpr bool meets(const PlaneRect& o) const {
        return left < o.right && o.left < right && top < o.bottom && o.top < bottom;
    }
    bool operator==(const PlaneRect&) const = default;
};

/// @brief The size of a grid or a texture in cells.
struct GridSize {
    int width = 0, height = 0;
    constexpr std::size_t cells() const {
        return width > 0 && height > 0 ? std::size_t(width) * std::size_t(height) : 0;
    }
    bool operator==(const GridSize&) const = default;
};

/// @brief A row-major image of plain values on the CPU: fields of the medium, masks, the light, the output.
/// @details Owns its cells. Out-of-range reads are the caller's bug (asserted by `at`); use `clampedAt` at
/// borders where the edge value is the right answer.
template <class T> struct Grid {
    GridSize size;
    std::vector<T> cells;

    Grid() = default;
    explicit Grid(GridSize s, T fill = T{}) : size(s), cells(s.cells(), fill) {}

    T& at(int x, int y) {
        return cells[std::size_t(y) * std::size_t(size.width) + std::size_t(x)];
    }
    const T& at(int x, int y) const {
        return cells[std::size_t(y) * std::size_t(size.width) + std::size_t(x)];
    }
    /// @return The cell nearest to (x, y) inside the grid. @pre The grid is not empty.
    const T& clampedAt(int x, int y) const {
        x = x < 0 ? 0 : (x >= size.width ? size.width - 1 : x);
        y = y < 0 ? 0 : (y >= size.height ? size.height - 1 : y);
        return at(x, y);
    }
    bool inside(int x, int y) const {
        return x >= 0 && y >= 0 && x < size.width && y < size.height;
    }
    void fill(T value) {
        for (T& cell : cells) {
            cell = value;
        }
    }
    /// @brief Resize and clear. Keeps the allocation when it is large enough.
    void reset(GridSize s, T value = T{}) {
        size = s;
        cells.assign(s.cells(), value);
    }
};

/// @return `value` limited to [low, high]; NaN becomes `low`, so a broken input cannot spread.
constexpr double clampFinite(double value, double low, double high) {
    return value >= low ? (value <= high ? value : high) : low;
}
/// @overload
constexpr float clampFinite(float value, float low, float high) {
    return value >= low ? (value <= high ? value : high) : low;
}
} // namespace prkos::aether
