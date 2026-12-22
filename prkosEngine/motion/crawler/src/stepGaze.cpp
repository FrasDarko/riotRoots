// The eyes take their cues from the same predicted path as the feet.
#include "stepper.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace prkos::crawler::detail {
namespace {
double sample(GazeState& gaze) {
    return double(gaze.random()) / double(gaze.random.max());
}

void glance(GazeState& gaze) {
    // Come back through centre after a look behind. Avoid a full spin on the next choice.
    const double choice = std::abs(gaze.eyes[0].look) > 2 ? 0 : sample(gaze);
    const double sign = sample(gaze) < .5 ? -1 : 1;
    const double azimuth = sign * (.42 + .78 * sample(gaze));
    const double elevation = .48 * sample(gaze) - .2;
    for (std::size_t i = 0; i < gaze.eyes.size(); ++i) {
        auto& eye = gaze.eyes[i];
        if (choice < .32) {
            eye.look = 0; // straight at the camera
        } else if (choice < .67) {
            eye.look = azimuth;
        } else if (choice < .87) {
            eye.look = (i == 0 ? -1 : 1) * (.8 + .54 * sample(gaze));
        } else {
            eye.look = sign * 2.92; // show the backs of the lamps
        }
        eye.elevation = elevation + .12 * (sample(gaze) - .5);
    }
    gaze.glanceIn = .82 + 1.28 * sample(gaze);
}

// Seconds to impact. Draw the arms low and wide, hold briefly, accelerate through the
// centre, touch for a frame, then bounce apart and settle through a small second arc.
constexpr double windUp = .66;
constexpr double meetingStart = 1.18;
constexpr double recovery = .54;
double tap(double seconds) {
    if (seconds > .23) {
        return -1.92 * math::smoothstep((windUp - seconds) / .34);
    }
    if (seconds > 0) {
        const double t = 1 - seconds / .23;
        return -1.92 + 2.92 * t * t;
    }
    const double after = std::max(0., -seconds - .018);
    if (after < .15) {
        return 1 - 1.47 * std::sin(after * std::numbers::pi / .30);
    }
    if (after < .32) {
        return -.47 + .61 * math::smoothstep((after - .15) / .17);
    }
    return .14 * (1 - math::smoothstep((after - .32) / .20));
}
} // namespace

void resetGaze(State& state) {
    auto& gaze = state.gaze;
    gaze = GazeState{};
    // Derive a repeatable stream for each spawn, independent of render order and frame rate.
    const auto x = static_cast<std::uint32_t>(std::llround(100 * state.startCentre.x));
    const auto y = static_cast<std::uint32_t>(std::llround(100 * state.startCentre.y));
    gaze.random.seed(x * 73856093U ^ y * 19349663U);
    gaze.turn.x = -state.facing.x / 180;
    gaze.glanceIn = 1.36;
    gaze.tapIn = 6 + 4 * sample(gaze);
}

void Stepper::aimEyes() {
    auto& gaze = st_.gaze;
    auto& out = st_.pose.gaze;
    const bool walking = steerLength_ > 0 || moving_ || st_.air;
    if (!walking || gaze.tapIn <= windUp) {
        gaze.tapIn -= dt_ * (walking && gaze.tapIn > .03 ? 2.5 : 1);
        if (gaze.tapIn < -recovery) {
            gaze.tapIn = 9 + 12 * sample(gaze);
        }
    } else {
        gaze.tapIn = std::max(gaze.tapIn, meetingStart);
    }
    const bool meeting = gaze.tapIn < meetingStart && (!walking || gaze.tapIn > -.05);
    out.tap = tap(gaze.tapIn);
    if (walking || meeting) {
        gaze.glanceIn = .68;
        for (auto& eye : gaze.eyes) {
            eye.look = eye.elevation = 0;
        }
    } else {
        gaze.glanceIn -= dt_;
        if (gaze.glanceIn <= 0) {
            glance(gaze);
        }
    }

    // Follow steering before the body finishes turning. Returning to the middle of the
    // keyed stroke raises both lamps and frees their swivels to look around independently.
    const double direction = st_.latch.value_or(0) != 0 ? *st_.latch : st_.direction;
    const bool travelling = walking && !meeting;
    const double target = travelling ? (direction < 0 ? 1 : 0) : .5;
    gaze.turn = math::springStep(gaze.turn, target, travelling ? 18 : 10, 1, dt_);
    out.turnOffset = gaze.turn.x + st_.facing.x / 180;

    double bend = 0;
    if (hasWay_ && way_.count > 1) {
        const double look = std::clamp(.19 * groundSpeed_, 15.0, 32.0);
        const auto ahead = wayAt(way_.off + look);
        const auto frame = bodyFrame(drawnRoll_);
        const auto delta = ahead.centre - wayAt(way_.off).centre;
        const double rise =
            std::atan2(math::dot(delta, frame.up), std::max(1.0, std::abs(math::dot(delta, frame.forward))));
        const double corner = direction * math::wrapPi(ahead.roll - drawnRoll_);
        bend = std::clamp(.65 * rise + .35 * corner, -.88, .88);
    }
    const double lag = -.16 * std::tanh(st_.keyAcceleration / 210) + .065 * std::tanh(st_.roll.v / 3);
    // A wide exploratory glance lowers both eyes. Else each elbow opens in its
    // own rhythm. Fold back into the authored mechanism as it sweeps across the body.
    const bool split = gaze.eyes[0].look < -.55 && gaze.eyes[1].look > .55;
    const double upright = math::smoothstep(1 - 2 * std::abs(gaze.turn.x - .5));
    const double stride = std::clamp(groundSpeed_ / unitsPerMetre, 0.0, 1.0);
    for (std::size_t i = 0; i < gaze.eyes.size(); ++i) {
        auto& eye = gaze.eyes[i];
        const double side = i == 0 ? -1 : 1;
        const double bob = .8 * std::sin(3.43 * st_.timeSeconds + side * .99) +
                           .2 * std::sin(6.6 * st_.timeSeconds - side * .6);
        const double step = std::sin(4 * std::numbers::pi * st_.gearTurns + side * .57);
        // As the elbows fold outward the shafts retract. One eye rises just before the other.
        const double lean = travelling ? lag - direction * .27 * bend + .106 * stride * step
                                       : side * (.039 - .13 * bob) + .043 * eye.look +
                                             .065 * std::sin(2.42 * st_.timeSeconds);
        const double pitch = travelling ? bend + .104 * stride * step : eye.elevation + .164 * bob;
        const double extension =
            travelling ? .014 + .022 * step * stride : .018 + .035 * bob + .034 * eye.elevation;
        const double pupil = travelling
                                 ? .56 * (1 - 2 * gaze.turn.x)
                                 : .14 * std::sin(eye.look) + .07 * std::sin(6 * st_.timeSeconds + side);
        const double freedom = meeting ? 0 : 1;
        const double spread = split ? .86 - .12 * bob : .24 - .24 * bob + .045 * std::abs(eye.look);
        const double reach = travelling ? .065 * step * stride : side * spread;
        // The elbow trails the first link both as it opens and as it springs back up.
        eye.shoulder = math::springStep(eye.shoulder, freedom * reach, 14 + side, .8, dt_);
        eye.elbow = math::springStep(eye.elbow, freedom * reach, 10 + side, .7, dt_);
        eye.lean = math::springStep(eye.lean, freedom * lean, 15 + side, .61, dt_);
        eye.extension = math::springStep(eye.extension, freedom * extension, 17 + side, .65, dt_);
        eye.yaw = math::springStep(eye.yaw, eye.look, 15 + 2 * side, .88, dt_);
        eye.pitch = math::springStep(eye.pitch, freedom * pitch, 19 + side, .76, dt_);
        eye.pupil = math::springStep(eye.pupil, freedom * pupil, 31, .87, dt_);
        const double drawBack = std::max(0., -out.tap);
        const double fold = std::max(upright, stride);
        const double shoulder = .67 * eye.shoulder.x * fold + side * .29 * drawBack;
        const double elbow = .78 * eye.elbow.x * fold + side * .34 * drawBack;
        out.eyes[i] = {eye.lean.x,
                       eye.yaw.x,
                       eye.pitch.x - .10 * drawBack,
                       shoulder,
                       elbow,
                       eye.extension.x - .005 * drawBack,
                       eye.pupil.x - side * .22 * drawBack};
    }
}
} // namespace prkos::crawler::detail
