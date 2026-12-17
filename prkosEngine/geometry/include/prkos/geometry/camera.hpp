/// @file
/// @brief Reversible 2D projection between metric world coordinates and drawable pixels.
#pragma once
#include "prkos/geometry/worldScale.hpp"
namespace prkos {
/// @brief Drawable pixel coordinate or displacement, with positive axes right and down.
struct PixelPoint {
    double x;
    double y;
};
/// @brief Snapshot of logical window and physical drawable dimensions from the same frame.
/// @pre All four dimensions are positive when converting or projecting coordinates.
struct Viewport {
    int windowWidth, windowHeight;
    int pixelWidth, pixelHeight;
    /// @brief Convert logical input units to drawable pixels using the measured ratio on each axis.
    PixelPoint toPixels(double windowX, double windowY) const;
};
/// @brief Value-owned view transform, independent of generated geometry and SDL.
/// @note Mutations on a shared camera require caller synchronization.
struct Camera {
    WorldPoint center{0, 0}; ///< World position mapped to the center of the drawable.
    double zoom = 1;         ///< Positive scale multiplier. Unit zoom fits a 16 × 10 m working area.
    /// @return Uniform physical pixels per world meter at the current zoom.
    double pixelsPerMeter(const Viewport& viewport) const;
    /// @brief Project meters to top-left-origin drawable pixels.
    PixelPoint project(WorldPoint world, const Viewport& viewport) const;
    /// @brief Recover world coordinates from drawable pixels.
    WorldPoint unproject(PixelPoint pixel, const Viewport& viewport) const;
    /// @brief Translate the view so visible objects move by pixelDelta drawable pixels.
    void pan(PixelPoint pixelDelta, const Viewport& viewport);
    /// @brief Scale by 1.2 per wheel step and clamp zoom to [minimumZoom, maximumZoom].
    /// @post The world point under cursor projects back to the same pixel within floating-point precision.
    /// @code
    ///   camera.zoomAt(cursor, wheel, view);             // 1/4 .. 8: a few rooms to a few metres
    ///   camera.zoomAt(cursor, wheel, view, 0.02, 8);    // an editor that must show a whole level
    /// @endcode
    void zoomAt(PixelPoint cursor, double wheelSteps, const Viewport& viewport, double minimumZoom = 0.25,
                double maximumZoom = 8);
};
} // namespace prkos
