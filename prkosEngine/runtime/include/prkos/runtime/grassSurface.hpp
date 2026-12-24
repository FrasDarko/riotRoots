/// @file
/// @brief Adapt a surviving walk to a clipped surface in metres.
/// @code auto surface = prkos::paint::grassSurface(walk, left, right); @endcode
#pragma once
#include "prkos/level/builtGround.hpp"
#include "prkos/render/grass.hpp"
namespace prkos::paint {
/// Coalesce abutting plate runs of one continuous rock walk before assigning arc coordinates.
std::vector<Path> grassWalks(const BuiltGround& ground);
void reserveClearings(grass::Patch& patch, std::span<const Bounds> bounds);
grass::Surface grassSurface(const Path& path, double left, double right);
} // namespace prkos::paint
