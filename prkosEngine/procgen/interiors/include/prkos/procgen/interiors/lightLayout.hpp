/// @file
/// @brief Hangs the lights of a plan in surveyed rooms.
/// @details Each entry of `Place` is laid out by one function in src/lightLayout.cpp; a new way to place
/// lights is a new entry, a function and a line in the table there. A light that does not fit where it would
/// hang (a hatch in the ceiling, a platform in the way, a window behind it) moves to the nearest place where
/// it does, or is left out.
///
/// @code
///   const auto spaces = prkos::interiors::survey({...});
///   const auto lights = prkos::interiors::layOutLights(spaces, plan);
///   lights.front().at;     // where, level metres
///   lights.front().id;     // u"hall-03/ceiling/2": the room, the rule, which one; the same every time
/// @endcode
#pragma once
#include "prkos/procgen/interiors/lightPlan.hpp"
#include "prkos/procgen/interiors/survey.hpp"

#include <span>
#include <vector>

namespace prkos::interiors {
struct PlacedLight {
    Id id;
    WorldPoint at{};
    double depthM{}; ///< How far behind the plane characters move in.
    Light light;
    bool operator==(const PlacedLight&) const = default;
};
/// @return The lights of every rule in every space it fits, space by space in the order of the rules, then
/// those of the rules for rooms that are still dark (Rooms::unlit). Pure.
std::vector<PlacedLight> layOutLights(std::span<const Space> spaces, const LightPlan& plan);
} // namespace prkos::interiors
