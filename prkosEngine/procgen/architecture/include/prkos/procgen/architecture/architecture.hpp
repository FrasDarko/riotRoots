/// @file
/// @brief Functional industrial spaces and derived architecture in metres, +Y down.
#pragma once
#include "prkos/procgen/architecture/roomEnvelope.hpp"
#include <map>
#include <memory>
#include <set>

namespace prkos::architecture {
/// How far every room reaches back from its front to its rear wall, metres: as deep as the rock's walkable
/// plates are in the default view (twice Perspective::gameplayDepthM), so that characters walk through the
/// middle of a room's floor as they do on the rock. A tunnel keeps its own cross-section.
inline constexpr double roomDepthM = 3.8;
using organic::Bounds;
using organic::Id;
using organic::Ring;
/// @brief Authored v3 area. The serialized profile, openness and layer spellings belong to the file format.
struct Region {
    Id id;
    Bounds bounds{};
    std::string purpose = "hall", openness = "auto", layer;
    bool snap = false, reservationOnly = false;
    std::vector<std::string> constraints;
    std::optional<RoomDesign> envelope{}; ///< Absent on historical column-and-infill regions.
    bool operator==(const Region&) const = default;
};
/// @brief Optional edits to one stable facade field. A lock fixes the role, not its metric outline.
/// @details Suppression closes an optional aperture. The planner still checks crossings, room function
/// and measured clearance. Variation selects the opening profile without changing roof or level seeds.
struct FieldChoice {
    std::string lockedRole;
    bool suppressOpening{};
    std::optional<std::uint32_t> variation;
    bool operator==(const FieldChoice&) const = default;
};
/// @brief A recorded planning decision. Source identifies the peer, bearing or reservation when applicable.
struct Decision {
    Id owner;
    std::string reason;
    Bounds bounds{};
    Id source{}, field{};
    std::vector<std::string> alternatives{}; ///< Constraint-eligible roles at the time of scoring.
    bool optionalOpening{};                  ///< Whether this bay can safely omit an aperture.
};
/// @brief One supported facade field. The upper outline runs left to right, the lower outline returns.
struct Panel {
    Id id, room, mount, target;
    std::vector<Id> roots;
    std::string role, reason;
    Ring outline, rim, seat;
    double depth{}, recess{};            ///< Metric wall plane and distance from rim to seat.
    bool daylightEligible{}, crossing{}; ///< Measured candidate predicates recorded before score selection.
    bool operator==(const Panel&) const = default;
};
/// @brief Shared hanging boundary or a crossbar fixed to two real columns.
struct Divider {
    Id id;
    std::vector<Id> mounts;
    WorldPoint a, b;
    bool operator==(const Divider&) const = default;
};
/// @brief Route contact at the side of an envelope. A shared primary root and headroom are required.
struct Entrance {
    Id connection, route, root, receiver;
    WorldPoint point;        ///< Crossing in unprojected metric coordinates.
    bool right{};            ///< Right edge when leaving the western building.
    Ring upperLap, lowerLap; ///< Optional measured overlap with the receiving landing.
    bool operator==(const Entrance&) const = default;
};
/// @brief Ground dug out for one room (prkos/level/excavation.hpp).
struct Cavity {
    Bounds box{};  ///< The box removed from the ground: the interior with its walls, roof and floor slab.
    bool buried{}; ///< Rock stood behind the middle of the room: it looks into rock, so no rear window.
    double shapeScale = 1.; ///< The share of its shape the room was dug for (roomOutline).
    bool operator==(const Cavity&) const = default;
};
/// @brief A supported building with a physical room envelope or an immutable historical rear roof frame.
struct Building {
    Id id, owner;
    Bounds bounds{};
    Ring roof, floor;
    std::vector<Mount> roots;
    std::map<Id, Id> deckReceivers; ///< Synthetic seat ID to the actual supporting, built gameplay route.
    std::shared_ptr<const organic::Structure> frame;
    std::vector<Panel> panels;
    std::vector<Divider> dividers;
    std::vector<Entrance> entrances;
    double frameDepth{}; ///< How far back the frame stands, metres.
    /// How far back the rear wall stands, metres: roomDepthM, or a tunnel's own; a building of the column
    /// grammar nested in another's region stands behind it, 5 m further back for each region around it.
    double wallDepth{};
    double seamPitchM = 3.6; ///< The pitch of the rear wall's panel joints (InfillDesign::panelSpacingM).
    double embeddingM = .35; ///< How far rock laps over the building's pieces (FrameDesign::embeddingM).
    WorldPoint eye{};
    /// Stable identity for identical rendered envelopes across site revisions. Geometry owns this tag.
    std::shared_ptr<const int> meshIdentity;
    std::shared_ptr<const int> rearIdentity{}; ///< Independent GPU cache key for the optical rear plane.
    std::vector<RoomPiece> shell{};            ///< Orthographic envelope pieces, ordered from rear to front.
    std::vector<RoomOpening> openings{};
    std::map<std::string, Ring> profiles{}; ///< Continuous editable boundaries before sharing or cutting.
    std::optional<Cavity> excavation{};     ///< The ground dug out for this room, if any.
    std::vector<Doorway> doorways{};        ///< The side walls' doorways at floor level.
};
/// @brief Effective room after fitting and inheritance. A contained deck supplies occupancy, not a floor.
struct Space {
    Id owner, parent;
    Bounds fittedBounds;
    std::string profile, layer;
    std::vector<Id> routes;
    bool conflict{};
};
/// @brief Immutable dependency-local output. Renderers and inspectors may retain it across unrelated edits.
struct Plan {
    std::vector<Space> spaces;
    std::vector<Id> occupiedRoutes; ///< Built routes inside an unblocked, non-exterior room.
    std::vector<Building> buildings;
    std::vector<Decision> decisions;
};
/// @brief Confirmed gameplay polyline and its physical bearing evidence.
struct Route {
    organic::Path path;
    std::vector<Id> roots;
    bool carriedByWall{}; ///< Still usable as a walk, but cannot found the enclosure carrying it.
    bool operator==(const Route&) const = default;
};
/// @brief Independent planning input. Regions use the original declarative coordinates.
/// @details All points are metres with +X right and +Y down. Only confirmed front routes may
/// supply a synthetic deck seat. Fitting surfaces may include drafts and never grant a bearing.
struct Site {
    std::uint32_t seed{};
    std::uint32_t
        levelSeed{}; ///< The level's own seed: rooms take their shapes from it wherever they are dug.
    std::vector<Region> regions;
    std::vector<Route> routes;
    std::vector<organic::Path>
        fitSurfaces; ///< Front authored surfaces near snap-enabled marks, including drafts.
    std::vector<Mount> mounts;
    std::vector<organic::Reservation> barriers;
    std::map<Id, std::string> fields;
    std::map<Id, FieldChoice> choices{};
    std::vector<organic::Path> beds{}; ///< Confirmed continuous bearings, including ground walks.
    /// Solid ground near the site. A room may not overlap it. Compared by identity: a changed region
    /// arrives as a new object.
    std::map<Id, std::shared_ptr<const SolidRegion>> ground{};
    std::vector<organic::Reservation> protectedSpace{}; ///< Gameplay-plane clearance constraints.
    std::map<Id, Bounds> footings{};          ///< Surveyed physical beds, with their measured depth.
    std::vector<organic::Path> groundWalks{}; ///< Walkable top of solid ground; it can replace a roof.
    /// Rooms dug into the ground (prkos/level/excavation.hpp). The ground above already has their boxes
    /// cut out. Such a room stands on the rock under its floor slab.
    std::map<Id, Cavity> excavations{};
    bool operator==(const Site&) const = default;
};
/// @brief Exclusive stage times in milliseconds, using a technical monotonic clock.
struct Timings {
    double spatialMs{}, organizationMs{}, boundaryMs{}, attachmentMs{}, frameMs{}, infillMs{};
    size_t generated{}, reused{}, framesBuilt{}, framesReused{};
};
/// @brief One cached roof with the full inputs needed for deterministic reuse.
struct Roof {
    organic::Input input;
    std::shared_ptr<const organic::Structure> frame;
};
/// @brief Per-site cache. A changed panel correction may reuse a roof with identical generation inputs.
struct Assembly {
    Site input;
    std::shared_ptr<const Plan> plan;
    std::vector<Roof> roofs;
};
/// @brief Rebuild the spatial organization of one connected site, borrowing compatible cached roof frames.
/// @param site Owned metric intent and confirmed supports. No camera, art or time input.
/// @param previous Optional prior assembly. Only exact roof request matches can be reused.
/// @param timings Accumulates measured phase costs.
/// @return Separately owned evidence and immutable output, including reasons for empty space.
Assembly organize(Site site, const Assembly* previous, Timings& timings);
/// @brief Project unshifted metric geometry onto a visual plane behind gameplay, using the historic 27 m
/// lens.
/// @param point Metric world point, +Y down.
/// @param eye Vanishing point fixed by the envelope's verified bearings.
/// @param depth Nonnegative setback in metres. Zero preserves the original point.
/// @return Metric preview position before the camera transform. Collision and authored data are unaffected.
WorldPoint projectBehind(WorldPoint point, WorldPoint eye, double depth);
/// @brief Return English inspector text for a recorded procedural decision code.
const char* explanation(std::string_view reason);
} // namespace prkos::architecture
