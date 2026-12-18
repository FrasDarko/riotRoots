/// @file
/// @brief How the Course page looks at its course, head-less: the camera over the course (pan, zoom at the
/// cursor, follow), the triangles a polygon is filled with, and a predicted path cut to the length drawn.
/// @details The prototype's playground view: `cam` is the course's point at the view's top left (game
/// units) and `zoom` the pixels per unit (0.4 .. 20); `toWorld`, `zoomAt` and the follow are its formulas.
/// Everything the page draws - the course, the models, the overlay - goes through this one transform, so
/// they cannot drift apart.
///
/// @code
///   puppetworks::PlayCamera camera;                       // as the prototype opens: 3 px per unit
///   const Vec2 world = camera.toWorld({sx, sy});          // a mouse position in the view, pixels
///   camera.zoomAt(std::exp(-wheel * 0.0015), {sx, sy});   // the point under the cursor stays there
///   camera.follow({x, y}, {viewWidth, viewHeight}, seconds);
///   const auto triangles = puppetworks::triangulate(polygon);
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace puppetworks {

/// @brief The view's place over the course.
struct PlayCamera {
    double x = 0;         ///< The course's x at the view's left edge, units.
    double y = 560 - 220; ///< The course's y at its top edge, units (the prototype: the floor less 220).
    double zoom = 3;      ///< Pixels per unit.
    bool following = true;

    /// @brief The course's point under a view position (pixels from its top left).
    prkos::math::Vec2 toWorld(prkos::math::Vec2 screen) const {
        return {x + screen.x / zoom, y + screen.y / zoom};
    }
    /// @brief The view position (pixels) of a course point.
    prkos::math::Vec2 toScreen(prkos::math::Vec2 world) const {
        return {(world.x - x) * zoom, (world.y - y) * zoom};
    }
    /// @brief Zoom by `factor` (the zoom stays within 0.4 .. 20) keeping the point under `screen` where it
    /// is.
    void zoomAt(double factor, prkos::math::Vec2 screen);
    /// @brief Start a pan drag at a view position (stops following).
    void beginPan(prkos::math::Vec2 screen);
    /// @brief The drag is at a view position.
    void dragPan(prkos::math::Vec2 screen);
    void endPan() {
        panning_ = false;
    }
    bool panning() const {
        return panning_;
    }
    /// @brief The camera eases toward showing `target` (units) at the view's middle, 60% down, when it
    /// follows: the prototype's `1 - exp(-7.7 s)`. @param view The view's size, pixels.
    void follow(prkos::math::Vec2 target, prkos::math::Vec2 view, double seconds);

private:
    bool panning_ = false;
    prkos::math::Vec2 panFrom_{}, panCamera_{};
};

/// @brief The triangles (indices into the polygon) that fill a simple polygon, by ear clipping. A polygon
/// that crosses itself is filled as far as it can be: no ear ever stops it.
std::vector<std::array<int, 3>> triangulate(std::span<const prkos::math::Vec2> polygon);

/// @brief A predicted path cut to the length drawn.
struct PathCut {
    std::vector<prkos::math::Vec2> points;      ///< From the start on.
    std::size_t next = 0;                       ///< The index of the first path point not reached.
    prkos::math::Vec2 end{};                    ///< Where the cut path ends.
    std::optional<prkos::math::Vec2> direction; ///< Its last side's unit direction; none if it had none.
};
/// @brief The path from `from` through `path[first ...]`, at most `maxLength` long (the prototype's `line`).
PathCut cutPath(std::span<const prkos::math::Vec2> path, std::size_t first, prkos::math::Vec2 from,
                double maxLength);

} // namespace puppetworks
