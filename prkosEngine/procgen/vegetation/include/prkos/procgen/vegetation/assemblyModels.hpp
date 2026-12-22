/// @file
/// @brief Reusable assembly meshes. auto stalk = prkos::vegetation::stemModel();
#pragma once
#include "prkos/procgen/construction/mesh.hpp"
namespace prkos::vegetation {
/// Five shared rings follow the original four stem segments.
model::Model stemModel();
/// Unit sphere for the central disc and its florets.
model::Model roundModel(int resolution);
} // namespace prkos::vegetation
