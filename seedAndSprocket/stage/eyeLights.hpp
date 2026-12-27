/// @file
/// @brief Place the batter's two lights on her drawn face, including during turns and wall jumps.
/// @code
///   const auto eyes = stage::eyeOffsets(model, body);  // when the shell is fitted
///   auto lights = stage::eyeLights(eyes, pose, originM, passDepthM, rise, instanceIndex);
/// @endcode
#pragma once
#include "prkos/model/model.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <array>

namespace seedAndSprocket::stage {
/// @brief Locations in head-local centimetres, anatomical right then left.
using EyeOffsets = std::array<prkos::math::Vec3, 2>;

/// @brief Centroids of the fitted shell's eye surfaces, or the body's landmarks if absent.
EyeOffsets eyeOffsets(const prkos::model::Model& model, const prkos::biped::Body& body);

/// @brief Project the eyes using the same pose, depth and level origin as the model pass.
std::array<prkos::paint::Lamp, 2> eyeLights(const EyeOffsets& eyes, const prkos::biped::Solved& pose,
                                            prkos::WorldPoint originM, double passDepthM, double rise,
                                            int carrier);
} // namespace seedAndSprocket::stage
