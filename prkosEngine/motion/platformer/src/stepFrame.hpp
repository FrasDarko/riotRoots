// Private to prkos::platformer: what one fixed step works with besides the body.
#pragma once
#include "prkos/motion/platformer/step.hpp"

namespace prkos::platformer::detail {

struct Frame {
    double dt;
    const Intent& intent;
    const Level& level;
    collision::SolidQuery solid;
    const Model& model;
    const Params& PL;
    WalkCycleQuery walkCycle;
    int dir; // the move asked: -1, 0, +1
};

} // namespace prkos::platformer::detail
