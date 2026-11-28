#pragma once
/// @file
/// @brief Geometry-only projection shared by the terrain inspector and its CPU preparation benchmark.
#include "riot/camera.hpp"
#include "riot/terrain.hpp"
#include <SDL3/SDL.h>
namespace foundry {
/// @brief Append visible metric strips as untextured SDL triangles in drawable pixels.
/// @param mesh Borrowed body or support in the world XY plane.
/// @param camera Side-view orthographic camera. Never participates in procedural generation.
/// @param view Positive drawable extent.
/// @param diagnostics Tint geological evidence by role.
/// @param vertices Caller-owned reusable frame buffer. Fully invisible sections append nothing.
void projectTerrain(const riot::terrain::Mesh& mesh, const riot::Camera& camera, const riot::Viewport& view,
                    bool diagnostics, std::vector<SDL_Vertex>& vertices);
} // namespace foundry
