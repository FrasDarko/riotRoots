/// @file
/// @brief Shared drawable-pixel inspection primitives for the editor and organic lab.
#pragma once
#include "graphics/graphics.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/procgen/structure/organic.hpp"
namespace foundry {
/// @brief Set the borrowed renderer's current draw color.
void color(SDL_Renderer* renderer, SDL_Color value);
/// @brief Draw a diagnostic label at the current renderer scale.
void label(SDL_Renderer* renderer, float x, float y, const char* text);
/// @brief Project metric boundaries and fill even-odd intervals, preserving all contour holes.
void fillSilhouette(SDL_Renderer* renderer, const std::vector<prkos::organic::Ring>& rings,
                    const prkos::Camera& camera, const prkos::Viewport& view);
/// @brief Draw the neutral 1.75 m standing proxy with its foot on an actual world-space contact.
void drawScaleProxy(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                    prkos::WorldPoint contact);
/// @brief Describe the stable rejection code emitted by the planner or the document adapter.
const char* reasonText(std::string_view reason);
} // namespace foundry
