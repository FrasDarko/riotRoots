/// @file
/// @brief The two sides of a gate, for whoever searches or judges the ways of a shape.
#pragma once
#include "prkos/rhizome/walk.hpp"

namespace prkos::rhizome::detail {
/// @return Which side of a gate lies on a patch.
inline int sideOf(const Shape& shape, const Gate& gate, std::uint32_t patch) {
    return shape.borders[gate.border[0]].patch == patch ? 0 : 1;
}
/// @return The place of a gate on one of its two patches: a little inside, where a way along the patch passes
/// it.
inline SurfaceRef besideGate(const Shape& shape, Instance instance, const Gate& gate, int side) {
    SurfaceRef at{instance, shape.borders[gate.border[side]].patch, 0, {}};
    placeOn(shape, gate.border[side], side == 0 ? gate.share : 1 - gate.share, at.cursor, at.uv);
    if (shape.patches[at.patch].kind != PatchKind::Mesh) {
        at.uv = {gate.inside[side][0], gate.inside[side][1]};
    }
    return at;
}
} // namespace prkos::rhizome::detail
