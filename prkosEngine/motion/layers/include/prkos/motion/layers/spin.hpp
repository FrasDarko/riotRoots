/// @file
/// @brief The one angle she is turned over by: cartwheel, salto and roll.
/// @details The angle is counted in the world, clockwise as it is seen, and only ever added to: whole turns
/// stay in it, nothing sets it back, and which way she faces is no part of it. A jump at a run asks for one
/// more turn the way she travels, a jump in the air for another. How fast she turns is worked out in every
/// step from what is left and from how long she still flies, so she lands on her feet; a landing in the
/// middle of a turn is rolled out on the ground. Steering the other way sends her back, or lets her finish
/// what is nearly done: the speed goes through zero, the angle never jumps.
///
/// @code
///   layers::Spin spin;
///   // every fixed step:
///   spin.step(rules, {.takeOff = layers::TakeOff::Run, .way = 1, .flightSeconds = flight.seconds()}, dt);
///   const double drawn = spin.angleDeg(share);       // between the last two steps
///   if (spin.leftDeg() > rules.shapeUntilDeg) { ... } // the open or the tucked shape
/// @endcode
#pragma once
#include <optional>

namespace prkos::layers {

struct SpinRules {
    double runShare = .45; ///< A jump turns her over at more than this share of the run's speed.
    double inFlight = .92; ///< The share of the flight a turn takes.
    double fastestDegPerSecond = 980;
    double followPerSecond = 26;  ///< How closely the speed follows what is wanted.
    double tuckBelowSeconds = .3; ///< A jump in the air with less flight left tucks and opens, no turn.
    double shapeUntilDeg = 45;    ///< The open and the tucked shape are held while more is left.
    double rollAboveDeg = 60;     ///< A landing with more left is rolled out.
    bool operator==(const SpinRules&) const = default;
};

/// @brief What left the ground, or began anew in the air, in this step.
enum class TakeOff {
    None,
    Jump,   ///< On the spot.
    Run,    ///< At a run, off a wall, or an aerial: an open turn.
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
    };
    std::optional<Roll> roll{};
};

class Spin {
public:
    void step(const SpinRules& rules, const SpinInput& input, double seconds);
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
    /// @return Whether she lands in the middle of a turn and rolls it out.
    bool rollsOut() const {
        return rollsOut_;
    }

private:
    void ask(const SpinRules& rules, const SpinInput& input);
    void turnOnce(const SpinInput& input);
    void steer(int way);
    void land(const SpinRules& rules);

    double angle_ = 0, before_ = 0, target_ = 0, speed_ = 0;
    double hopSeconds_ = 0;
    std::optional<double> rolled_; ///< How far the roll was in the last step.
    int way_ = 0;                  ///< Of the turn asked for last.
    bool tucked_ = false, rollsOut_ = false, touched_ = true;
};

} // namespace prkos::layers
