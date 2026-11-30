#pragma once
/// @file Resolved physical boundary evidence shared by the placement preview and inspector.
#include "riot/constructionIslands.hpp"

namespace foundry {
struct BoundaryInspection {
    std::string connection = "No adjoining room";
    std::string role = "Unavailable";
    std::optional<double> rearDepth, thickness, apertureSize;
    std::vector<riot::architecture::RoomOpening> openings;
};
/// @brief Read both owners of a physical seam. During placement, omit openings to exterior space.
BoundaryInspection inspectBoundary(const riot::LevelDocument& doc, const riot::ConstructionIslands& islands,
                                   const riot::architecture::Region& region, std::string_view side,
                                   bool onlyRoomConnections);
} // namespace foundry
