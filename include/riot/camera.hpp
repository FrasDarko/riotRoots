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
    int windowWidth, windowHeight;
    int pixelWidth, pixelHeight;
    PixelPoint toPixels(double windowX, double windowY) const;
};

struct Camera {
    WorldPoint center{0, 0};
    double zoom = 1;
    double pixelsPerMeter(const Viewport& viewport) const;
    PixelPoint project(WorldPoint world, const Viewport& viewport) const;
    WorldPoint unproject(PixelPoint pixel, const Viewport& viewport) const;
    void pan(PixelPoint pixelDelta, const Viewport& viewport);
    void zoomAt(PixelPoint cursor, double wheelSteps, const Viewport& viewport);
};
} // namespace riot
