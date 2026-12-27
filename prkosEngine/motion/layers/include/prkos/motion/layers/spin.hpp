/// @file
/// @brief The one angle she is turned over by: cartwheel, salto and roll.
/// @details The angle is counted in the world, clockwise as it is seen, and only ever added to: whole turns
/// stay in it, nothing sets it back, and which way she faces is no part of it. A jump in the air asks for one
/// more turn the way she travels, if she flies long enough for it. One off the ground or a wall does not turn
/// her, and ends what is left of a turn: to the nearest upright, whichever way that is, and quickly. A turn
/// is short: it takes the time it has in the rules, speeds up and slows down evenly, and the rest of the
/// flight she is upright. Where she flies no longer than that it is as much faster, so she lands on her feet;
/// a landing in the middle of a turn is rolled out on the ground. Steering the other way sends her back, or
/// lets her finish what is nearly done: the speed goes through zero, the angle never jumps.
///
/// @code
///   layers::Spin spin;
///   // every fixed step:
///   spin.step(rules, {.takeOff = layers::TakeOff::Double, .way = 1, .flightSeconds = flight.seconds()}, dt);
///   const double drawn = spin.angleDeg(share);       // between the last two steps
///   if (spin.leftDeg() > rules.shapeUntilDeg) { ... } // the open or the tucked shape
/// @endcode
#pragma once
#include <algorithm>
#include <optional>

namespace prkos::layers {

struct SpinRules {
    double openSeconds = .44;                        ///< An open turn takes this long,
    double tuckedSeconds = .39;                      ///< a tucked one this,
    double inFlight = .92;                           ///< and neither more than this share of the flight.
    double fastestOpen = 1000, fastestTucked = 1150; ///< Degrees in a second: stretched out she is slower.
    double leftSeconds = .1; ///< What is left of a turn when she jumps off ground or wall is over by then.
    double tucksBelowSeconds = .36; ///< An open turn with less flight than this is a tucked one.
    double changePerSecond = 22000; ///< In the air she speeds up and slows down by so much, degrees/s².
    double followPerSecond = 26;    ///< On the ground: how closely the speed follows what is wanted.
    double tuckBelowSeconds = .35;  ///< Without more flight than this there is no turn: she tucks and opens.
    double shapeUntilDeg = 45;      ///< The open and the tucked shape are held while more is left.
    double rollAboveDeg = 60;       ///< A landing with more left is rolled out.
    double rollSeconds = .32;       ///< The controller's roll out of a fall takes this long.
    /// @return Degrees in a second: it sets out from the landing, and is over in its time all the same.
    double fastestRoll() const {
        return 1.5 * 360 / std::max(rollSeconds, .05);
    }
    bool operator==(const SpinRules&) const = default;
};

/// @brief What left the ground, or began anew in the air, in this step.
enum class TakeOff {
    None,
    Jump,   ///< Off the ground: no turn, and an end to the one she is in.
    Wall,   ///< Off a wall: the same.
    Aerial, ///< An open turn.
    Double, ///< In the air: a tucked turn.
};

struct SpinInput {
    TakeOff takeOff = TakeOff::None;
    int way = 0;              ///< The way she travels: 1 right, -1 left, 0 hardly at all.
    bool facesLeft = false;   ///< The way a turn goes when she does not travel.
    double flightSeconds = 0; ///< Until she touches something: 0 on the ground and on a wall.
    /// The controller's roll, while there is one.
    struct Roll {
        double share = 0; ///< How much of it is over, 0..1.
        double secondsLeft = 0;
        bool outOfFall = false; ///< It may go as fast as `SpinRules::fastestRoll`.
    };
    std::optional<Roll> roll{};
};

class Spin {
public:
    void step(const SpinRules& rules, const SpinInput& input, double seconds);
    /// @brief End a turn at the nearer upright on a push-off or a ledge catch.
    void finishTurn(const SpinRules& rules);
    /// @brief She is put somewhere else: upright, at rest.
    void reset() {
        *this = {};
    }

    /// @param share 0 before the last step, 1 after it.
    double angleDeg(double share = 1) const {
        return before_ + (angle_ - before_) * share;
    }
    double speedDegPerSecond() const {
        return speed_;
    }
    /// @return The angle so long after the last step, if nothing else is asked for until then.
    double aheadDeg(const SpinRules& rules, double seconds, double stepSeconds) const;
    /// @return How far she still is from the end of what she turns, degrees, without a sign.
    double leftDeg() const;
    /// @return Whether the turn in the air is a tucked one.
    bool tucked() const {
        return tucked_;
    }
    /// @return Whether a jump in the air has her tuck without turning.
    bool hopping() const {
        return hopSeconds_ > 0;
    }
    /// @return Whether she jumped off the ground or a wall in the middle of a turn and is ending it.
    bool endsQuickly() const {
        return quickSeconds_ > 0;
    }
    /// @return Whether she lands in the middle of a turn and rolls it out.
    bool rollsOut() const {
        return rollsOut_;
    }

private:
    void ask(const SpinRules& rules, const SpinInput& input);
    void turnOnce(const SpinInput& input, double seconds);
    double inTheAir(const SpinRules& rules, double flightSeconds, double seconds) const;
    void steer(const SpinRules& rules, int way);
    double takes(const SpinRules& rules) const {
        return tucked_ ? rules.tuckedSeconds : rules.openSeconds;
    }
    double fastest(const SpinRules& rules) const {
        return tucked_ ? rules.fastestTucked : rules.fastestOpen;
    }
    void land(const SpinRules& rules);
    void endQuickly(double seconds);

    double angle_ = 0, before_ = 0, target_ = 0, speed_ = 0;
    double hopSeconds_ = 0;
    double seconds_ = 0;      ///< What is left of a turn has so long,
    double quickSeconds_ = 0; ///< and after a jump off ground or wall no more than this.
    SpinInput last_{};
    std::optional<double> rolled_; ///< How far the roll was in the last step.
    int way_ = 0;                  ///< Of the turn asked for last.
    bool tucked_ = false, rollsOut_ = false, touched_ = true;
};

} // namespace prkos::layers
