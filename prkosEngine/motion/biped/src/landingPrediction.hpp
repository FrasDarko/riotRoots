// When and where the collision box lands (private to prkos::biped). Ported from the prototype's
// src/actor/motion.js: predictLanding. Used by the air and the aerial.
#pragma once
#include "prkos/motion/biped/functionRef.hpp"

#include <optional>

namespace prkos::biped::detail {

/// @brief A box in flight: its bottom (x, y) moving with (vx, vy) under g (world units and seconds, y
/// down). Prototype: predictLanding's `inp`.
struct LandingQuery {
    double x = 0;
    double y = 0;
    double vx = 0;
    double vy = 0;
    double g = 0;                        ///< Gravity; no prediction unless > 0.
    double maxFall = 0;                  ///< The fastest fall; 0: none.
    double halfWidth = 8;                ///< The box's half width: the ground is probed at -hw, 0, +hw.
    std::optional<GroundQuery> ground{}; ///< No prediction without one.
    /// A vertical speed the physics sets itself (a jump's curve held): called with steps 0, 1, 2, ... of
    /// dt each, the path starting afresh at step 0; once it gives none, gravity takes over.
    std::optional<FunctionRef<std::optional<double>(int step, double dtSeconds)>> vyPath{};
};

struct PredictedLanding {
    double t = 0; ///< s from now.
    double x = 0;
    double y = 0; ///< The ground's height there.
};

/// @brief Steps the box at 120 Hz for up to 3 s until the ground under one of three points across it is
/// reached. @return None without ground or gravity, or when it does not land within 3 s.
std::optional<PredictedLanding> predictLanding(const LandingQuery& query);

} // namespace prkos::biped::detail
