#include "prkos/geometry/camera.hpp"
#include <algorithm>
#include <cmath>
namespace prkos {
PixelPoint Viewport::toPixels(double windowX, double windowY) const {
    return {windowX * pixelWidth / windowWidth, windowY * pixelHeight / windowHeight};
}

double Camera::pixelsPerMeter(const Viewport& viewport) const {
    // Fit a 16 x 10 m working area at unit zoom, preserving square meters on a non-square window.
    return zoom * std::min(viewport.pixelWidth / 16.0, viewport.pixelHeight / 10.0);
}

PixelPoint Camera::project(WorldPoint world, const Viewport& viewport) const {
    const double scale = pixelsPerMeter(viewport);
    return {(world.x - center.x) * scale + viewport.pixelWidth * 0.5,
            (world.y - center.y) * scale + viewport.pixelHeight * 0.5};
}

WorldPoint Camera::unproject(PixelPoint pixel, const Viewport& viewport) const {
    const double scale = pixelsPerMeter(viewport);
    return {center.x + (pixel.x - viewport.pixelWidth * 0.5) / scale,
            center.y + (pixel.y - viewport.pixelHeight * 0.5) / scale};
}

void Camera::pan(PixelPoint pixelDelta, const Viewport& viewport) {
    const double scale = pixelsPerMeter(viewport);
    center.x -= pixelDelta.x / scale;
    center.y -= pixelDelta.y / scale;
}

void Camera::zoomAt(PixelPoint cursor, double wheelSteps, const Viewport& viewport, double minimumZoom,
                    double maximumZoom) {
    // Measure the cursor in both views and compensate the center for the scale change.
    const WorldPoint before = unproject(cursor, viewport);
    zoom = std::clamp(zoom * std::pow(1.2, wheelSteps), minimumZoom, maximumZoom);
    const WorldPoint after = unproject(cursor, viewport);
    center.x += before.x - after.x;
    center.y += before.y - after.y;
}
} // namespace prkos
