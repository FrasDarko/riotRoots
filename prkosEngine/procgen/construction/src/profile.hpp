/// @file
/// @brief Shared contour operations, e.g. lobeWidth(r.lobes, t, right, fine).
#pragma once
#include "prkos/procgen/construction/library.hpp"
namespace prkos::construction {
double width(const Recipe& r, double t);
void ruffle(Vec3& p, const Recipe& r, double t, bool fine);
double lobeWidth(const Lobes& lobes, double t, bool right, bool fine);
} // namespace prkos::construction