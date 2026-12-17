/// @file
/// @brief Measured industrial free space in world metres, positive Y down.
#pragma once
#include "prkos/level/constructionIslands.hpp"
#include <array>
namespace prkos {
/// @brief One connected volume with a common physical floor and ceiling.
/// @details Each cell is ordered top-left, top-right, bottom-right, bottom-left.
/// Boundary keys use the legacy owner/terminal-face representation. Ambiguous keys cannot be pinned.
struct MeasuredSpace {
    std::string key, inferred, classification, floor, ceiling, substrate;
    std::string sky, rain, wind, daylight, visual,
        shelter; ///< Post-construction environmental and visual readings.
    bool ambiguous{};
    std::vector<std::array<WorldPoint, 4>> cells;
    double headroom{}, leftOpening{}, rightOpening{}, leftSill{}, rightSill{};
    organic::Bounds bounds{};
    std::vector<size_t> neighbors;
    /// @brief Clip the first metre above an industrial floor to the actual ceiling at both ends.
    /// @param cell One quadrilateral belonging to this space, in its documented vertex order.
    /// @return The reserved metric polygon, or no polygon for a natural or absent floor.
    std::optional<std::array<WorldPoint, 4>> treadClearance(std::array<WorldPoint, 4> cell) const;
};
/// @brief Exposed metric segment and its outward unit normal, with measured free reach capped at 6 m.
struct SurveyFace {
    std::string owner, use;
    std::string layer = "gameplay"; ///< A rear/frame mounting segment never supplies solid clearance.
    WorldPoint a, b, normal;
    double clearance{};
};
/// @brief Exposed endpoint of a traversable architectural surface, in metres.
/// @details The side sign is -1 on the left. Reach is the surveyed vertical clearance (capped at 6 m).
struct RoomLedge {
    organic::Id owner;
    WorldPoint position;
    int side{};
    double clearanceM{};
};
/// @brief Soil-rooted candidate envelope. No living object is generated.
struct GrowthSite {
    std::string owner;
    organic::Bounds bounds;
    std::vector<std::string> compatible;
    double rootDepth{}; ///< Depth of the qualifying soil at the surface.
    std::vector<std::string> attachments{},
        obstacles{}; ///< Owners in or within 1 m of the candidate envelope.
};
/// @brief Occupied or planned monotone strip in metres. Only seated front treads and survey solids are
/// physical.
struct SurveyBody {
    organic::Id id;
    std::string kind;
    organic::Ring profile;
    double depth;
    bool planned{};
    organic::Ring underside{}; ///< Optional lower contour sampled at the profile X stations, in metres.
    /// @return Lower boundary at the requested profile vertex. Constant sections retain the v3 thickness.
    WorldPoint lowerAt(size_t i) const {
        return underside.empty() ? WorldPoint{profile[i].x, profile[i].y + depth} : underside[i];
    }
};
/// @brief Conflict between a producer and a protected volume, including their intersecting extent.
struct SpatialConflict {
    organic::Id object, reservation;
    std::string effect;
    organic::Bounds bounds;
    bool planned{};
};
/// @brief Connected air volume or multilevel structure identified by its source owners.
struct SurveyGroup {
    std::string kind;
    std::vector<std::string> members;
};
/// @brief Free openings through the common interface of two authored regions on the same plane.
struct SurveyTransition {
    organic::Id from, to;
    std::string interfaceKind;
    std::vector<std::array<WorldPoint, 2>> openings;
};
/// @brief Derived physical evidence for inspection and export. Does not affect load-bearing geometry.
struct SpatialSurvey {
    std::vector<MeasuredSpace> spaces;
    std::vector<SurveyBody> bodies;
    std::vector<SpatialConflict> conflicts;
    std::vector<SurveyGroup> groups;
    std::vector<SurveyTransition> transitions;
    std::map<organic::Id, std::string> unsupported; ///< Unseated routes and surveyed solids keyed by owner.
    std::vector<SurveyFace> faces;
    std::vector<RoomLedge>
        roomLedges; ///< Open ends of generated floors and roofs, independent of controller thresholds.
    std::vector<SurveyFace>
        naturalFaces; ///< Soil and rock boundaries are surveyed without providing industrial sockets.
    std::vector<GrowthSite> growth;
    std::vector<SurveyMark> zones;  ///< Authored reservations and functional region constraints.
    std::vector<SurveyMark> design; ///< Fitted design regions with effective purpose and plane.
    std::vector<std::string> unresolved;
    /// @brief Analyze confirmed front treads and surveyed solids using a vertical edge sweep.
    /// @pre islands was updated from document. References are borrowed for this call only.
    static SpatialSurvey measure(const LevelDocument& document, const ConstructionIslands& islands);
    /// @return UTF-8 JSON with world coordinates, classifications, clearances and supported growth types.
    std::string report() const;
};
} // namespace prkos
