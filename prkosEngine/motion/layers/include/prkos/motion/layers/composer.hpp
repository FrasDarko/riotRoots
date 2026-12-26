/// @file
/// @brief One character's layered animation: puts her pose together, layer by layer, for the moment drawn.
/// @details It reads the controller and the generators of `prkos::animator` and writes to neither: how she
/// moves cannot depend on it. Give it every drawn frame a `Moment`, the values of all that drives a layer;
/// what it makes is valid until the next one. On the ground, on a slope and on a wall the shape of the body
/// is the generators'; in the air, landing and rolling it is one of `Shapes`. The body turns about its centre
/// of mass: over by the spin, about its own up axis by the facing.
///
/// @code
///   layers::Animation animation;                       // borrowed: a tool edits it live
///   layers::Composer composer(body, animation);
///   const biped::Solved& her = composer.compose(drivers.at(animation, drawnMoment));   // see drivers.hpp
///   composer.reset();                                  // she is put somewhere else: nothing to go over from
/// @endcode
#pragma once
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/batLayer.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/state.hpp"
#include "prkos/motion/layers/swingBody.hpp"
#include "prkos/motion/layers/transition.hpp"

#include <optional>

namespace prkos::layers {

/// @brief What drives the layers at a drawn moment.
struct Moment {
    const biped::Solved& generated; ///< The generators' pose, without a swing.
    State state = State::Idle;
    double risePerJump = 0; ///< The speed upwards as a share of the jump's speed.
    math::Vec2 box{};       ///< The middle of the bottom of her box.
    double yawDeg = 0;      ///< The way she faces: 0 the level's right, -180 its left, -90 the viewer.
    double spinDeg = 0;     ///< How far she is turned over, clockwise as it is seen; whole turns count too.
    double spinDegPerSecond = 0;
    bool turning = false; ///< Some of a turn is left.
    std::optional<double> landsIn =
        0; ///< Seconds until she stands on something, if she will; 0 while she does.
    std::optional<biped::GroundQuery> ground{}; ///< The ground near her; level at the box without one.
    std::optional<Strike> strike{};
    double seconds = 0; ///< Since the last moment; 0 changes nothing.
};

class Composer {
public:
    /// @param body,animation Borrowed: must outlive the composer.
    Composer(const biped::Body& body, const Animation& animation);
    const biped::Solved& compose(const Moment& moment);
    /// @brief Forget what was drawn: the next pose has nothing to go over from.
    void reset() {
        last_.reset();
        swing_.reset();
        bat_.reset();
    }
    /// @return The state of the last moment, if there was one.
    std::optional<State> state() const {
        return last_ ? std::optional(state_) : std::nullopt;
    }
    /// @return The pose of the last moment before the facing, the spin and the bat.
    const std::optional<NeutralPose>& neutral() const {
        return last_;
    }
    /// @return The point she was turned over about in the last pose, world.
    math::Vec3 centre() const {
        return centre_;
    }

    /// @return How many times as long as it is the bat arm was drawn last.
    double drawnArmStretch() const {
        return armStretch_;
    }

private:
    /// The shape of a state off her feet; none where the generators pose her.
    std::optional<Shape> shapeOf(const Moment& moment) const;
    double secondsInto(State state) const;
    double secondsInto(const std::optional<SwingBody::Shown>& swing) const;
    bool layStrike(const Moment& moment, const Placement& at, const std::optional<Shape>& shape,
                   NeutralPose& pose);
    void limitWay(NeutralPose& pose, Placement& at, double weight, double seconds);
    double raisedUnits(const NeutralPose& pose, const Placement& at, const Moment& now);

    const biped::Body* body_;
    const Animation* animation_;
    double standingCm_;
    State state_ = State::Idle;
    std::optional<NeutralPose> last_;
    std::array<math::Vec3, biped::boneCount> baseWas_{}; ///< The joints of the last base pose, cm,
    std::array<math::Vec3, biped::boneCount> lastWas_{}; ///< and of the last one drawn, from her centre.
    math::Vec3 centre_{};
    double lastYawDeg_ = 0;
    double rests_ = 0;  ///< How far the lowest point of her body is held on the ground, 0..1,
    double stands_ = 0; ///< and how far it is only kept out of it.
    Transition change_;
    SwingBody swing_;
    BatLayer bat_;
    double armStretch_ = 1;
    biped::Solved drawn_{};
};

} // namespace prkos::layers
