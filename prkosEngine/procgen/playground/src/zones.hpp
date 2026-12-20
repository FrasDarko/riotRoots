/// @file
/// @brief The zones of a playground. Internal. Each starts on the walkway at height 0 with a slab begun, lays
/// its tests and leaves the walkway the same way behind it.
#pragma once
#include "course.hpp"

namespace prkos::playground {
void terrain(Course& course);
void canyons(Course& course);
void caves(Course& course);
void tunnels(Course& course);
void singleBuilding(Course& course);
void twoBuildings(Course& course);
void bridges(Course& course);
void platforms(Course& course);
} // namespace prkos::playground
