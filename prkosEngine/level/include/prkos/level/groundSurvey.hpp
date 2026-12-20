/// @file
/// @brief Solid ground and its walkable tops, whichever generator made them.
/// @details What a level's characters meet, and what buildings find to open onto, without knowing the
/// terrain. All coordinates are metres with +X right and +Y down.
///
/// @code
///   prkos::GroundSurvey ground;
///   ground.solids[u"bank"] = std::make_shared<const prkos::SolidRegion>(
///       prkos::solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}}));
///   ground.walks.push_back({u"bank-top", {{-10, 3}, {10, 3}}});
///   const prkos::BuiltGround built(ground, buildings);   // with the buildings set into it
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <map>
#include <memory>

namespace prkos {
/// @brief Occupied ground and its walkable tops.
struct GroundSurvey {
    /// Occupied regions keyed by a stable owner. The pointer is the revision: publish a new object when
    /// a region changes and keep the old pointer otherwise.
    std::map<Id, std::shared_ptr<const SolidRegion>> solids;
    /// Walkable tops of the solids, each with strictly increasing X and an identity unique in the level.
    std::vector<Path> walks;
    bool operator==(const GroundSurvey&) const = default;
};
} // namespace prkos
