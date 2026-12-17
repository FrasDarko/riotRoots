/// @file
/// @brief Solid ground handed to level generation as neutral input: filled polygons and walkable tops.
/// @details The level cache does not know which generator produced the ground. Rooms may not overlap a
/// solid, rooms may stand on a walk, columns stand on the first solid below their deck (no authored
/// mount needed), and castings may bear on the side of a solid. All coordinates are metres with +X
/// right and +Y down.
///
/// @code
///   prkos::GroundSurvey ground;
///   ground.solids[u"bank"] = std::make_shared<const prkos::SolidRegion>(
///       prkos::solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}}));
///   ground.walks.push_back({u"bank-top", {{-10, 3}, {10, 3}}});
///   islands.update(document, ground);   // regenerates only what this ground affects
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <map>
#include <memory>

namespace prkos {
/// @brief Occupied ground and its walkable tops for one level update.
struct GroundSurvey {
    /// Occupied regions keyed by a stable owner. The pointer is the revision: publish a new object when
    /// a region changes and keep the old pointer otherwise, so unaffected structures are reused.
    std::map<Id, std::shared_ptr<const SolidRegion>> solids;
    /// Walkable tops of the solids, each with strictly increasing X and an identity unique in the level.
    std::vector<Path> walks;
    bool operator==(const GroundSurvey&) const = default;
};
} // namespace prkos
