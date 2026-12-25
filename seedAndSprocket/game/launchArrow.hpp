/// @file
/// @brief The large arrow at an enemy in reach of the bat: where it flies when it is struck now.
/// @details The way is the play rules' own (play::Session::launchesOf); this only draws it.
///
/// @code
///   for (const auto& launch : session.launchesOf(0)) {
///       drawLaunchArrow(renderer, view, viewport, levelArena.toMetres(launch.from), launch.direction,
///       seconds);
///   }
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/math/vector.hpp"

struct SDL_Renderer;

namespace seedAndSprocket {
/// @param from The enemy's centre, level metres. @param direction Of length 1, y down.
/// @param seconds Played time: the arrow beats softly along its way.
void drawLaunchArrow(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                     prkos::WorldPoint from, prkos::math::Vec2 direction, double seconds);
} // namespace seedAndSprocket
