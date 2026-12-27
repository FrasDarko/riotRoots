/// @file
/// @brief What she is doing, as the layers tell it apart: which shape her body takes and when it changes.
/// @code
///   layers::State state = layers::stateOf(rules, {.move = frame.move, .risePerJump = .8});
/// @endcode
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"

#include <cstddef>
#include <string_view>

namespace prkos::layers {

enum class State {
    Idle,
    Run,     ///< Walk and run.
    Slope,   ///< Climbing up or sliding down steep ground.
    Wall,    ///< Sliding down a wall.
    Roll,    ///< Over the shoulder on the ground: the controller's, or what is left of a turn in the air.
    Landing, ///< On the ground, before the generators stand or run again.
    PushOff, ///< Just off a wall.
    Leap,    ///< Onto a wall: just before it (see leap.hpp).
    Cartwheel,
    Tuck, ///< A salto.
    Over, ///< Hopping over somebody: the generators' pose.
    Rise,
    Middle,
    Reach,
    Ledge, ///< Catch the lip and bring a foot onto the platform.
};
inline constexpr std::size_t stateCount = 15;
/// @return What a tool calls it ("Sliding down a wall").
std::string_view labelOf(State state);

/// @brief When the shape in the air changes.
struct AirRules {
    double riseAbove = .45;     ///< Going up: faster than this share of the jump's speed.
    double reachBelow = -.35;   ///< Coming down: below this share.
    double pushOffSeconds = .1; ///< How long the shape of pushing off a wall is held.
    /// How far a shape goes toward the next one while it is held, by the vertical speed: nothing in the air
    /// is ever quite still.
    double drift = .35;
    bool operator==(const AirRules&) const = default;
};

/// @brief What the state is read from.
struct StateInput {
    animator::Move move = animator::Move::Idle;
    double risePerJump = 0;    ///< The speed upwards as a share of the jump's speed.
    double sincePushOff = 1e9; ///< Seconds since the last jump off a wall.
    bool onGround = false;
    bool ledge = false;    ///< Pulling up to the top of a ledge.
    bool over = false;     ///< She hops over somebody.
    bool leaping = false;  ///< She is about to come to a wall.
    bool turning = false;  ///< There is enough left of a turn to hold its shape.
    bool tucked = false;   ///< The turn is a salto, or she tucks without one.
    bool rollsOut = false; ///< She landed in the middle of a turn.
    State before = State::Idle;
};
State stateOf(const AirRules& rules, const StateInput& input);

/// @return How far her vertical speed has gone through the range of a state in the air, 0..1.
double through(const AirRules& rules, State state, double risePerJump);

/// @return Whether the state is one in the air.
constexpr bool inAir(State state) {
    return state >= State::PushOff;
}

} // namespace prkos::layers
