#include "prkos/motion/animator/fixedStep.hpp"

namespace prkos::animator {

void StepBlend::keep(const platformer::Body& body) {
    previousPosition = body.position;
    previousVelocity = body.velocity;
    previousClimbPhase = body.climbPhase;
    previousDrawnBelow = body.drawnBelow;
}

math::Vec2 StepBlend::drawn(const platformer::Body& body) const {
    const math::Vec2 before{previousPosition.x, previousPosition.y + previousDrawnBelow};
    const math::Vec2 now{body.position.x, body.position.y + body.drawnBelow};
    return before + (now - before) * alpha;
}

void FixedStepLoop::reset(const platformer::Body& body) {
    accumulator_ = 0;
    jumpPending_ = aerialPending_ = false;
    blend_.keep(body);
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
        blend_.keep(body);
        intent.jumpPressed = jumpPending_;
        intent.aerialPressed = aerialPending_;
        platformer::step(body, step, intent, level, model, walkCycle);
        jumpPending_ = aerialPending_ = false; // an edge counts once
        accumulator_ -= step;
    }
    blend_.alpha = accumulator_ / step;
    const Input input{body,    blend_,     model, level.solid, frameSeconds, move, solidCellsPerUnit,
                      overlay, intent.walk};
    const Frame& frame = animator.update(input);
    takeClimbPhase(frame, body, blend_);
    return frame;
}

} // namespace prkos::animator
