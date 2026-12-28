#include "play/basePose.hpp"

namespace seedAndSprocket::play {

void BasePose::update(const prkos::animator::Input& input, const prkos::biped::Solved* drawn,
                      double rollSeconds) {
    prkos::platformer::Body body = input.body;
    prkos::animator::StepBlend blend = input.blend;
    body.climbPhase += ahead_;
    blend.previousClimbPhase += ahead_;
    prkos::animator::Overlay overlay = input.overlay;
    overlay.swing = {};
    overlay.swingAimHelp.reset();
    overlay.strikeFrameWanted = false;
    overlay.supportWanted = true;
    overlay.bracedSlide = true;
    overlay.drawn = drawn;
    overlay.rollSeconds = rollSeconds;
    frame_ = &animator_.update({body, blend, input.model, input.solid, input.dtSeconds, input.move,
                                input.solidCellsPerUnit, overlay, input.walk});
    climbPhase_ = frame_->climbBegins ? frame_->climbBegins->now : body.climbPhase;
}

} // namespace seedAndSprocket::play
