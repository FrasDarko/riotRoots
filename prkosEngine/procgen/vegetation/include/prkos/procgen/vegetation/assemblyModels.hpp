/// @file
/// @brief Reusable assembly meshes. auto stalk = prkos::vegetation::stemModel();
#pragma once
#include "prkos/procgen/construction/mesh.hpp"
#include "prkos/procgen/vegetation/assembly.hpp"
namespace prkos::vegetation {
/// Five shared rings follow the original four stem segments.
model::Model stemModel();
/// Unit sphere for the central disc and its florets.
model::Model roundModel(int resolution);
/// Assemble a single reusable mesh for the entire reproductive centre.
model::Model centreModel(const FlowerCentre& centre, std::uint32_t seed, Rgb pigment, bool reduced);
} // namespace prkos::vegetation
