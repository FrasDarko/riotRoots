/// @file
/// @brief The stop: how the body absorbs a halt from speed - the pelvis drops and moves back, the trunk
/// leans back, then all of it recovers.
/// @details The platformer stops in about 0.1 s, no time for braking steps, so the body takes the stop
/// instead (`Tuning::brake`). `brakeAt` gives the absorption at a time after the stop; the caller passes it
/// to `idle` (`IdleInput::brake`) or the gait each frame until it is over. A landing's dip has the same
/// shape (`Absorption`).
///
/// @code
///   using namespace prkos::biped;
///   Tuning tuning;
///   std::optional<Absorption> dip = brakeAt(tuning, secondsSinceStop, speedAtStopMs);
///   IdleInput input;
///   input.brake = dip;                       // none once it is over
/// @endcode
#pragma once
#include "prkos/motion/biped/tuning.hpp"

#include <optional>

namespace prkos::biped {

/// @brief How the body takes an impact: the pelvis lowered and moved back, the trunk leaned.
struct Absorption {
    double dropCm = 0;  ///< The pelvis this much lower.
    double backCm = 0;  ///< The pelvis this much behind the feet (against the way she faces).
    double leanDeg = 0; ///< The trunk's lean, + forward.
};

/// @brief The stop's absorption `tSeconds` after a stop from `speedMs` (m/s).
/// @return None below `tuning.brake.vFrom` and once it is over (after `tuning.brake.end`).
std::optional<Absorption> brakeAt(const Tuning& tuning, double tSeconds, double speedMs);

} // namespace prkos::biped
