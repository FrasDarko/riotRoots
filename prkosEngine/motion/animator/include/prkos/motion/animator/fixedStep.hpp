/// @file
/// @brief The fixed-step loop of one character: accumulate frame time, step the physics body at the
/// rules' fixed step, keep what the animation needs from before the last step, then animate.
/// @details A game with N characters makes N of these; nothing is static or global. It is what the
/// prototype's frame loop does for the player: `platformer::step` runs at `fixedStepSeconds` as often
/// as the frame's time asks, the jump and aerial edges count once (the first step of the frame), and the
/// animator draws the character between the last two steps (`StepBlend`).
///
/// @code
///   animator::FixedStepLoop loop;
///   platformer::Intent intent;
///   intent.move = 1;  intent.jumpPressed = jumpWentDown;       // edges: true for one frame
///   animator::Overlay overlay;  overlay.swing.held = swingKey;
///   const animator::Frame& frame = loop.advance(physicsBody, animator, level, model, frameSeconds, intent,
///   overlay); draw(frame.pose, frame.yawDeg);
/// @endcode
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"

namespace prkos::animator {

/// @brief The accumulator and the memory of one character's fixed-step loop.
class FixedStepLoop {
public:
    /// @brief Advance one drawn frame.
    /// @param body The character's physics body.
    /// @param animator The character's animator.
    /// @param level The solid and the bounds the body moves in; also the animation's ground probes.
    /// @param model The body's parameters and curves.
    /// @param frameSeconds Simulated seconds this frame (the caller clamps a long one and scales time).
    /// @param intent What is asked this frame; `jumpPressed` and `aerialPressed` are edges and are passed
    /// to the first step that follows (a frame too short for a step keeps them for the next).
    /// @param overlay The swing, look and style requests.
    /// @param solidCellsPerUnit See `Input::solidCellsPerUnit`.
    const Frame& advance(platformer::Body& body, BipedAnimator& animator, const platformer::Level& level,
                         const platformer::Model& model, double frameSeconds, platformer::Intent intent,
                         const Overlay& overlay = {}, int solidCellsPerUnit = 2);

    /// @return The blend the last frame was drawn with.
    const StepBlend& blend() const {
        return blend_;
    }

    /// @brief Forget the accumulated time and take the body's present state as the one before the last
    /// step (after the body was placed).
    void reset(const platformer::Body& body);

private:
    double accumulator_ = 0;
    bool jumpPending_ = false; // an edge asked for in a frame that had no step yet
    bool aerialPending_ = false;
    StepBlend blend_{};
};

} // namespace prkos::animator
