/// @file
/// @brief Panel camera in metres, Y down. Call camera.move(...) with panel-local pixel coordinates.
#pragma once
#include "prkos/geometry/camera.hpp"

namespace nursery {
struct Navigation {
    float zoom = 1;
    prkos::WorldPoint centre{};
    bool placed = false;

    void move(int w, int h, double fit, prkos::PixelPoint mouse, double wheel, prkos::PixelPoint drag,
              double minimum, double maximum) {
        const prkos::Viewport viewport{w, h, w, h};
        prkos::Camera camera{centre, 1};
        const auto factor = fit / camera.pixelsPerMeter(viewport);
        camera.zoom = factor * zoom;
        if (wheel != 0) {
            camera.zoomAt(mouse, wheel, viewport, minimum * factor, maximum * factor);
            zoom = float(camera.zoom / factor);
        }
        camera.pan(drag, viewport);
        centre = camera.center;
        placed = true;
    }
};
} // namespace nursery
