/// @file
/// @brief Keeps a body alive: no part of it is ever quite still.
/// @details Over whatever pose she has every joint goes slowly round a small way of its own, none in step
/// with another. On her feet that is a sway and a breath, in the air arms and legs feel for their balance,
/// and sliding down a wall she steadies herself all the time: the trunk rocks, the arms work against it, and
/// feet and hand slip and take hold again.
///
/// What stands on the ground does not slide for it: only the heel lifts a little as the weight goes from one
/// foot to the other. `shifts` says how far a limb's hold is to be from where the generators have it.
///
/// @code
///   layers::Alive alive;                                          // one per character
///   alive.step(rules, {.state = state, .seconds = dt});
///   alive.apply(rules, 1, pose);                                  // before the transition
///   contacts.apply(..., {.shifts = alive.shifts(rules, wallSide, 1)});
/// @endcode
#pragma once
#include "prkos/motion/layers/contacts.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/state.hpp"

#include <array>

namespace prkos::layers {

struct AliveRules {
    double ground = 1, air = 1, wall = 1; ///< How much she moves, by where she is.
    double groundSeconds = 3.4;           ///< Once there and back: on her feet,
    double airSeconds = .8;               ///< in the air,
    double wallSeconds = .55;             ///< and down a wall.
    double running = .5;                  ///< How much of it is left while the generators move her anyway,
    double turning = .6;                  ///< while she turns over,
    double striking = .4;                 ///< and in a strike.
    double heelDeg = 3;                   ///< How far the heel lifts of a foot that has little to carry.
    double slipCm = 12; ///< How far feet and hand slip on a wall before they take hold again.
    bool operator==(const AliveRules&) const = default;
};

class Alive {
public:
    struct Moment {
        State state = State::Idle;
        bool strikes = false;
        double seconds = 0; ///< Since the last moment.
    };
    void step(const AliveRules& rules, const Moment& moment);
    /// @param weight How much of it is laid on the pose, 0..1.
    void apply(const AliveRules& rules, double weight, NeutralPose& pose) const;
    /// @param awayFromWall +1 when the wall is on the level's left, -1 on its right.
    /// @return What each limb that holds is to be off its place.
    std::array<Contacts::Shift, Contacts::limbCount> shifts(const AliveRules& rules, double awayFromWall,
                                                            double weight) const;

private:
    /// By where she is.
    struct Kinds {
        double ground = 0, air = 0, wall = 0;
    };
    Kinds shares_{}; ///< How much of each there is.
    Kinds phases_{}; ///< Whole turns, going on all the time; every joint goes at a pace of its own.
    double heels_ = 0, slips_ = 0;
    bool seen_ = false;
};

} // namespace prkos::layers
