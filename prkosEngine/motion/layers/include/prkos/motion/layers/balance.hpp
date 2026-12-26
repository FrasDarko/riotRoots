/// @file
/// @brief Has her work for her balance in a jump: the arms go up with it, round and out, the legs tread and
/// the trunk leans against them.
/// @details It is laid on a `Shape`, so it moves in the shape's own directions and any shape can be balanced.
/// Four things add up: a throw of the arms at the take-off; a round of the arms, one up while the other goes
/// down, wider the faster she falls; the arms opened and raised as she comes down; and what throws her off
/// balance, a change of her way in the air or the end of a turn, which the arms swing out and back from.
/// While she turns over or strikes little of it is left; from one wall to the next there is more of it than
/// anywhere else.
///
/// @code
///   layers::Balance balance;                                       // one per character
///   balance.step(rules, {.state = state, .risePerJump = rise, .alongPerRun = along, .seconds = dt});
///   balance.apply(rules, 1, shape);                                // before the shape is posed
/// @endcode
#pragma once
#include "prkos/motion/layers/shape.hpp"
#include "prkos/motion/layers/state.hpp"

namespace prkos::layers {

struct BalanceRules {
    double arms = 1, legs = 1, trunk = 1; ///< How much each moves.
    double roundSeconds = .56;            ///< Once round with the arms.
    double throws = 1;                    ///< How far the arms go up with a take-off off the ground.
    double opens = 1;                     ///< How far they open and rise as she comes down.
    double upsets = 1;   ///< How far a change of her way in the air or the end of a turn throws them.
    double falling = .5; ///< So much more of all of it at a jump's speed downwards.
    /// What is left turning over, just before a wall, and in a strike.
    double turning = .15, leaping = .3, striking = .3;
    // From one wall to the next she has nothing else to do:
    double betweenWalls = 1.6;   ///< so much of it all there is there,
    double treadsMore = 1.5;     ///< the legs tread so much more besides,
    double roundsQuicker = 1.45; ///< and it all goes so much faster.
    bool operator==(const BalanceRules&) const = default;
};

class Balance {
public:
    struct Moment {
        State state = State::Idle;
        double risePerJump = 0; ///< The speed upwards as a share of the jump's speed.
        double alongPerRun = 0; ///< The speed to the level's right as a share of the run's.
        bool toLeft = false;    ///< The shape faces the level's left.
        bool strikes = false;
        bool betweenWalls = false; ///< She is on her way from one wall to the one across,
        bool otherFirst = false;   ///< and the other arm and leg go first.
        double seconds = 0;        ///< Since the last moment.
    };
    void step(const BalanceRules& rules, const Moment& moment);
    /// @param weight How much of it is laid on the shape, 0..1.
    void apply(const BalanceRules& rules, double weight, Shape& shape) const;

private:
    double share_ = 0, legs_ = 0;     ///< How much there is of it all, and of the legs' part.
    double rounds_ = 0;               ///< Whole rounds of the arms since the take-off.
    double thrown_ = 1e9;             ///< Seconds since the arms were thrown up.
    double falls_ = 0;                ///< 0 going up, 1 at a jump's speed downwards.
    double tilt_ = 0, tiltSpeed_ = 0; ///< What threw her off balance: a spring's way, 1 about a round's.
    double along_ = 0;
    bool otherFirst_ = false;
    State state_ = State::Idle;
};

} // namespace prkos::layers
