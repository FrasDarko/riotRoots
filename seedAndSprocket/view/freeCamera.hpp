/// @file
/// @brief The game's camera: flown with the keyboard, following a character with the same smoothing, or on
/// its way to another one.
/// @details Movement is simulated in fixed time steps so it behaves the same at every frame rate;
/// the renderer blends the last two simulated states for smooth motion between steps.
///
/// @code
///   seedAndSprocket::FreeCamera camera;
///   camera.frame(world.bounds());                      // show the whole level
///   camera.focus({20, 42}, 16);                         // or 16 m across around a point
///   camera.step(1.0 / 120, {.moveX = 1});              // one simulation step, moving right
///   camera.lookAt({20, 41});                            // or follow something: the view eases toward it
///   camera.travelTo({290, 20}, 8);                      // out, across and in again, while lookAt() follows
///   on prkos::Camera view = camera.interpolated(0.5);      // halfway to the next step
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/shapes.hpp"
#include "prkos/sokrat/viewPath.hpp"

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
        target = around(bounds);
        standStill();
    }
    /// @brief Centre on `centre` and show `widthM` metres across.
    void focus(prkos::WorldPoint centre, double widthM) {
        lookAt(centre);
        lookWide(widthM);
        standStill();
    }
    /// @brief Go to `centre`, `widthM` metres across, in one movement however far it is (sokrat::ViewPath),
    /// from wherever the view is and however it moves. What is there may move meanwhile: go on with lookAt().
    void travelTo(prkos::WorldPoint centre, double widthM) {
        lookAt(centre);
        lookWide(widthM);
        follows = target;
        path.begin(pathView(current), rate(), pathView(follows));
    }
    /// @brief Go to where all of a rectangle is visible, as frame() shows it.
    void travelTo(const prkos::Bounds& bounds) {
        const prkos::Camera all = around(bounds);
        travelTo(all.center, 16 / all.zoom);
    }
    /// @brief Go no further on the way of travelTo(): the view comes to rest close by, as softly as it would
    /// there, and is flown from there.
    void stopTravelling() {
        if (!path.underWay()) {
            return;
        }
        const prkos::sokrat::PathView rest = path.settle(pathView(current), rate());
        lookAt({rest.x, rest.y});
        lookWide(rest.width);
        follows = target;
    }
    bool travelling() const {
        return path.underWay();
    }
    /// @return The view so many seconds from now on the way of travelTo(), if its goal stays where it is.
    prkos::Camera after(double seconds) const {
        const prkos::sokrat::PathView then = path.after(seconds, pathView(follows));
        return {.center = {then.x, then.y}, .zoom = 16 / then.width};
    }
    /// @return Whether a place is readably in view: well inside of it, and the view at most `times` as wide
    /// as it is going to be.
    bool shows(prkos::WorldPoint place, double times) const {
        constexpr double inside = .8;
        return std::abs(place.x - current.center.x) <= inside * 8 / current.zoom &&
               std::abs(place.y - current.center.y) <= inside * 5 / current.zoom &&
               target.zoom <= times * current.zoom * (1 + 1e-9);
    }
    /// @brief Be there at the next simulation step, without easing: for a camera led along a way of its own
    /// (Route), called instead of step().
    void place(prkos::WorldPoint centre, double widthM) {
        previous = current;
        path.stop();
        lookAt(centre);
        lookWide(widthM);
        current = follows = target;
    }
    /// @brief Aim at a point: the view eases toward it over the next steps (`focus` jumps).
    void lookAt(prkos::WorldPoint centre) {
        target.center = centre;
    }
    /// @brief Aim to show `widthM` metres across: the view eases to it as well.
    void lookWide(double widthM) {
        target.zoom = std::clamp(16 / std::max(widthM, .1), minimumZoom, maximumZoom);
    }
    /// @brief The player flies it from now on. How wide play was shown is kept for land().
    void fly() {
        playZoom = flies ? playZoom : target.zoom;
        flies = true;
    }
    /// @brief Back to play: aim to show as much as before fly(), wherever travelTo() or lookAt() leads next.
    void land() {
        target.zoom = flies ? playZoom : target.zoom;
        flies = false;
    }
    bool flying() const {
        return flies;
    }
    /// @return How many metres across play is shown, also while the player flies the camera.
    double playWidth() const {
        return 16 / (flies ? playZoom : target.zoom);
    }
    /// @return Where the view is aimed.
    prkos::WorldPoint aimedAt() const {
        return target.center;
    }
    /// @return Whether it is on its way to a place that is not in view yet: more than half its width away.
    bool leaving() const {
        return path.underWay() || distance() > 8 / current.zoom;
    }
    /// @return About how many seconds until it is there: off by no more than a tenth of its width.
    double secondsToAim() const {
        if (path.underWay()) {
            return path.remaining();
        }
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
        lastStep = seconds;
        // Speed is in screen terms: the same key press crosses the view equally fast at every zoom.
        const double metresPerSecond = panScreensPerSecond * 16 / target.zoom;
        target.center.x += input.moveX * metresPerSecond * seconds;
        target.center.y += input.moveY * metresPerSecond * seconds;
        target.zoom =
            std::clamp(target.zoom * std::pow(zoomPerNotch, input.zoom * seconds), minimumZoom, maximumZoom);
        // Exponential approach: frame-rate independent, never overshoots.
        const double blend = 1 - std::exp(-followRate * seconds);
        follows.center.x += (target.center.x - follows.center.x) * blend;
        follows.center.y += (target.center.y - follows.center.y) * blend;
        follows.zoom += (target.zoom - follows.zoom) * blend;
        // On its way the view goes to where it would be had it followed there all along, and is that at the
        // end.
        path.advance(seconds);
        if (path.underWay()) {
            const prkos::sokrat::PathView now = path.now(pathView(follows));
            current.center = {now.x, now.y};
            current.zoom = 16 / now.width;
        } else {
            current = follows;
        }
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
    static prkos::sokrat::PathView pathView(const prkos::Camera& view) {
        return {view.center.x, view.center.y, 16 / view.zoom};
    }
    /// How what is shown moves: from the last step.
    prkos::sokrat::PathView rate() const {
        if (lastStep <= 0) {
            return {};
        }
        return {(current.center.x - previous.center.x) / lastStep,
                (current.center.y - previous.center.y) / lastStep,
                std::log(previous.zoom / current.zoom) / lastStep};
    }
    static prkos::Camera around(const prkos::Bounds& bounds) {
        prkos::Camera all;
        all.center = {(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
        // prkos::Camera shows a 16 x 10 m area at zoom 1; keep a margin of one tenth around the level.
        const double width = std::max(1.0, bounds.right - bounds.left) * 1.1;
        const double height = std::max(1.0, bounds.bottom - bounds.top) * 1.1;
        all.zoom = std::clamp(std::min(16 / width, 10 / height), minimumZoom, maximumZoom);
        return all;
    }
    void standStill() {
        path.stop();
        previous = current = follows = target;
        lastStep = 0;
    }
    double distance() const {
        return std::hypot(target.center.x - current.center.x, target.center.y - current.center.y);
    }
    static constexpr double minimumZoom = 0.02, maximumZoom = 8;
    static constexpr double panScreensPerSecond = 0.6; ///< Fraction of the view width crossed per second.
    static constexpr double zoomPerNotch = 1.2;
    static constexpr double followRate = 7.7; ///< Per second; about 90 % of the way after 0.3 s.
    prkos::Camera target{}, current{}, previous{};
    prkos::Camera follows{}; ///< Eases toward the target; what is shown, but for while it travels there.
    prkos::sokrat::ViewPath path{{.widest = 16 / minimumZoom}};
    double lastStep = 0; ///< Seconds between `previous` and `current`.
    bool flies = false;  ///< The player flies it: between fly() and land().
    double playZoom = 1; ///< The target's when that began.
};
} // namespace seedAndSprocket
