/// @file
/// @brief The parallel oblique projection a side-view level is drawn in, for things that have depth.
/// @details A point (x, y, z), z growing away from the viewer, is drawn at
/// (x + shearX (z - walkDepth), y - shearY (z - walkDepth)): a thing further back is drawn higher (y
/// grows downwards). `walkDepth` is the depth of the line characters walk on, so a point on it is drawn
/// where it is. Characters, their feet on the level's profile and anything else with depth share it.
///
/// @code
///   prkos::math::ObliqueProjection view{.shearX = 0, .shearY = 0.4};
///   prkos::math::Vec2 drawn = view.project({12, 30, -8});      // a near foot is drawn lower
///   prkos::math::Vec3 foot = view.lift(drawn, -8);             // and back: the 3D point drawn there
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <cmath>

namespace prkos::math {

/// @brief The outline a sphere is drawn with: an ellipse.
struct ProjectedSphere {
    Vec2 centre;
    double semiMajor = 0;
    double semiMinor = 0;
    double angleRad = 0; ///< Direction of the major axis.
};

/// @brief A parallel oblique projection of (x, y down, z away) onto the picture plane.
struct ObliqueProjection {
    double shearX = 0;    ///< Picture x gained per unit of depth.
    double shearY = 0;    ///< Picture height gained (y lost) per unit of depth.
    double walkDepth = 0; ///< The depth drawn without displacement.

    /// @brief The picture point of a 3D point.
    constexpr Vec2 project(Vec3 v) const {
        return {v.x + shearX * (v.z - walkDepth), v.y - shearY * (v.z - walkDepth)};
    }
    /// @brief The 3D point at depth `z` that is drawn at `drawn`: where a foot at that depth stands on a
    /// profile drawn the same at every depth.
    constexpr Vec3 lift(Vec2 drawn, double z) const {
        return {drawn.x - shearX * (z - walkDepth), drawn.y + shearY * (z - walkDepth), z};
    }
    /// @brief Unit direction from the scene toward the viewer.
    Vec3 toViewer() const {
        return normalized(Vec3{shearX, -shearY, -1});
    }
    /// @brief The ellipse a sphere of the given centre and radius is drawn as.
    ProjectedSphere sphere(Vec3 centre, double radius) const {
        // The image of the unit ball under M = [[1, 0, shearX], [0, 1, -shearY]] has the shape M M^T.
        const double a = 1 + shearX * shearX;
        const double b = -shearX * shearY;
        const double c = 1 + shearY * shearY;
        const double h = std::hypot((a - c) / 2, b);
        return {project(centre), radius * std::sqrt((a + c) / 2 + h), radius * std::sqrt((a + c) / 2 - h),
                0.5 * std::atan2(2 * b, a - c)};
    }
};

} // namespace prkos::math
