/// @file
/// @brief Software fallback for the rock overlay on a Foundry canvas without a GPU.
/// @code
///   scene.place(camera, viewport, seconds);
///   drawPlantOverlay(renderer, scene);
/// @endcode
#pragma once
#include "prkos/runtime/vegetationScene.hpp"

namespace foundry {
/// @brief Draw the reduced flower meshes, grass strips and moss in the ground plane.
void drawPlantOverlay(SDL_Renderer* renderer, prkos::paint::VegetationScene& scene);
} // namespace foundry
