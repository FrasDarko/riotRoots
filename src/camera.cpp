#include "riot/camera.hpp"
#include <algorithm>
#include <cmath>
namespace riot {
PixelPoint Viewport::to_pixels(double window_x, double window_y) const {
    return {window_x * pixel_width / window_width, window_y * pixel_height / window_height};
}

double Camera::pixels_per_meter(const Viewport& viewport) const {
    // Fit a 16 x 10 m working area at unit zoom, preserving square meters on a non-square window.
    return zoom * std::min(viewport.pixel_width / 16.0, viewport.pixel_height / 10.0);
}

PixelPoint Camera::project(WorldPoint world, const Viewport& viewport) const {
    const double scale = pixels_per_meter(viewport);
    return {(world.x - center.x) * scale + viewport.pixel_width * 0.5,
            (world.y - center.y) * scale + viewport.pixel_height * 0.5};
}

WorldPoint Camera::unproject(PixelPoint pixel, const Viewport& viewport) const {
    const double scale = pixels_per_meter(viewport);
    return {center.x + (pixel.x - viewport.pixel_width * 0.5) / scale,
            center.y + (pixel.y - viewport.pixel_height * 0.5) / scale};
}

void Camera::pan(PixelPoint pixel_delta, const Viewport& viewport) {
    const double scale = pixels_per_meter(viewport);
    center.x -= pixel_delta.x / scale;
    center.y -= pixel_delta.y / scale;
}

void Camera::zoom_at(PixelPoint cursor, double wheel_steps, const Viewport& viewport) {
    const WorldPoint before = unproject(cursor, viewport);
    zoom = std::clamp(zoom * std::pow(1.2, wheel_steps), 0.25, 8.0);
    const WorldPoint after = unproject(cursor, viewport);
    center.x += before.x - after.x;
    center.y += before.y - after.y;
}
} // namespace riot
