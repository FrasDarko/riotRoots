/// @file
/// @brief The Rig page's self tests: the body's own checks (`biped::selfTest`) and the motion-quality
/// measures of the gait over the five synthetic terrains.
/// @details The body's checks take microseconds and run at once. The quality measures run the gait through
/// a speed ramp (0.3 -> 8 m/s at 6 m/s^2, a second's cruise, braking back) on each terrain at 120 Hz - a
/// fraction of a second for all five, for a worker thread (`std::async`), never the frame loop. They are
/// measurements, as the prototype's quality module reports them (drift of a planted pivot, soles in the
/// ground, a planted pivot above it, pops, IK misses, the pelvis's smoothness): no threshold is defined
/// for a whole speed ramp, so they are listed, not passed or failed.
///
/// @code
///   std::vector<puppetworks::Check> checks = puppetworks::bodyChecks();
///   auto quality = std::async(std::launch::async, [&] { return puppetworks::qualityChecks(body, tuning); });
///   // later: checks.insert(checks.end(), ...quality.get())
/// @endcode
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <string>
#include <vector>

namespace puppetworks {

/// @brief One check: what holds, whether it does, and the measured values; or a measurement only.
struct Check {
    std::string name;
    bool ok = false;
    std::string info;
    bool measure = false; ///< A measurement with no threshold: `ok` is not read.
};

/// @return `biped::selfTest()`: proportions, handedness, symmetry, limits, mass.
std::vector<Check> bodyChecks();

/// @return One measurement per terrain (flat, steps, slopes, bumps, gaps).
std::vector<Check> qualityChecks(const prkos::biped::Body& body, const prkos::biped::Tuning& tuning);

} // namespace puppetworks
