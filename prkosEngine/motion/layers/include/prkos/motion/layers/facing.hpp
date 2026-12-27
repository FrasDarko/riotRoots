/// @file
/// @brief The way she faces: a turn about her own up axis, apart from the turn over, and how far she is
/// turned toward the viewer besides.
/// @code
///   layers::Facing facing;
///   facing.step(rules.fastestDegPerSecond, targetDeg, dt);  // every fixed step: 0 right, -180 left
///   const double yaw = facing.yawDeg(share);        // between the last two steps
///   layers::Facing aside;                           // the same for the turn toward the viewer
///   aside.step(rules.asideDegPerSecond, layers::asideOf(rules, layers::State::Cartwheel), dt);
/// @endcode
#pragma once
#include "prkos/motion/layers/state.hpp"

namespace prkos::layers {

struct FacingRules {
    double fastestDegPerSecond = 1900; ///< Half a turn takes about a tenth of a second.
    double asideDegPerSecond = 600;    ///< The turn toward the viewer: legs stretched out go round with it.
    // How far she is turned toward the viewer, degrees: no limb hides another.
    double ground = 25, air = 25, cartwheel = 90, tuck = 10, wall = 30;
    double head = 40; ///< The head goes no further: she looks where she goes.
    bool operator==(const FacingRules&) const = default;
};

/// @return How far she is turned toward the viewer in a state.
double asideOf(const FacingRules& rules, State state);

class Facing {
public:
    void step(double fastestDegPerSecond, double targetDeg, double seconds);
    /// @brief One step along a way given from outside, no faster than she may turn. @param toDeg Its end.
    void follow(double fastestDegPerSecond, double yawDeg, double toDeg, double seconds);
    void reset(double yawDeg) {
        yaw_ = before_ = target_ = yawDeg;
        speed_ = 0;
    }
    /// @param share 0 before the last step, 1 after it.
    double yawDeg(double share = 1) const {
        return before_ + (yaw_ - before_) * share;
    }

    /// @return The way it is turning to.
    double targetDeg() const {
        return target_;
    }

private:
    double target_ = 0;
    double yaw_ = 0, before_ = 0, speed_ = 0;
};

} // namespace prkos::layers
