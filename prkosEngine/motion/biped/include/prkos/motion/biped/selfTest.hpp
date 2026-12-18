/// @file
/// @brief Checks a biped runs on itself: proportions against the measurements it was built from,
/// handedness, mirror symmetry, joint limits, mass.
/// @details They are cheap, need no fixture and say in words what holds, so a tool can list them next
/// to the body it is showing and a test can require them all.
///
/// @code
///   for (const prkos::biped::SelfTestResult& t : prkos::biped::selfTest()) {
///       std::printf("%s %s  %s\n", t.ok ? "ok  " : "FAIL", t.name.c_str(), t.info.c_str());
///   }
/// @endcode
#pragma once
#include <string>
#include <vector>

namespace prkos::biped {

/// @brief One check: what was checked, whether it holds, and the measured values.
struct SelfTestResult {
    std::string name;
    bool ok = false;
    std::string info;
};

/// @brief The checks of the measured body and its forward kinematics.
std::vector<SelfTestResult> selfTestBody();

/// @brief Every self test of the biped module.
std::vector<SelfTestResult> selfTest();

} // namespace prkos::biped
