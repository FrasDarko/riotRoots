/// @file
/// @brief The sliders along the bottom of the picture (view/sliderPanel.hpp) over everything drawn so far, in
/// SDL's own letters.
///
/// @code
///   drawSliders(renderer, sliderPanel);      // at the end of a frame
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"
#include "view/sliderPanel.hpp"

namespace seedAndSprocket {
void drawSliders(SDL_Renderer* renderer, const SliderPanel& panel);
} // namespace seedAndSprocket
