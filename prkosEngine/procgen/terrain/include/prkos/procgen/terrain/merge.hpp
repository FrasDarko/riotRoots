/// @file
/// @brief Terrains generated side by side, joined into one description.
/// @details A large terrain is generated in pieces: the curves whose rock touches in one world, the plain
/// ground between such groups in another (prkos::generateTerrain does that, so that an edit regenerates
/// only the piece it changes and the pieces build on several threads at once). `merge` places the
/// descriptions of the pieces in the larger world and joins them where one piece ends and the next
/// begins: there lies flat ground, whose collision outline and walkable line become one.
///
/// @code
///   using namespace prkos::terrain;
///   const Description left = build(layout::generate(curvesA, paramsA));  // a world 1200 units wide
///   const Description right = build(layout::generate(curvesB, paramsB)); // the next one, 240 lower
///   const std::array<Placed, 2> pieces{{{&left, 0, 0}, {&right, 1200, 240}}};
///   const Description whole = merge(pieces, {2160, 720, 600});           // one world around both
/// @endcode
///
/// Pure: `merge` reads the pieces and returns a new description.
#pragma once
#include "prkos/procgen/terrain/description.hpp"

#include <span>

namespace prkos::terrain {
/// @brief A terrain placed in a larger world: the origin of its own world lies at (x, y) there.
struct Placed {
    const Description* terrain{};
    double x{}, y{};
};

/// @brief Join terrains generated side by side into one description of `world`.
/// @details The pieces are given from left to right. Their worlds must not overlap, and every piece has
/// the ground line where `world` has it. Each coordinate is moved into the larger world and rounded with
/// core::r2, and the lists are joined in the order of the pieces: body and recess rings and holes, beds,
/// plates, caves, peeled patches (OchreV1), collision rings and walkable lines. The source curves follow each
/// other in the same order, so a plate's `surf` and the curves' own parameters are numbered across the
/// pieces.
///
/// Where a piece ends exactly where the next one begins, the outline that holds the ground on one side
/// and the one on the other side become one ring, and the walkable lines that meet there one line, when
/// nothing but flat ground meets the seam from both sides; anything else stays as the pieces have it.
/// The seed and the parameters of the source, the projection and the body's rib angle are those of the
/// first piece. So is the visual look (Description::visual): its identities of the curves follow each other
/// like the curves, and the origin of the merged world in the level is that of the first piece less its
/// place in the merged world, so every piece, placed in it, samples the same noise at the same rock.
/// @pre At least one piece, all built with the same projection and parameters.
Description merge(std::span<const Placed> pieces, const World& world);
} // namespace prkos::terrain
