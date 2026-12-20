/// @file
/// @brief The game's camera: flown with the keyboard, or following a character with the same smoothing.
/// @details Movement is simulated in fixed time steps so it behaves the same at every frame rate;
/// the renderer blends the last two simulated states for smooth motion between steps.
///
/// @code
///   seedAndSprocket::FreeCamera camera;
///   camera.frame(world.bounds());                      // show the whole level
///   camera.focus({20, 42}, 16);                         // or 16 m across around a point
///   camera.step(1.0 / 120, {.moveX = 1});              // one simulation step, moving right
///   camera.lookAt({20, 41});                            // or follow something: the view eases toward it
///   prkos::Camera view = camera.interpolated(0.5);      // halfway to the next step
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/shapes.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket {
/// @brief What the player asks of the camera during one simulation step.
struct CameraInput {
    double moveX{}, moveY{}; ///< Direction in [-1, 1] per axis. +X right, +Y down.
    double zoom{};           ///< Positive zooms in, negative out. One unit is one wheel notch per second.
};

/// @brief Smoothly moving view of the level.
class FreeCamera {
public:
    /// @brief Centre on a rectangle of the world and zoom so that all of it is visible.
    void frame(const prkos::Bounds& bounds) {
        target.center = {(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
        // prkos::Camera shows a 16 x 10 m area at zoom 1; keep a margin of one tenth around the level.
        const double width = std::max(1.0, bounds.right - bounds.left) * 1.1;
        const double height = std::max(1.0, bounds.bottom - bounds.top) * 1.1;
        target.zoom = std::clamp(std::min(16 / width, 10 / height), minimumZoom, maximumZoom);
        previous = current = target;
    }
    /// @brief Centre on `centre` and show `widthM` metres across.
    void focus(prkos::WorldPoint centre, double widthM) {
        lookAt(centre);
        lookWide(widthM);
        previous = current = target;
    }
    /// @brief Be there at the next simulation step, without easing: for a camera led along a way of its own
    /// (Route), called instead of step().
    void place(prkos::WorldPoint centre, double widthM) {
        previous = current;
        lookAt(centre);
        lookWide(widthM);
        current = target;
    }
    /// @brief Aim at a point: the view eases toward it over the next steps (`focus` jumps).
    void lookAt(prkos::WorldPoint centre) {
        target.center = centre;
    }
    /// @brief Aim to show `widthM` metres across: the view eases to it as well.
    void lookWide(double widthM) {
        target.zoom = std::clamp(16 / std::max(widthM, .1), minimumZoom, maximumZoom);
    }
    /// @return Where the view is aimed.
    prkos::WorldPoint aimedAt() const {
        return target.center;
    }
    /// @return Whether it is on its way to a place that is not in view yet: more than half its width away.
    bool leaving() const {
        return distance() > 8 / current.zoom;
    }
    /// @return About how many seconds until it is there: off by no more than a tenth of its width.
    double secondsToAim() const {
        return std::max(0., std::log(std::max(distance(), 1e-9) * current.zoom / 1.6) / followRate);
    }
    /// @return How many metres across it is aimed to show.
    double aimedWidth() const {
        return 16 / target.zoom;
    }
    /// @return The view of `widthM` metres across on `centre`, once it would rest there.
    static prkos::Camera resting(prkos::WorldPoint centre, double widthM) {
        FreeCamera camera;
        camera.focus(centre, widthM);
        return camera.current;
    }
    /// @brief Advance by `seconds` of simulated time.
    void step(double seconds, const CameraInput& input) {
        previous = current;
        // Speed is in screen terms: the same key press crosses the view equally fast at every zoom.
        const double metresPerSecond = panScreensPerSecond * 16 / target.zoom;
        target.center.x += input.moveX * metresPerSecond * seconds;
        target.center.y += input.moveY * metresPerSecond * seconds;
        target.zoom =
            std::clamp(target.zoom * std::pow(zoomPerNotch, input.zoom * seconds), minimumZoom, maximumZoom);
        // Exponential approach: frame-rate independent, never overshoots.
        const double blend = 1 - std::exp(-followRate * seconds);
        current.center.x += (target.center.x - current.center.x) * blend;
        current.center.y += (target.center.y - current.center.y) * blend;
        current.zoom += (target.zoom - current.zoom) * blend;
    }
    /// @brief Zoom at once by wheel notches (positive in), for mouse wheel events.
    void nudgeZoom(double notches) {
        target.zoom = std::clamp(target.zoom * std::pow(zoomPerNotch, notches), minimumZoom, maximumZoom);
    }
    /// @param alpha Position between the previous (0) and the latest (1) simulation step.
    prkos::Camera interpolated(double alpha) const {
        prkos::Camera view;
        view.center = {previous.center.x + (current.center.x - previous.center.x) * alpha,
                       previous.center.y + (current.center.y - previous.center.y) * alpha};
        view.zoom = previous.zoom + (current.zoom - previous.zoom) * alpha;
        return view;
    }

private:
    double distance() const {
        return std::hypot(target.center.x - current.center.x, target.center.y - current.center.y);
    }
    static constexpr double minimumZoom = 0.02, maximumZoom = 8;
    static constexpr double panScreensPerSecond = 0.6; ///< Fraction of the view width crossed per second.
    static constexpr double zoomPerNotch = 1.2;
    static constexpr double followRate = 7.7; ///< Per second; about 90 % of the way after 0.3 s.
    prkos::Camera target{}, current{}, previous{};
};
} // namespace seedAndSprocket
