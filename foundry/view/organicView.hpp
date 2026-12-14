/// @file
/// @brief Shared drawable-pixel inspection primitives for the editor and organic lab.
#pragma once
#include "graphics/graphics.hpp"
#include "riot/geometry/camera.hpp"
#include "riot/procgen/structure/organic.hpp"
namespace foundry {
/// @brief Set the borrowed renderer's current draw color.
void color(SDL_Renderer* renderer, SDL_Color value);
/// @brief Draw a diagnostic label at the current renderer scale.
void label(SDL_Renderer* renderer, float x, float y, const char* text);
/// @brief Project metric boundaries and fill even-odd intervals, preserving all contour holes.
void fillSilhouette(SDL_Renderer* renderer, const std::vector<riot::organic::Ring>& rings,
                    const riot::Camera& camera, const riot::Viewport& view);
/// @brief Draw the neutral 1.75 m standing proxy with its foot on an actual world-space contact.
void drawScaleProxy(SDL_Renderer* renderer, const riot::Camera& camera, const riot::Viewport& view,
                    riot::WorldPoint contact);
/// @brief Describe the stable rejection code emitted by the planner or the document adapter.
const char* reasonText(std::string_view reason);
} // namespace foundry
