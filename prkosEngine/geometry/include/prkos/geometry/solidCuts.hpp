/// @file
/// @brief Cut an axis-aligned box out of a solid region, the way a room is dug into rock.
/// @details The result keeps the exact original vertices outside the box and adds the box's own
/// edges where they run through the solid, so the cut faces are as straight as the box. A cut can
/// split a solid into several regions or leave a closed cavity, which becomes a hole. All inputs are
/// metres with +X right and +Y down.
///
/// @code
///   using namespace prkos::geometry;
///   auto bank = prkos::solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}});
///   prkos::Bounds room{.left = -2, .right = 2, .top = 0, .bottom = 5};
///   if (overlaps(bank, room)) {
///       if (auto rest = cutBox(bank, room)) {
///           // one region: the bank with a 4 x 2 m notch from its top down to y = 5
///       }
///   }
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <optional>
#include <vector>

namespace prkos::geometry {
/// @return True if the region and the open box share any area: a vertex inside the box, an edge
/// through it, or the box inside the region.
bool overlaps(const SolidRegion& solid, Bounds box);
/// @brief Remove a box from a solid region.
/// @return The parts that remain, largest first; empty if the box covers the whole region. Nothing
/// if the outline is too degenerate to resolve (for example two edges touching inside the box): the
/// caller keeps the region uncut.
/// @pre The box has positive width and height.
std::optional<std::vector<SolidRegion>> cutBox(const SolidRegion& solid, Bounds box);
} // namespace prkos::geometry
