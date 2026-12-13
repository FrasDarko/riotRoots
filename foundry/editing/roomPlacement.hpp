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
/// @brief Cycle deterministic wall profiles. Publish only a changed wall with surviving rooms,
/// routes and physical passages. A locked profile or constrained shared seam can exhaust the choices.
std::optional<riot::architecture::BoundaryEdit> nextWallProfile(const riot::LevelDocument& document,
                                                                const riot::ConstructionIslands& islands,
                                                                const riot::architecture::Region& room,
                                                                const std::string& side,
                                                                const riot::architecture::BoundaryEdit& edit);
} // namespace foundry
