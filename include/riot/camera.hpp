#pragma once

#include "riot/world_scale.hpp"

namespace riot {
struct PixelPoint {
    double x;
    double y;
};
// SDL events use window coordinates. Rendering and camera projection use drawable pixels.
// Both pairs of dimensions must be positive. The event loop skips minimized or empty drawables.
struct Viewport {
    int window_width, window_height;
    int pixel_width, pixel_height;
    PixelPoint to_pixels(double window_x, double window_y) const;
};

struct Camera {
    WorldPoint center{0, 0};
    double zoom = 1;
    double pixels_per_meter(const Viewport& viewport) const;
    PixelPoint project(WorldPoint world, const Viewport& viewport) const;
    WorldPoint unproject(PixelPoint pixel, const Viewport& viewport) const;
    void pan(PixelPoint pixel_delta, const Viewport& viewport);
    void zoom_at(PixelPoint cursor, double wheel_steps, const Viewport& viewport);
};
} // namespace riot
