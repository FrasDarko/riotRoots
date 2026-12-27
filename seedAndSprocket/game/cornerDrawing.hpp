/// @file
/// @brief The corner's text and buttons (view/cornerPanel.hpp) over everything drawn so far, in SDL's own
/// letters.
///
/// @code
///   drawCorner(renderer, corner);      // at the end of a frame
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"
#include "view/cornerPanel.hpp"

namespace seedAndSprocket {
void drawCorner(SDL_Renderer* renderer, const CornerPanel& corner);
} // namespace seedAndSprocket
