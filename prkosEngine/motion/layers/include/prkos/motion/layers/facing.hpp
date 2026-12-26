/// @file
/// @brief The way she faces: a turn about her own up axis, apart from the turn over.
/// @code
///   layers::Facing facing;
///   facing.step(rules, targetDeg, dt);              // every fixed step: 0 right, -180 left
///   const double yaw = facing.yawDeg(share);        // between the last two steps
/// @endcode
#pragma once

namespace prkos::layers {

struct FacingRules {
    double fastestDegPerSecond = 1900; ///< Half a turn takes about a tenth of a second.
    bool operator==(const FacingRules&) const = default;
};

class Facing {
public:
    void step(const FacingRules& rules, double targetDeg, double seconds);
    void reset(double yawDeg) {
        yaw_ = before_ = yawDeg;
        speed_ = 0;
    }
    /// @param share 0 before the last step, 1 after it.
    double yawDeg(double share = 1) const {
        return before_ + (yaw_ - before_) * share;
    }

private:
    double yaw_ = 0, before_ = 0, speed_ = 0;
};

} // namespace prkos::layers
