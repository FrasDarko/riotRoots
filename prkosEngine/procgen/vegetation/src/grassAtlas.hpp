#pragma once
#include "prkos/procgen/vegetation/grass.hpp"

namespace prkos::grass {
/// Maximum horizontal reach of the baked shade around a root, in metres.
inline constexpr double shadeRadius = .52;
/// World-aligned root bins span less than half the open crown width.
/// Include a complete bin on either side of a page for deterministic ownership.
inline int rootSpacing(const Style& style, int resolution) {
    return int(.39 * style.repeatLength * resolution + .5);
}
/// Rasterize the full-resolution image of one crown into interleaved RGBA8.
void paintFan(const Style& style, int layer, std::span<std::uint8_t> image);
} // namespace prkos::grass
