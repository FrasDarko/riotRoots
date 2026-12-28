/// @file
/// @brief The state of a platformer character's body: a box in a level, and everything its rules
/// remember from step to step.
/// @details `Body` is plain data. The game steps it (step.hpp), an animation reads it, and a copy of it
/// can be stepped ahead to predict where the character will be. Positions are game units (1 unit = 4 cm),
/// x to the right, y downwards; speeds units/s; times seconds; sides and directions +1 (right) or -1.
///
/// What an animation reads is marked "for the animation". It writes nothing here: a cue is a count that has
/// changed, so any number of animations can follow one body. Only the caller sets `Body::climbPhase`, when
/// the animation in charge begins a climb (see step.hpp).
///
/// @code
///   prkos::platformer::Body body;
///   prkos::platformer::place(body, model.params, level, {60, 559});
///   prkos::platformer::Body ahead = body;                       // a copy to predict with
///   for (int i = 0; i < 24; ++i) { prkos::platformer::step(ahead, dt, intent, level, model, walkCycle); }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/platformer/jumpCurve.hpp"
#include "prkos/motion/platformer/speedCurve.hpp"

#include <optional>

namespace prkos::platformer {

/// @brief Steep ground being climbed.
struct ClimbContact {
    int side = 1; ///< +1: the slope rises to the right.
    /// The angle of the ground under the box's middle, evened out over a stride (as the drawn body rides on
    /// it): it grows from the slope's foot on and falls over its top, degrees.
    double angleDeg = 0;
    /// At the slope's top, with nothing asked: she finishes the climb, onto the top. (The box already rests
    /// on the edge there, but she is still under it.)
    bool finishes = false;
};

/// @brief Steep ground being slid down.
struct SlideContact {
    int side = 1;          ///< +1: the ground falls to the right.
    double angleDeg = 0;   ///< The steeper of the fall under the box and ahead of it, degrees.
    double speedAlong = 0; ///< The speed along the slope, units/s (0 until the first step of the slide).
};

/// @brief An aerial (a ballistic flip with no control in the air) that has just started.
struct AerialStart {
    int direction = 1;     ///< The way it travels.
    bool backward = false; ///< Off a wall: backward, away from it, turning to face the way it flies.
    /// Off a wall: the time until the flight has a wall beside it across, s; nothing when it lands first
    /// or meets none within `Params::wallAheadSeconds`.
    std::optional<double> wallSeconds;
};

/// @brief A reachable lip, the box where it caught and where it will stand on top.
struct Ledge {
    math::Vec2 edge, from, stand;
    int side = 1;
    double elapsed = 0;
    double duration = 0;
};

/// @brief A character's body between two steps.
struct Body {
    // ---- where it is
    /// The bottom centre of the box. For the animation.
    math::Vec2 position;
    /// How far under the box's bottom she is drawn, units. The box stands on a slope by one corner and moves
    /// up a step in one go; she stands on the ground under her middle and goes up evenly. For the animation.
    double drawnBelow = 0;
    /// What is left of the ground's last jump in `drawnBelow`, and its rate: it fades like a spring.
    double drawnLag = 0;
    double drawnLagSpeed = 0; ///< See `drawnLag`.
    /// For the animation.
    math::Vec2 velocity;
    /// The way the character faces: the last move asked for, or away from the wall after a wall jump.
    /// For the animation.
    int facing = 1;
    /// While something holds the facing (`Intent::holdFacing`): the way it will be when that ends.
    std::optional<int> facingAfter;
    /// The box stood on ground at the end of the last step. For the animation.
    bool onGround = false;

    // ---- jumping
    /// Jumps made since the ground: 0 on it, 1 after a jump (and for a body placed in the air), 2 after
    /// a double jump or an aerial. A change to 2 in the air is the double jump's cue for the animation.
    int jumpsMade = 1;
    /// Time left in which a jump still counts as from the ground, s.
    double coyoteSeconds = 0;
    /// Time left in which the jump asked for still waits for the ground, s.
    double jumpBufferSeconds = 0;
    /// The jump or double jump whose curve drives the vertical speed; nothing in a ballistic flight. For
    /// the animation's landing prediction: step a copy with `JumpCurves::verticalSpeed`.
    std::optional<JumpState> jump;

    // ---- the wall
    /// The side a wall touches the box in the air (0: none), the side pressed tried first: it can be slid
    /// down.
    int wall = 0;
    /// The side a wall stands within a jump's reach in the air (0: none), the nearer one: it can be jumped
    /// off, touched or not.
    int wallInReach = 0;
    /// The side of the last wall beside it: a wall jump pushes off away from this.
    int lastWallSide = 0;
    /// Time left in which a jump still pushes off the last wall, s.
    double wallCoyoteSeconds = 0;
    /// Sliding down the wall: beside it, pressing toward it, moving down; it faces away from the wall. For
    /// the animation.
    bool wallSliding = false;
    /// The side of the wall the last wall jump pushed off (0: none since the ground or the wall across).
    int wallJumpSide = 0;
    /// Jumps made off that wall in a row: each reaches less high (`Params::wallJumpSecondKeeps`).
    int wallJumpsInRow = 0;
    /// Time left until the input has its whole hold again after a wall jump, s.
    double wallBackSeconds = 0;
    /// Wall jumps made so far: a change is the wall jump's cue for the animation.
    int wallJumpCount = 0;

    /// The fixed-step pull-up, including the hand target for the animation.
    std::optional<Ledge> ledge;
    /// After letting go, do not catch the same side again until a landing or the next ascent.
    int releasedLedgeSide = 0;

    // ---- steep ground: the climb
    /// The slope being climbed, if any. For the animation (which faces up it while this is set).
    std::optional<ClimbContact> climb;
    /// The ground ahead is steeper than the climb allows: a wall, no step up into it, and a climb that
    /// comes to it stops there and holds on.
    bool steepWallAhead = false;
    /// The climb's base speed along the slope, units/s: what the limbs' rhythm multiplies. Nothing off
    /// a climb.
    std::optional<double> climbBaseSpeed;
    /// The limbs' clock: the climb cycle's phase, in cycles (it runs on; its fraction is the phase). An
    /// animation that hands a gait's phase over to the climb sets it. For the animation.
    double climbPhase = 0;
    /// How much of a climb the motion is, 0 (the gait, where the ground under the character is nearly
    /// level: a slope's foot and top) to 1 (the climb's own rhythm, from 30 degrees on). For the animation.
    double climbShare = 0;

    // ---- steep ground: the slide
    /// The slope being slid down, if any. For the animation (which faces down it while this is set).
    std::optional<SlideContact> slide;
    /// The horizontal speed the slide started with, units/s: its cap is no lower.
    double slideEntrySpeed = 0;
    /// In the air after leaving ground that fell away at speed: the horizontal speed is kept.
    bool slopeFlight = false;
    /// The body has left ground that fell away at speed, for the `slopeLeaveCount`th time: a change of the
    /// count is the cue for the animation (it tucks into a roll). Catching a ledge takes the cue back.
    bool leftSlopeAtSpeed = false;
    int slopeLeaveCount = 0; ///< See `leftSlopeAtSpeed`.
    /// The speed the box has been going down with along the ground, smoothed over 0.03 s, units/s.
    double groundDescentSpeed = 0;

    // ---- crouching
    /// A crouch is asked for and possible this step (on the ground, not on steep ground, not in an
    /// aerial).
    bool crouchAsked = false;
    /// The box is the crouched one. For the animation.
    bool crouching = false;

    // ---- the aerial
    /// Time left in which the aerial asked for still waits for the ground, s.
    double aerialBufferSeconds = 0;
    /// The direction of the aerial under way (0: none); the speed along is kept until the landing.
    int aerialDirection = 0;
    /// How the last aerial started (asked for, or by a wall jump), the `aerialCount`th: a change of the count
    /// is the cue for the animation. Catching a ledge takes the cue back.
    std::optional<AerialStart> aerialStarted;
    int aerialCount = 0; ///< See `aerialStarted`.

    // ---- for a tuning tool
    /// Where the last step on level ground left the speed on its curve: the speed editor's live point.
    SpeedPoint groundSpeedPoint;
};

} // namespace prkos::platformer
