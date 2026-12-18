/// @file
/// @brief A round patch of light drawn on the SDL renderer: a disc whose colour runs from its middle to its
/// rim, for the sun and the moon in the sky and the glow of a lamp.
///
/// @code
///   drawDisc(renderer, {640, 200}, 30, {1, .9f, .6f, 1}, {1, .9f, .6f, 0}, SDL_BLENDMODE_ADD);
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"

namespace seedAndSprocket {
/// @brief Draw a disc of `radius` pixels round `centre`: `middle` there, running to `rim` at its edge.
void drawDisc(SDL_Renderer* renderer, SDL_FPoint centre, float radius, SDL_FColor middle, SDL_FColor rim,
              SDL_BlendMode blend);
} // namespace seedAndSprocket
