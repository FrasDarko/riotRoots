#include "prkos/motion/animator/fixedStep.hpp"

namespace prkos::animator {

void FixedStepLoop::reset(const platformer::Body& body) {
    accumulator_ = 0;
    jumpPending_ = aerialPending_ = false;
    blend_.previousPosition = body.position;
    blend_.previousVelocity = body.velocity;
    blend_.previousClimbPhase = body.climbPhase;
    blend_.alpha = 0;
}

const Frame& FixedStepLoop::advance(platformer::Body& body, BipedAnimator& animator,
                                    const platformer::Level& level, const platformer::Model& model,
                                    double frameSeconds, platformer::Intent intent, const Overlay& overlay,
                                    int solidCellsPerUnit) {
    const auto walkCycle = [&](double metresPerSecond) { return animator.walkCycle(metresPerSecond); };
    const int move = intent.move;
    jumpPending_ = jumpPending_ || intent.jumpPressed;
    aerialPending_ = aerialPending_ || intent.aerialPressed;
    accumulator_ += frameSeconds;
    const double step = platformer::fixedStepSeconds;
    while (accumulator_ >= step) {
        blend_.previousPosition = body.position;
        blend_.previousVelocity = body.velocity;
        blend_.previousClimbPhase = body.climbPhase;
        intent.jumpPressed = jumpPending_;
        intent.aerialPressed = aerialPending_;
        platformer::step(body, step, intent, level, model, walkCycle);
        jumpPending_ = aerialPending_ = false; // an edge counts once
        accumulator_ -= step;
    }
    blend_.alpha = accumulator_ / step;
    Input input{body,    blend_,     model, level.solid, frameSeconds, move, solidCellsPerUnit,
                overlay, intent.walk};
    return animator.update(input);
}

} // namespace prkos::animator
