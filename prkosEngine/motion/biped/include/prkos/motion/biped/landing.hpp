/// @file
/// @brief The landing: how deep the legs take an impact and how the body recovers.
/// @details The impact speed maps to the real drop height with the same fall time (h = 4.905 (v / g)^2 m:
/// the game's full jump is a 0.53 m drop); the peak knee flexion and the time to it follow measured
/// landings from that height (`Tuning::land`: step-offs of 0.22-0.44 m, female drops of 0.31-0.53 m, soft
/// landings from 0.6 m, parkour squats from 0.9-2.7 m). Landing into a run the body goes on over the
/// leading leg, so the dip is smaller. `landing` once at the contact; `landAt` each frame after it gives the
/// absorption for `idle` or `gait` (`IdleInput::brake`, `GaitInput::brake`), the same shape as a stop's.
///
/// @code
///   using namespace prkos::biped;
///   Landing impact = landing(tuning, vyAtContact, g, runShare);       // once, at the contact
///   std::optional<Absorption> dip = landAt(tuning, secondsSinceContact, impact);
///   GaitInput input;
///   input.brake = dip;                                                // none once it is over
/// @endcode
#pragma once

#include "prkos/motion/biped/brake.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <optional>

namespace prkos::biped {

/// @brief An impact as the legs take it. Prototype: `landing(vy, g, run)`'s `{ h, knee, kneeFull, tp, drop }`
/// and the overrides `landAt` reads (`rec`, `back`, `lean`: a roll's rise uses them).
struct Landing {
    double heightM = 0;                      ///< The equivalent drop height.
    double kneeDeg = 0;                      ///< The peak knee flexion, less landing into a run.
    double kneeFullDeg = 0;                  ///< The peak knee flexion standing.
    double peakSeconds = 0;                  ///< Contact -> deepest.
    double dropCm = 0;                       ///< The pelvis's drop at the deepest.
    std::optional<double> recoverySeconds{}; ///< Unset or 0: `Tuning::land.rec`.
    std::optional<double> backCm{};          ///< Unset: `Tuning::land.back` x the drop.
    std::optional<double> leanDeg{};         ///< Unset: `Tuning::land.lean` x the knee flexion.
};

/// @brief The impact of a landing at vertical speed `vy` (units/s, down +) under gravity `g`; `run` 0..1:
/// how much of it goes on into a run.
Landing landing(const Tuning& tuning, double vy, double g, double run = 0);

/// @brief The absorption `tSeconds` after the contact: a critically damped dip to the deepest point, then
/// a smooth recovery. @return None once it is over.
std::optional<Absorption> landAt(const Tuning& tuning, double tSeconds, const Landing& impact);

} // namespace prkos::biped
