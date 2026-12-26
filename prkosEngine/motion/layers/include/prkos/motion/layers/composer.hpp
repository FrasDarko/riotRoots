/// @file
/// @brief One character's layered animation: puts her pose together, layer by layer, for the moment drawn.
/// @details It reads the controller and the generators of `prkos::animator` and writes to neither: how she
/// moves cannot depend on it. Give it every drawn frame a `Moment`, the values of all that drives a layer;
/// what it makes is valid until the next one. On the ground, on a slope and on a wall the shape of the body
/// is the generators'; in the air it is one of `Shapes`.
///
/// @code
///   layers::Animation animation;                       // borrowed: a tool edits it live
///   layers::Composer composer(body, animation);
///   const biped::Solved& her = composer.compose({.generated = *frame.unswung, .state = state,
///                                                .box = drawnPlace, .yawDeg = frame.yawDeg, .seconds = dt});
///   composer.reset();                                  // she is put somewhere else: nothing to go over from
/// @endcode
#pragma once
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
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
    double seconds = 0;     ///< Since the last moment; 0 changes nothing.
};

class Composer {
public:
    /// @param body,animation Borrowed: must outlive the composer.
    Composer(const biped::Body& body, const Animation& animation);
    const biped::Solved& compose(const Moment& moment);
    /// @brief Forget what was drawn: the next pose has nothing to go over from.
    void reset() {
        last_.reset();
    }
    /// @return The state of the last moment, if there was one.
    std::optional<State> state() const {
        return last_ ? std::optional(state_) : std::nullopt;
    }
    /// @return The pose of the last moment before the facing and the spin.
    const std::optional<NeutralPose>& neutral() const {
        return last_;
    }

private:
    NeutralPose base(const Moment& moment) const;
    double secondsInto(State state) const;

    const biped::Body* body_;
    const Animation* animation_;
    double standingCm_;
    State state_ = State::Idle;
    std::optional<NeutralPose> last_;
    std::array<math::Vec3, biped::boneCount> baseWas_{}; ///< The joints of the last base pose, cm,
    std::array<math::Vec3, biped::boneCount> lastWas_{}; ///< and of the last pose drawn.
    Transition change_;
    biped::Solved drawn_{};
};

} // namespace prkos::layers
