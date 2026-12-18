// What the swing's source files share (private to prkos::biped): the quantities as a list, JavaScript's
// rounding, and the arms' solve (swingArms.cpp). Ported from the prototype's src/actor/swing.js.
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/swing.hpp"

#include <array>
#include <cmath>

namespace prkos::biped::detail {

inline constexpr double swingDegToRad = 3.14159265358979323846 / 180;

/// The thirteen quantities in the prototype's order (`F_`).
inline constexpr std::array<double SwingQuantities::*, 13> swingFields{
    &SwingQuantities::a,  &SwingQuantities::r,   &SwingQuantities::e,  &SwingQuantities::b,
    &SwingQuantities::eb, &SwingQuantities::pel, &SwingQuantities::ch, &SwingQuantities::fl,
    &SwingQuantities::sh, &SwingQuantities::dr,  &SwingQuantities::fx, &SwingQuantities::fy,
    &SwingQuantities::fz};

/// `lerpQ`: every quantity of A toward B by t.
inline SwingQuantities lerpQuantities(const SwingQuantities& A, const SwingQuantities& B, double t) {
    SwingQuantities o;
    for (const auto field : swingFields) {
        o.*field = A.*field + (B.*field - A.*field) * t;
    }
    return o;
}

/// JavaScript's `Math.round`: to the nearest integer, halves toward +infinity.
inline double jsRound(double x) {
    const double r = std::floor(x);
    return x - r >= 0.5 ? r + 1 : r;
}

/// JavaScript's `Math.sign`.
inline double jsSign(double x) {
    return x > 0 ? 1 : x < 0 ? -1 : x;
}

/// A direction in the plane's frame (model frame): angle `alDeg` from the aim toward the sweep, elevation
/// `elDeg` toward the plane's normal. Prototype: `dirOf`.
math::Vec3 planeDirection(const SwingPlane& plane, double alDeg, double elDeg);

/// One arm's answer: the roll about the handle, the elbow's swivel, the three joint rotations, the excess
/// over the joints' ranges (deg, summed) and the cost searched on.
struct ArmSolution {
    double phi = 0;
    double sig = 0;
    math::Quat upper{};
    math::Quat fore{};
    math::Quat hand{};
    double excess = 0;
    double cost = 0;
};

/// The hand's world rotation that lays the handle's axis `handleAxis` (hand frame) along `d` (world), its
/// palm's normal `palmNormal` (hand frame) at roll `phiDeg` about `d` from `ref` (world). Prototype:
/// `handFrame`.
math::Quat handFrame(math::Vec3 handleAxis, math::Vec3 palmNormal, math::Vec3 d, math::Vec3 ref,
                     double phiDeg);

/// An arm holding the handle (side `s`): the grip point `G` and the handle's direction `d` (world) set the
/// hand but for its roll about the handle (phi) and the elbow's turn about the shoulder-wrist line (sig,
/// from `pole0`); both searched (from `previous`, within `box` deg of it) for the least excess over the
/// joints' ranges. `gripOffset` is the grip in the hand's frame. Prototype: `holdArm`.
ArmSolution holdArm(const Body& body, const SwingTuning& swing, const Solved& r, Side s, math::Vec3 G,
                    math::Vec3 d, math::Vec3 ref, math::Vec3 handleAxis, math::Vec3 gripOffset,
                    math::Vec3 pole0, SwingArmAngles previous, double box);

} // namespace prkos::biped::detail
