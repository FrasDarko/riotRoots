/// @file
/// @brief The generators' pose that a batter's layered animation begins with: a run of theirs of its own.
/// @details A batter's own animator has a say in how she moves: up a slope the body's rhythm goes on from the
/// gait's. So nothing that is only drawn may reach it. This second run is told what is drawn - she lands on
/// the feet she is drawn on, turns to a wall at once and is out of a roll sooner - and has no swing, which
/// the layers lay on themselves. It follows the body's cues by itself and gives nothing back: with it and
/// without it she moves the same, step for step.
///
/// @code
///   play::BasePose base(rig, tunings);
///   // Once per visual sample. Only the last one advances the gameplay animator:
///   base.update(input, drawnLast, animation.spin.rollSeconds);
///   if (lastSample) animator.update(input);
///   base.follow(input.body);
///   const prkos::animator::Frame& ground = *base.frame();
/// @endcode
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"

namespace seedAndSprocket::play {

class BasePose {
public:
    /// @param rig,tunings Borrowed, as by `BipedAnimator`.
    /// @param seen The cues of her body that are over (`BipedAnimator::seenCues` of her own animator).
    BasePose(const prkos::biped::Body& rig, const prkos::animator::Tunings& tunings,
             prkos::animator::SeenCues seen)
        : animator_(rig, tunings) {
        animator_.skipCues(seen);
    }

    /// @param input What her own animator is updated with in this frame, and has not been yet. Only read.
    /// @param drawn The pose she was drawn in last; null when there is none to go on from.
    /// @param rollSeconds `Overlay::rollSeconds`.
    void update(const prkos::animator::Input& input, const prkos::biped::Solved* drawn, double rollSeconds);
    /// @param body After each sample, including after the gameplay animator has set its climb's phase.
    void follow(const prkos::platformer::Body& body) {
        ahead_ = climbPhase_ - body.climbPhase;
    }
    /// @return The last update's; null before the first.
    const prkos::animator::Frame* frame() const {
        return frame_;
    }

private:
    prkos::animator::BipedAnimator animator_;
    const prkos::animator::Frame* frame_ = nullptr;
    double climbPhase_ = 0;
    double ahead_ = 0; ///< How far its climb is ahead of the body's: they may begin on different feet.
};

} // namespace seedAndSprocket::play
