/// @file
/// @brief The head turned toward a world point (a ball in the air) over any pose, followed in time.
/// @details `look` adds a yaw (the neck's and the head's twist) and a pitch (their flexion) to a pose so
/// that the face points at a target: the neck takes 0.4 and the head 0.6 of each, and the head what the neck
/// has no room for (the joints' ranges, as `solve` clamps them). The angles are found by Newton steps on the
/// face's azimuth (the yaw) and elevation (the pitch) in the upper chest's frame - two a frame, from the last
/// frame's - within `LookTuning::yaw` and `LookTuning::pitch` and the room both joints have, then followed
/// by a critically damped spring (`LookTuning::w`) at most `LookTuning::rate` deg/s, weighted by `k`. A
/// target behind her turns the head as far as it goes on the side it is already turned to, its height still
/// followed. Past the room the head shows the same, so the followed value is held to it (its speed out of it
/// gone) and a target coming back is followed at once. The face is kept turned toward the viewer as
/// `solve`'s cheat turns it (the direction to the target turned by as much about the body's vertical): a
/// target straight ahead leaves the head as it was [D].
///
/// Call it on the swing's pose (the head aims at the swing's plane there) or on any generator's, after the
/// style layer, and fade it with `k` (the caller follows `k` in time). Units are the world's, angles in
/// degrees.
///
/// @code
///   using namespace prkos::biped;
///   LookTuning look;  LookState state;                          // kept between frames
///   pose = lookAt(body, look, pose, ballPosition, /*k=*/1, options, state, dt);
///   pose = lookAt(body, look, pose, std::nullopt, /*k=*/0.5, options, state, dt);   // faded, no target
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief The head's look numbers. Prototype: `LOOK`.
struct LookTuning {
    double rate = 500;                    ///< deg/s: the head's most speed.
    double w = 25;                        ///< rad/s: the spring's (4 Hz, 63 % in 80 ms).
    double yaw = 75;                      ///< deg: the most the head turns either way.
    std::array<double, 2> pitch{-50, 40}; ///< deg: down and up.
};

/// @brief What `lookAt` keeps between frames. Prototype: `ls`.
struct LookState {
    bool started = false; ///< The angles below are set.
    double y = 0;         ///< Followed yaw (deg) ...
    double p = 0;         ///< ... pitch ...
    double vy = 0;        ///< ... and their rates.
    double vp = 0;
    /// The face's axes of the stand pose, worked out on first use for the body it is used with
    /// (the prototype caches them on the rig).
    struct Face {
        math::Vec3 faceInHead{}; ///< The face's axis in the head's frame.
        math::Vec3 up{};         ///< Up, forward and the side in the upper chest's frame, from the stand.
        math::Vec3 forward{};
        math::Vec3 side{};
    };
    std::optional<Face> face{};
};

/// @brief The pose with the head turned toward `target` (world) by `k` (0..1) of the way the state has
/// followed it. `k` <= 1e-4 returns the pose untouched. Without a target (or with `dtSeconds` 0) the last
/// answer is used, faded by `k`. Prototype: `look(rig, pose, target, k, fo, ls, dt)`.
Pose lookAt(const Body& body, const LookTuning& look, const Pose& pose, std::optional<math::Vec3> target,
            double k, const SolveOptions& options, LookState& state, double dtSeconds);

} // namespace prkos::biped
