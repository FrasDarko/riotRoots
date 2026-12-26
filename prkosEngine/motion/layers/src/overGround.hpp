// What of a pose rolling over the ground lies on it instead of going through it (private to prkos::layers).
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

#include <array>
#include <optional>

namespace prkos::layers::detail {

/// The arms out of the ground, as if they leant on it: a hand is raised to the ground as it is turned, the
/// elbow bends the way it is bent and stays over the ground too. The bat is turned aside from the plane of
/// play until it lies on the ground.
/// @param nearY Where the ground is looked for, and where it is without one.
/// @param weights By side: how far an arm goes there, 0..1.
void armsOverGround(const biped::Body& body, const std::optional<biped::GroundQuery>& ground, double nearY,
                    const Placement& at, const std::array<double, 2>& weights, NeutralPose& pose);

} // namespace prkos::layers::detail
