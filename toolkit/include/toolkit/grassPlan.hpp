/// @file
/// @brief Orthographic metre-space brush editor shared by Foundry and Nursery.
/// @code if(plan.draw(patch,brush,availableWidth)){ patch.rebuild(); } @endcode
#pragma once
#include "prkos/procgen/vegetation/grass.hpp"
namespace toolkit {
/// Mouse interactions only change authored data. The host owns the undo transaction.
struct GrassPlan {
    int tool = 0, selected = -1;
    float start = 0, span = 10, pressure = 1;
    bool grid = false, seams = false, distance = false, erase = false;
    bool dragging = false;
    prkos::grass::Point anchor;
    std::vector<prkos::grass::Point> pending;
    /// Requires a prepared surface. Returns true on edits, including intermediate drag samples.
    bool draw(prkos::grass::Patch& patch, prkos::grass::Brush brush, float width, float height = 165);
};
} // namespace toolkit
