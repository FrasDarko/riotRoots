#pragma once
/// @file Resolved physical boundary evidence shared by the placement preview and inspector.
#include "riot/level/constructionIslands.hpp"

namespace foundry {
struct BoundaryInspection {
    std::string connection = "No adjoining room";
    std::vector<std::string> unmet; ///< Retained clearances that this physical fit cannot supply.
    std::string role = "Unavailable";
    std::optional<double> rearDepth, thickness, apertureSize;
    std::vector<riot::architecture::RoomOpening> openings;
};
/// @brief Read both owners of a physical seam. During placement, omit openings to exterior space.
BoundaryInspection inspectBoundary(const riot::LevelDocument& doc, const riot::ConstructionIslands& islands,
                                   const riot::architecture::Region& region, std::string_view side,
                                   bool onlyRoomConnections);
/// @brief First failed clearance on an edited room, across all sides. Empty when every intent fits.
std::string roomClearanceIssue(const riot::LevelDocument& document, const riot::ConstructionIslands& islands,
                               const riot::organic::Id& id);
/// @brief Fit a new room's rectangle beside the rooms already on the gameplay plane: where it overlaps
/// part of one, it gives up the smallest strip that leaves the two sharing a wall. A room drawn wholly
/// inside another, or around it, nests in it and is kept as drawn.
/// @code
///   const auto fitted = foundry::fitBeside(dragged, session.document());
///   session.addRegion(fitted, "hall", true);
/// @endcode
/// @return The fitted rectangle, or `bounds` when no such cut leaves it `minimumM` on each axis.
riot::organic::Bounds fitBeside(riot::organic::Bounds bounds, const riot::LevelDocument& document,
                                double minimumM = 2.);
} // namespace foundry
