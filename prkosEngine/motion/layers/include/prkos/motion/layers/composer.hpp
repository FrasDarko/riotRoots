/// @file
/// @brief One character's layered animation: puts her pose together, layer by layer, for the moment drawn.
/// @details It reads the controller and the generators of `prkos::animator` and writes to neither: how she
/// moves cannot depend on it. Give it every drawn frame the pose of the generators; what it makes is valid
/// until the next one.
///
/// @code
///   layers::Animation animation;                       // borrowed: a tool edits it live
///   layers::Composer composer(body, animation);
///   const biped::Solved& her = composer.compose({.generated = frame.solved, .box = drawnPlace});
/// @endcode
#pragma once
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/neutralPose.hpp"

namespace prkos::layers {

/// @brief What the layers read for a drawn moment.
struct Input {
    const biped::Solved& generated; ///< The generators' pose as it would be drawn without the layers.
    math::Vec2 box{};               ///< The middle of the bottom of her box, at the drawn moment.
};

class Composer {
public:
    /// @param body,animation Borrowed: must outlive the composer.
    Composer(const biped::Body& body, const Animation& animation) : body_(&body), animation_(&animation) {}
    const biped::Solved& compose(const Input& input);

private:
    const biped::Body* body_;
    const Animation* animation_;
    biped::Solved drawn_{};
};

} // namespace prkos::layers
