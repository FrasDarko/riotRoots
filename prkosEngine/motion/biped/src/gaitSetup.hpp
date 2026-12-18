// The gait's setup at a speed - the stride, the measured key angles scaled to it, the upper body's waves -
// for walking or running, the two mixed, and the swing's curve through its keys (private to prkos::biped).
// Ported from the prototype's src/actor/motion.js: modeSetup, mixSetup, hermiteKeys (walkAngles inside).
#pragma once

#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <cstddef>
#include <span>

namespace prkos::biped::detail {

/// @brief Everything the gait needs at one speed in one mode. Angles of a leg are [thigh, shank] from the
/// vertical (deg, forward +); lengths in world units unless named. Prototype: `modeSetup`'s result.
struct ModeSetup {
    bool run = false;
    double fs = 0;               ///< Strides per second.
    double L = 0;                ///< Stride (m).
    double Lu = 0;               ///< Stride (world units).
    double duty = 0;             ///< The stance share the legs' reach and the foot's roll give.
    double dutyMeas = 0;         ///< The measured stance share.
    double sf = 0;               ///< Steps per minute.
    double kAng = 0;             ///< The stance angles' scale.
    std::array<double, 2> ic{};  ///< Contact.
    std::array<double, 2> toA{}; ///< Toe-off.
    std::array<double, 3> msA{}; ///< Mid-stance, and its share of the stance.
    std::array<double, 3>
        sp{}; ///< The swing's peak knee flexion: thigh, knee flexion, its share of the swing.
    /// The swing's keys after its peak: [u, thigh, shank]; `keyCount` of them.
    std::array<std::array<double, 3>, 3> keys{};
    std::size_t keyCount = 0;
    double alpha = 0;                  ///< The strike's pitch (deg, toes up +; < 0 a forefoot strike).
    double toeOff = 0;                 ///< The foot's pitch at toe-off.
    double toeMax = 0;                 ///< The ball's turn before the toe tip takes over.
    std::array<double, 2> strikeRel{}; ///< The ankle from the contact point at the strike (cm, facing frame).
    double ahead = 0;                  ///< The ankle ahead of the hip at contact.
    double heelRocker = 0;
    double heelOff = 0;
    double swingPlantar = 0;
    double dfMax = 0;
    double stepWidth = 0;
    double toeOut = 0;
    double yawA = 0;
    double obl = 0;
    double tilt = 0;
    double tiltWave = 0;
    double armA = 0;
    double el = 0;
    double lean = 0;
    double trunkWave = 0;
    double drive = 0;
    double yawPhase = 0;
    double oblPhase = 0;
    double armMean = 0;
    double elAmp = 0;
    double thA = 0;
    double thPhase = 0;
    double headShare = 0;
};

/// @brief The setup at `v` m/s walking (`run` false) or running, crouched by `ck` (0..1, walking only).
/// Prototype: `modeSetup(rig, v, run, ck)`.
ModeSetup modeSetup(const Body& body, const Tuning& tuning, double v, bool run, double ck);

/// @brief Two setups mixed by k: numbers and number arrays linearly, the rest (the mode, the swing keys)
/// from the nearer. Prototype: `mixSetup(A, B, k)`.
ModeSetup mixSetup(const ModeSetup& a, const ModeSetup& b, double k);

/// @brief A key `[u, a, b]` of a curve through keys.
using HermiteKey = std::array<double, 3>;

/// @brief The pair (a, b) at u on the curve through keys (u ascending): cubic Hermite with
/// finite-difference tangents, constant beyond the ends. Prototype: `hermiteKeys(K, u)`.
std::array<double, 2> hermiteKeys(std::span<const HermiteKey> keys, double u);

} // namespace prkos::biped::detail
