/// @file
/// @brief Onto a wall: how near she is to the one she will hold on to, out of any jump and off another wall.
/// @details For the last moments before her box touches a wall that she is going to slide down she leaps onto
/// it: she goes half round about her own up axis, her knees come up and her feet reach for the wall, which is
/// behind her by then, and so does the arm that is on it when she slides down it - the free one on a wall to
/// the right, the bat's on one to the left. So nothing is left to turn once she is there. (While she strikes
/// she does not turn, and they reach for it before her.) How near she is comes from her flight as it is
/// foreseen after every fixed step, however she is steered; when there is no wall ahead any more, the leap is
/// over and she flies as after any jump.
///
/// Off another wall the one across counts, whether she will hold on to it or only push off it again, and the
/// first third of the way is not touched, however short it is: her legs belong to the wall she leaves.
/// From one of these leaps to the next the other leg goes first, and on the way the other arm.
///
/// @code
///   layers::Leap leap;
///   // after every fixed step:
///   leap.step(rules, {.onto = layers::LeapInput::Onto{.side = 1, .seconds = .1}}, dt);
///   if (leap.on()) {
///       const double yaw = leap.yawDeg(yawNow);
///       const layers::Shape shape = layers::leapShape(shapes, {leap.turned(yaw), leap.side(),
///       leap.other()});
///   }
/// @endcode
#pragma once
#include "prkos/motion/layers/shape.hpp"

#include <optional>

namespace prkos::layers {

struct LeapRules {
    double seconds = .16;     ///< So long before the wall she begins to turn and to reach for it,
    double doneBefore = .015; ///< and so long before it she has turned.
    /// With her back to the wall already she stays so when she is there within this time.
    double keepsSeconds = .45;
    /// No more progress in a second than this, when a wall is suddenly there or another one.
    double fastestPerSecond = 11;
    bool operator==(const LeapRules&) const = default;
};

/// @brief What a leap is read from after a fixed step.
struct LeapInput {
    int pushedOff = 0; ///< The side of the wall she jumped off in this step; 0 when she did not.
    /// @brief The wall she comes to.
    struct Onto {
        int side = 0;             ///< 1 the right, -1 the left.
        double seconds = 0;       ///< Until it touches her box; 0 beside it.
        double slidesSeconds = 0; ///< Until she slides down it: beside it she can go on upwards.
    };
    std::optional<Onto> onto{};
    bool holds = false; ///< She stands, or slides down a wall: the way between two walls is over.
};

class Leap {
public:
    void step(const LeapRules& rules, const LeapInput& input, double seconds);
    /// @return The side of the wall she pushed off, until she holds on to something again; 0 without one.
    int from() const {
        return from_;
    }
    /// @return The side of the wall she comes to; 0 without one.
    int side() const {
        return side_;
    }
    /// @return Whether she is on her way from one wall to the one across.
    bool betweenWalls() const {
        return from_ != 0 && side_ == -from_;
    }
    /// @return Whether she is about to come to a wall.
    bool on() const {
        return progress_ > 0;
    }
    /// @return How much of it is over, 0..1. @param share 0 before the last step, 1 after it.
    double progress(double share = 1) const {
        return before_ + (progress_ - before_) * share;
    }
    /// @return Off a wall, whether the other arm and leg go first: every second time.
    bool other() const {
        return from_ != 0 && other_;
    }
    /// @return The way she faces with her back to the wall: 0 the level's right, -180 its left.
    double awayDeg() const {
        return side_ > 0 ? -180 : 0;
    }
    /// @return The way she faces next, when she faces a way now: never back toward the wall.
    double yawDeg(double yawDeg) const;
    /// @return How much of the half turn is done when she faces a way, 0..1.
    double turned(double yawDeg) const;
    /// @return Whether she is to stay with her back to the wall she comes to, though it is not near yet.
    bool keepsBackTo(const LeapRules& rules, double yawDeg) const;

private:
    int from_ = 0, side_ = 0; ///< (`side_`: of the wall she comes to)
    double seconds_ = 0;      ///< Until she is there,
    double takes_ = 0;        ///< and how long the leap takes: less over a short way.
    double progress_ = 0, before_ = 0;
    bool other_ = true;
};

/// @brief How she is drawn in a leap.
struct LeapMoment {
    double turned = 1;         ///< How much of the half turn is done, 0..1,
    int wall = 1;              ///< the side of the wall: 1 the level's right, -1 its left,
    bool other = false;        ///< and whether the other leg goes first - off a wall, the other arm too.
    bool betweenWalls = false; ///< She comes from another wall, whether the leap has begun or not.
    bool operator==(const LeapMoment&) const = default;
};
/// @return How much of the half turn belongs to a progress, 0..1.
double leapTurn(double progress);
/// @return The shape of her body there.
Shape leapShape(const Shapes& shapes, const LeapMoment& moment);

} // namespace prkos::layers
