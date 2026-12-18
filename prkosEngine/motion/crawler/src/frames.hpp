/// @file
/// @brief Private: the crawler's units and frames, and the small helpers every stage of its step uses.
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/crawler/rig.hpp"

#include <cmath>
#include <numbers>

namespace prkos::crawler::detail {

using math::Quat;
using math::Vec2;
using math::Vec3;

inline constexpr double degToRad = std::numbers::pi / 180;
inline constexpr double unitsPerCm = 0.25; ///< World game units per model centimetre.
inline constexpr double unitsPerMetre = 25;
inline constexpr double earthGravity = 9.81; ///< m/s^2: the gravity the gait's Froude number is taken in.
/// A swing is kept out of the folded leg's reach softly over this band beyond it, units.
inline constexpr double foldBand = 12 * unitsPerCm;

/// @return -1, 0 or 1.
inline double sign(double v) {
    return v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0;
}
/// @return a scaled to unit length; a itself when its length is zero.
inline Vec2 normalized2(Vec2 a) {
    const double l = std::hypot(a.x, a.y);
    const double k = l != 0 ? l : 1;
    return {a.x / k, a.y / k};
}
inline Vec2 lerp2(Vec2 a, Vec2 b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}
inline Vec2 negated(Vec2 a) {
    return {-a.x, -a.y};
}

/// @brief The body's rotation at a roll: model Y up becomes world y down, then the roll.
inline Quat bodyRotation(double rollRad) {
    return math::rotX(std::numbers::pi) * math::rotZ(rollRad);
}
/// @brief A model point (cm) in the world.
inline Vec3 toWorld(Vec3 position, Quat rotation, Vec3 model) {
    return math::madd(position, math::rotate(rotation, model), unitsPerCm);
}
/// @brief A world point in the model frame (cm).
inline Vec3 toModel(Vec3 position, Quat rotation, Vec3 world) {
    return math::rotate(math::conjugate(rotation), world - position) * (1 / unitsPerCm);
}

/// @brief The leg's whole length, hip to ankle stretched, units.
inline double legLength(const Rig& rig) {
    return (rig.femurCm + rig.tibiaCm) * unitsPerCm;
}
/// @brief The nearest a foot's ankle comes to its hip, the leg folded: the femur less the tibia, with
/// room (units). A standing leg nearer than half the band beyond it lifts; a foothold is no nearer
/// than all of it.
inline double foldRadius(const Rig& rig) {
    return (std::abs(rig.femurCm - rig.tibiaCm) + 10) * unitsPerCm;
}
/// @brief A leg's depth between its hip and its neutral foot (units): its reach in the profile is less
/// by it.
inline double legDepth(const LegRig& leg) {
    return std::abs(leg.neutral.z - leg.hip.z) * unitsPerCm;
}

} // namespace prkos::crawler::detail
