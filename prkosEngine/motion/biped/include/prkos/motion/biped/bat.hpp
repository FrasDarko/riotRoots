/// @file
/// @brief The bat in the right hand: its grip in the fingers, kept clear of the head, aimed when it is
/// carried low.
/// @details Generators that carry the bat (the gait, the slope) use these each frame:
///
/// - `batGrip`: the bat's axis in the hand turned in the fingers (by `k` of `Tuning::gait.batLow.regrip`);
///   the pose carries it as the bat's `attachmentDirection` and `k` as `Pose::gripK`.
/// - `gripStep`: the grip's next `k` toward a target, a full regrip in 0.25 s.
/// - `batClear`: the bat moved off the head's centre (`Tuning::batClear` cm) by the wrist's deviation,
///   then the elbow.
/// - `batAim`: with `Tuning::gait.batLow.aim` set, the wrist and the forearm turned so the barrel hangs
///   down and forward from the fist, clear of the head, the legs and the ground in the picture.
///
/// They assume the bat in the right hand (`body.attachment("bat")` held by `HandR`), as the prototype does.
///
/// @code
///   using namespace prkos::biped;
///   const int bat = body.attachment("bat");
///   double k = gripStep(previous.gripK.value_or(0), 0, dt);         // back toward the plain grip
///   pose.attachmentDirection[bat] = batGrip(body, tuning, k);
///   pose.gripK = k;
///   BatClearance how = batClear(body, tuning, pose, options);       // the wrist or the elbow moved
/// @endcode
#pragma once
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <optional>

namespace prkos::biped {

/// @brief The bat's axis in the hand's frame, turned `k` (0..1) of `tuning.gait.batLow.regrip` about the
/// palm's normal and `addDeg` more (a swing's finger grip). @pre The body holds the bat.
math::Vec3 batGrip(const Body& body, const Tuning& tuning, double k, double addDeg = 0);

/// @brief The grip's next `k` from `current` toward `target`: at most a full regrip per 0.25 s, back the
/// way it came.
double gripStep(double current, double target, double dtSeconds);

/// @brief How `batClear` kept the bat off the head.
enum class BatClearance {
    Clear = 0, ///< It was clear: nothing changed.
    Wrist = 1, ///< The wrist's deviation (toward -30 deg) cleared it.
    Elbow = 2, ///< The elbow flexed less, by up to 40 deg (clear or not).
};

/// @brief Keeps the bat's axis at least `tuning.batClear` cm from the head's centre: the wrist deviated
/// (down to -30 deg) if that is enough, else the elbow opened by up to 40 deg, each by bisection. Changes
/// the pose's right hand and forearm joint parameters. @pre The body holds the bat in the right hand.
BatClearance batClear(const Body& body, const Tuning& tuning, Pose& pose, const SolveOptions& options);

/// @brief The aim's search kept between frames.
struct BatAimState {
    std::optional<WristAngles> aim{};      ///< Last frame's answer (`st.batAim`).
    std::optional<WristAngles> smoothed{}; ///< The answer smoothed over ~0.025 s (`st.batAimS`).
    double errorDeg = 0; ///< The barrel's angle off its aim with the costs (`st.batAimErr`).
};

/// @brief What `batAim` aims by.
struct BatAimInput {
    double dtSeconds = 0;
    double k = 0;   ///< The grip's share of its regrip and of the aim, 0..1.
    double dir = 1; ///< The way she faces: +1 toward +x.
    /// The picture's projection (only its shears are used: x + shearX z, y - shearY z); default
    /// shearX 0, shearY 0.4.
    std::optional<math::ObliqueProjection> projection{};
    /// The ground's height below x (world, y down), for the barrel's end in the picture.
    std::optional<FunctionRef<std::optional<double>(double x)>> groundAt{};
};

/// @brief Turns the right wrist (flexion, deviation) and forearm (twist) so the bat's axis, regripped by
/// `k`, points from its carried direction toward the aim (`tuning.gait.batLow.aim`: shares of back and
/// out) by `k`, kept 3 cm further than `tuning.batClear` off the head (in 3D and in the picture), out of
/// the legs and off the ground in the picture: a coarse look over the joints' box (within
/// `tuning.gait.batLow.rate` deg/s of the last answer), then a coordinate descent. Sets the pose's right
/// hand and forearm joint parameters, the bat's direction (every other attachment's is cleared, as in
/// the prototype) and `gripK`. @pre `tuning.gait.batLow.aim` is set; the bat is in the right hand.
void batAim(const Body& body, const Tuning& tuning, Pose& pose, const SolveOptions& options,
            BatAimState& state, const BatAimInput& input);

} // namespace prkos::biped
