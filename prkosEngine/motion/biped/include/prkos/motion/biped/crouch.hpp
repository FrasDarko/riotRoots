/// @file
/// @brief The crouch's shape at its depth: what `idle` and the gait lean, lower and bend when crouched.
/// @details `Tuning::crouch` describes a crouch of depth 1; its `depth` (the game's crouch height sets
/// it) scales the trunk's lean, the pelvis's drop, the foot ahead, the elbows and the ankle's
/// dorsiflexion together. The arms' share of the lean, the step width and the stride stay as they are.
///
/// @code
///   using namespace prkos::biped;
///   Tuning tuning;
///   tuning.crouch.depth = 0.8;                        // a shallower crouch
///   Tuning::Crouch shape = crouchShape(tuning);       // shape.drop == 0.8 * tuning.crouch.drop
/// @endcode
#pragma once
#include "prkos/motion/biped/tuning.hpp"

namespace prkos::biped {

/// @brief `tuning.crouch` with its lean, drop, ahead, elbow and dfMax scaled by its depth.
Tuning::Crouch crouchShape(const Tuning& tuning);

} // namespace prkos::biped
