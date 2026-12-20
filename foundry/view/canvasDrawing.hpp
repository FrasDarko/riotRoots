/// @file
/// @brief Drawing in drawable pixels that the editor's canvas and its minimap share.
#pragma once
#include "graphics/graphics.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/shapes.hpp"
namespace foundry {
/// @brief Set the borrowed renderer's current draw color.
void color(SDL_Renderer* renderer, SDL_Color value);
/// @brief Project metric boundaries and fill even-odd intervals, preserving all contour holes.
void fillSilhouette(SDL_Renderer* renderer, const std::vector<prkos::Ring>& rings,
                    const prkos::Camera& camera, const prkos::Viewport& view);
} // namespace foundry
