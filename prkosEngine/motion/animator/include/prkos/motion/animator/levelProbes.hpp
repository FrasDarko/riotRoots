/// @file
/// @brief The level's questions a biped's generators ask, built from a solid query: the ground under a
/// foot, the smoothed surface of a slope, a wall beside the box.
/// @details The prototype's `groundAt`/`surfaceAt` (the top of the ground on a vertical line, at most
/// `up` up while inside and `down` down while outside), `surfaceSmooth` (the same averaged over a window
/// of 1.5 units by each cell column's overlap, so a bitmap's staircase becomes its line) and `wallSurf`.
/// Units are game units (4 cm). Each holds a borrowed `SolidQuery`.
///
/// @code
///   prkos::animator::SurfaceProbe ground{solid, 16, 24};
///   std::optional<double> top = ground(x, yNear);            // nothing where there is none
///   prkos::animator::SmoothProbe slope{solid, 2, 60, 60};     // 2 cells per unit: a 2 cm bitmap
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"

#include <optional>

namespace prkos::animator {

struct SurfaceProbe {
    collision::SolidQuery solid;
    double up;
    double down;
    std::optional<double> operator()(double x, double yNear) const;
};
struct SmoothProbe {
    collision::SolidQuery solid;
    int cellsPerUnit;
    double up;
    double down;
    std::optional<double> operator()(double x, double yNear) const;
};
struct WallProbe {
    collision::SolidQuery solid;
    double halfWidth;
    double x;
    double side;
    double reach;
    std::optional<double> operator()(double y) const;
};

} // namespace prkos::animator
