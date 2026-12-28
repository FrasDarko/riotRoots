/// @file
/// @brief What can be told about a surface at one place: which way it runs, whether it closes round itself,
/// where its nearest edge or corner is.
///
/// @code
///   const auto here = sense(surfaces, tip, 1.75);
///   if (here.axis && here.closed) { ... }          // a rib: something can wind round it
///   if (here.edge && here.fold > 0) { ... }        // a corner between a wall and a floor is near
/// @endcode
#pragma once
#include "prkos/rhizome/walk.hpp"

namespace prkos::rhizome {
struct Sense {
    Vec3 at{}, normal{};
    bool axis{};        ///< It runs along something.
    Vec3 axisAlong{};   ///< Which way that is, or the opposite; along the surface, of length 1.
    double axisShare{}; ///< 1 on a rib or a frame, less on a wall that is only longer than it is deep.
    bool closed{};      ///< Its section closes round itself.
    double girthM{};    ///< How far it is once round, when `closed`.
    bool edge{};        ///< One lies within reach.
    double edgeM{};     ///< How far.
    Vec3 edgeAlong{}, edgeToward{}; ///< Along it, and towards it, along the surface.
    std::uint32_t border = none; ///< Which one that is, into Shape::borders; none: a corner of its section.
    int fold{}; ///< 1: a corner one stands in, -1: an edge one stands on, 0: the surface only ends there.
};
/// @param reachM Edges further away are not looked for.
/// @param innerOnly Whether only corners one stands in count.
/// @return In the instance's frame. Not a number of anything if the place is not valid.
Sense sense(const Surfaces& surfaces, const SurfaceRef& at, double reachM, bool innerOnly = false);
} // namespace prkos::rhizome
