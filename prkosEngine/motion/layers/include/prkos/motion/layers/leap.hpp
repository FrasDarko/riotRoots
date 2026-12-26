/// @file
/// @brief The cat leap from one wall to the next, driven by how much of the way is behind her.
/// @details The progress is the distance from the wall she pushed off over the distance to the one her flight
/// is going to touch, taken anew after every fixed step: 0 at the one wall, 1 at the other, however far apart
/// they are and however she is steered. In the first part her legs are stretched out to the wall she left, in
/// the second all of her is stretched and goes half round about her own up axis, in the last her knees are up
/// and her feet reach for the next wall, which is behind her by then, as when she slides down it. (While she
/// strikes she does not turn, and they reach for it before her.) She does not turn over. From one leap to the
/// next the other arm and the other leg go first.
///
/// Without a wall ahead there is no leap: she is steered back or comes down before it, and flies as she does
/// after any jump. The same flight is a leap again as soon as there is one.
///
/// @code
///   layers::Leap leap;
///   // after every fixed step:
///   leap.step(rules, {.pushedOff = 1, .pushedX = 531, .x = 529, .wallX = 409}, dt);
///   if (leap.on()) {
///       const layers::Shape shape =
///           layers::leapShape(rules, shapes, {leap.progress(share), leap.turned(yawDeg), leap.other()});
///   }
/// @endcode
#pragma once
#include "prkos/motion/layers/shape.hpp"

#include <optional>

namespace prkos::layers {

struct LeapRules {
    double stretchFrom = .25; ///< From this share of the way on she is stretched out and turns round,
    double reachFrom = .65;   ///< and from this one on her feet reach for the next wall.
    double changes = .16;     ///< A change from one of the shapes to the next takes such a share of the way.
    /// No more progress in a second than this, when the wall ahead is suddenly another one.
    double fastestPerSecond = 14;
    bool operator==(const LeapRules&) const = default;
};

/// @brief What a leap is read from after a fixed step.
struct LeapInput {
    int pushedOff = 0;             ///< The side of the wall she jumped off in this step; 0 when she did not.
    double pushedX = 0;            ///< Where she was then, in the level,
    double x = 0;                  ///< and where she is.
    std::optional<double> wallX{}; ///< Where she will be once she touches the next wall, if one is ahead.
    bool holds = false;            ///< She stands, or slides down a wall: the way between two walls is over.
};

class Leap {
public:
    void step(const LeapRules& rules, const LeapInput& input, double seconds);
    /// @return The side of the wall she pushed off, until she holds on to something again; 0 without one.
    int from() const {
        return from_;
    }
    /// @return Whether there is a wall ahead, so that she leaps.
    bool on() const {
        return on_;
    }
    /// @return How much of the way is behind her, 0..1. @param share 0 before the last step, 1 after it.
    double progress(double share = 1) const {
        return before_ + (progress_ - before_) * share;
    }
    /// @return Whether the other arm and leg go first than in the leap before.
    bool other() const {
        return other_;
    }
    /// @return Which way she faces: away from the wall she left, and half a turn later from the next one.
    /// 0 the level's right, -180 its left.
    double yawDeg(const LeapRules& rules) const;
    /// @return The way she is turning to.
    double turnsToDeg(const LeapRules& rules) const;
    /// @return How much of the half turn is done when she faces a way, 0..1.
    double turned(double yawDeg) const;

private:
    int from_ = 0;
    double fromX_ = 0;
    double progress_ = 0, before_ = 0;
    bool on_ = false, other_ = true;
};

/// @brief Where in a leap she is drawn.
struct LeapMoment {
    double progress = 0; ///< How much of the way is behind her, 0..1,
    double turned = 1;   ///< how much of the half turn is done, 0..1,
    bool other = false;  ///< and whether the other arm and leg go first.
    bool operator==(const LeapMoment&) const = default;
};
/// @return How much of the half turn belongs to a progress, 0..1.
double leapTurn(const LeapRules& rules, double progress);
/// @return The shape of her body there.
Shape leapShape(const LeapRules& rules, const Shapes& shapes, const LeapMoment& moment);

} // namespace prkos::layers
