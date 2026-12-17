/// @file
/// @brief The rigid motion of the plane that best takes one set of points onto another.
/// @details Weighted least squares (Kabsch 1976, in 2D): the angle from the weighted dot and cross sums
/// about the centroids. A body carried by its legs uses it to find its place and roll over its footholds.
///
/// @code
///   std::vector<prkos::math::Vec2> neutral = {...}, footholds = {...};
///   std::vector<double> weights(4, 1.0);
///   if (auto fit = prkos::math::fitRigid2(neutral, footholds, weights)) {
///       // footholds[i] ~ rot(fit->angleRad) * neutral[i] + fit->offset
///   }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <optional>
#include <span>

namespace prkos::math {

/// @brief A fitted rotation and translation: destination ~ rot(angleRad) * source + offset, with
/// rot(a) = [[cos a, -sin a], [sin a, cos a]].
struct RigidFit2 {
    double angleRad = 0;
    Vec2 offset;
    /// How well the angle is determined: the size of the dot and cross sums per unit weight, 0 when the
    /// points do not spread.
    double strength = 0;
    Vec2 sourceCentroid;      ///< Weighted centroid of the source points.
    Vec2 destinationCentroid; ///< Weighted centroid of the destination points.
};

/// @brief Fit `source` onto `destination`, each pair weighted; pairs with a weight of zero or less are
/// left out.
/// @pre The three spans have the same length.
/// @return Nothing when the weights add up to nothing.
std::optional<RigidFit2> fitRigid2(std::span<const Vec2> source, std::span<const Vec2> destination,
                                   std::span<const double> weights);

} // namespace prkos::math
