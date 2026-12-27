/// @file
/// @brief The picture of how a swing aims (play::AimPicture): the zone it hits in, the three ways a thing can
/// go, with their angles and their reach, and how the others stand to them.
/// @details The way the keys say now is the brightest. A ring about another thing is green when the thing
/// struck would be sent at it, yellow when it lies by a way but is not the one, and grey beside every way;
/// its angle and distance are written by it.
///
/// @code
///   drawAim(renderer, session.aimPictureOf(0), [&](prkos::math::Vec2 units) {
///       const auto pixel = camera.project(level.toMetres(units), viewport);
///       return SDL_FPoint{float(pixel.x), float(pixel.y)};
///   });
/// @endcode
#pragma once
#include "play/strikes.hpp"
#include "prkos/platform/sdl.hpp"

#include <functional>

namespace seedAndSprocket {
/// @param onScreen From the picture's units to drawable pixels.
void drawAim(SDL_Renderer* renderer, const play::AimPicture& aim,
             const std::function<SDL_FPoint(prkos::math::Vec2)>& onScreen);
} // namespace seedAndSprocket
