#pragma once
/// @file
/// @brief Space-first industrial boundary intent and published geometry, in metres with +Y down.
#include "riot/organic.hpp"
#include <map>

namespace riot::architecture {
/// @brief Local control of a single named boundary. Zero dimensions select automatic sizing.
/// @details Rise and bow displace the boundary inward (vertical sides) or upwards (horizontal profiles).
/// Locked profiles are room-local samples of the inner wall or walking line at the time of locking.
struct BoundaryEdit {
    double riseM{}, bowM{}, thicknessM{}, openingOffsetM{}, openingSizeM{};
    std::string opening = "auto";
    organic::Ring lockedProfile;
    bool operator==(const BoundaryEdit&) const = default;
};
/// @brief Version-one editable room envelope. The default planner chooses all geometry and material roles.
struct RoomDesign {
    double depthM{}; ///< Positive local override of the room's optical depth. Projection stays orthographic.
    bool excavate{}; ///< Permit a strictly local cut into confirmed rock while preserving authored walks.
    std::map<std::string, BoundaryEdit> boundaries; ///< Keys are left, right, floor, roof and rear.
    bool operator==(const RoomDesign&) const = default;
};
/// @brief Cross-section or rear surface material role. Glazing can independently form a physical barrier.
enum class RoomRole { Back, Bearing, Partition, Floor, Roof, Glass, Lining };
/// @brief Independently queryable behaviour of one connected piece of solid architecture.
struct RoomProperties {
    bool structural{}, physical{}, traversable{}, shelters{}, visible = true;
    bool operator==(const RoomProperties&) const = default;
};
/// @brief Owned geometry after resolving shared boundaries and cutting physical passages.
/// @details Outline and holes describe solid area. A walk follows its exact upper contact in metres.
struct RoomPiece {
    organic::Id id, peer;
    std::string boundary;
    RoomRole role{};
    RoomProperties properties;
    organic::Ring outline, walk;
    std::vector<organic::Ring> holes;
    bool operator==(const RoomPiece&) const = default;
};
/// @brief Measured aperture on a physical boundary. Endpoints describe clearance, independent of movement.
struct RoomOpening {
    organic::Id owner, peer;
    std::string boundary;
    WorldPoint a, b;
    bool glazed{};
    bool operator==(const RoomOpening&) const = default;
};
} // namespace riot::architecture
