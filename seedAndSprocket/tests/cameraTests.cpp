// game.camera.travel: the camera on its way to another place: one movement, however far, that ends exactly as
// if it had followed there all along; when it shows a place; what stops it.
#include "view/freeCamera.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using seedAndSprocket::FreeCamera;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
constexpr double step = 1. / 120;
constexpr prkos::WorldPoint here{112, 20}, far{290, 24}, near{114, 20};
constexpr prkos::Bounds level{.left = 0, .right = 380, .top = -60, .bottom = 20};
double width(const FreeCamera& camera) {
    return 16 / camera.interpolated(1).zoom;
}
double apart(const prkos::Camera& a, const prkos::Camera& b) {
    return std::hypot(a.center.x - b.center.x, a.center.y - b.center.y) + std::abs(16 / a.zoom - 16 / b.zoom);
}
/// How far the last step went, in widths of the view.
double moved(const FreeCamera& camera) {
    return apart(camera.interpolated(0), camera.interpolated(1)) / width(camera);
}
/// Metres and zoom of the last step, apart: in widths of a view that still zooms in, a steady pan gets
/// faster.
std::pair<double, double> speeds(const FreeCamera& camera) {
    const prkos::Camera a = camera.interpolated(0), b = camera.interpolated(1);
    return {std::hypot(b.center.x - a.center.x, b.center.y - a.center.y),
            std::abs(std::log(b.zoom / a.zoom))};
}

void arrives() {
    FreeCamera camera, there; // `there` follows the goal all along
    camera.focus(here, 8);
    there.focus(far, 8);
    prkos::WorldPoint goal = far;
    const auto follow = [&] {
        goal.y += 5 * step; // it falls meanwhile
        camera.lookAt(goal);
        there.lookAt(goal);
        camera.step(step, {});
        there.step(step, {});
    };
    camera.travelTo(goal, 8);
    double widest = 0;
    int steps = 0;
    for (bool seen = false; camera.travelling(); steps++) {
        const prkos::Camera before = camera.interpolated(1);
        follow();
        require(apart(before, camera.interpolated(0)) == 0, "The view leaps between two steps");
        require(moved(camera) < .15, "The view leaps on its way");
        const bool shows = camera.shows(goal, 2.5);
        require(shows || !seen, "A place in view on arrival is lost again");
        seen = shows;
        widest = std::max(widest, width(camera));
        require(steps < 600, "The view never arrives");
    }
    require(camera.shows(goal, 1.01), "The place is not in view on arrival");
    require(widest > 178 && widest < 230, "The view does not hold both places on its way");
    // in a window of any shape: halfway both are in the picture, and what is told to be in view is
    for (const auto& [w, h] : {std::pair{1280, 720}, {1280, 800}, {2560, 1080}, {1024, 768}, {800, 1200}}) {
        const prkos::Viewport window{w, h, w, h};
        const auto inside = [&](prkos::WorldPoint place, const prkos::Camera& view) {
            const prkos::PixelPoint at = view.project(place, window);
            return at.x >= 0 && at.y >= 0 && at.x <= w && at.y <= h;
        };
        FreeCamera other;
        other.focus(here, 8);
        other.travelTo(far, 8);
        const double takes = other.secondsToAim();
        const prkos::Camera halfway = other.after(takes / 2);
        require(inside(here, halfway) && inside(far, halfway), "A window of another shape cuts a place off");
        while (other.travelling()) {
            require(!other.shows(far, 2.5) || inside(far, other.interpolated(1)),
                    "A place is told to be in view and is not");
            other.step(step, {});
        }
    }
    for (int i = 0; i < 100; i++) {
        require(apart(camera.interpolated(1), there.interpolated(1)) < 1e-9,
                "The view arrives elsewhere than if it had followed all along");
        follow();
    }
}

void near_() {
    FreeCamera camera;
    camera.focus(here, 8);
    camera.travelTo(near, 8);
    int steps = 0;
    for (; camera.travelling(); steps++) {
        require(camera.shows(near, 2.5), "A place close by is not in view at once");
        camera.step(step, {});
        require(width(camera) < 8 + 1e-9, "The view zooms out to a place close by");
    }
    require(steps < 60, "The way to a place close by takes long");
}

void interrupted() {
    // the player takes the camera halfway: it glides to a stop
    for (const double moment : {.2, .6, .9, 1.4}) {
        FreeCamera camera;
        camera.focus(here, 8);
        camera.travelTo(far, 8);
        for (double s = 0; s < moment; s += step) {
            camera.step(step, {});
        }
        auto before = speeds(camera);
        const prkos::Camera at = camera.interpolated(1);
        camera.stopTravelling();
        for (int i = 0; i < 60; i++) {
            camera.step(step, {});
            const auto now = speeds(camera);
            require(now.first < before.first * 1.001 + 1e-6 && now.second < before.second * 1.001 + 1e-6,
                    "The view does not slow down when it is stopped");
            require(i > 0 || (now.first > before.first * .9 && now.second > before.second * .9),
                    "The view stops with a jerk");
            before = now;
        }
        require(!camera.travelling() && before.first + before.second < 1e-6 &&
                    std::hypot(camera.interpolated(1).center.x - at.center.x,
                               camera.interpolated(1).center.y - at.center.y) < .5 * 16 / at.zoom &&
                    // (at its fastest it zooms by ten doublings a second, and it takes a third of one)
                    std::abs(std::log2(camera.interpolated(1).zoom / at.zoom)) < 2,
                "The view does not stop near where it was taken over");
    }
    // back again and again, zoomed meanwhile: it arrives all the same
    FreeCamera camera;
    camera.focus(here, 8);
    for (int change = 0; change < 41; change++) {
        const auto before = speeds(camera);
        camera.travelTo(change % 2 == 0 ? far : here, camera.aimedWidth());
        camera.step(step, {});
        const auto after = speeds(camera);
        require(std::abs(after.first - before.first) < .1 * before.first + .02 &&
                    std::abs(after.second - before.second) < .1 * before.second + .005,
                "The view forgets how it moved when it turns back");
        for (int i = 0; i < 7 + change; i++) {
            camera.step(step, {});
            require(moved(camera) < .2, "The view leaps when it turns back");
        }
    }
    camera.nudgeZoom(2);
    const double wanted = camera.aimedWidth();
    require(wanted < 8, "The wheel does not zoom on the way");
    for (int i = 0; i < 600; i++) {
        camera.step(step, {});
    }
    require(camera.shows(far, 1.01) && std::abs(width(camera) - wanted) < 1e-6,
            "The view does not arrive after many changes");
    // and all of the level, from edge to edge
    camera.travelTo(level);
    for (int i = 0; i < 600; i++) {
        camera.step(step, {});
    }
    FreeCamera framed;
    framed.frame(level);
    require(apart(camera.interpolated(1), framed.interpolated(1)) < 1e-6 && width(camera) > 380,
            "The whole level is not framed");
}
/// The player takes the camera, looks at all of the level and gives it back: play is shown as before.
void flown() {
    FreeCamera camera;
    camera.focus(here, 8);
    camera.nudgeZoom(1);
    const double before = camera.aimedWidth();
    camera.land(); // (nobody flies it)
    require(!camera.flying() && camera.aimedWidth() == before, "Play is shown otherwise without a flight");
    camera.fly();
    camera.travelTo(level);
    for (int i = 0; i < 600; i++) {
        camera.step(step, {});
    }
    camera.fly(); // (again, while all of the level is in view)
    require(camera.flying() && width(camera) > 380 && std::abs(camera.playWidth() - before) < 1e-9,
            "In flight " + std::to_string(width(camera)) + " m are shown, and play was with " +
                std::to_string(camera.playWidth()) + " m, not " + std::to_string(before));
    camera.land();
    camera.travelTo(here, camera.aimedWidth());
    for (int i = 0; i < 600; i++) {
        camera.step(step, {});
    }
    require(!camera.flying() && camera.shows(here, 1.01) && std::abs(width(camera) - before) < 1e-6,
            "The camera does not come back to how play was shown");
}
} // namespace

int main() {
    try {
        arrives();
        near_();
        interrupted();
        flown();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
