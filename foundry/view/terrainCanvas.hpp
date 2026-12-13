#pragma once
/// @file
/// @brief Geometry-only projection shared by the terrain inspector and its CPU preparation benchmark.
#include "riot/geometry/camera.hpp"
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include <SDL3/SDL.h>
namespace foundry {
/// @brief Draw the neutral 1.75 m standing proxy with its foot on an actual world-space contact.
void drawScaleProxy(SDL_Renderer* renderer, const riot::Camera& camera, const riot::Viewport& view,
                    riot::WorldPoint contact);
/// @brief Append visible metric strips as untextured SDL triangles in drawable pixels.
/// @param mesh Borrowed body or support in the world XY plane.
/// @param camera Side-view orthographic camera. Never participates in procedural generation.
/// @param view Positive drawable extent.
/// @param diagnostics Tint geological evidence by role.
/// @param depth Select the cached visual surface envelope; collision always uses the authored line.
/// @param vertices Caller-owned reusable frame buffer. Fully invisible sections append nothing.
void projectTerrain(const riot::legacyTerrain::Mesh& mesh, const riot::Camera& camera, const riot::Viewport& view,
                    bool diagnostics, std::vector<SDL_Vertex>& vertices,
                    riot::legacyTerrain::Depth depth = riot::legacyTerrain::Depth::None);
/// @brief Append neutral projected vertices for cached metric triangles to the caller-owned frame buffer.
void projectRock(std::span<const std::array<riot::WorldPoint, 3>> triangles, const riot::Camera& camera,
                 const riot::Viewport& view, std::vector<SDL_Vertex>& vertices);
} // namespace foundry
