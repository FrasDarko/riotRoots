/// @file
/// @brief Functional industrial spaces and derived architecture in metres, +Y down.
#pragma once
#include "riot/organic.hpp"
#include <map>
#include <memory>

namespace riot::architecture {
using organic::Bounds;
using organic::Id;
using organic::Ring;
/// @brief Authored v3 area. The serialized profile, openness and layer spellings belong to the file format.
struct Region {
    Id id;
    Bounds bounds;
    std::string purpose = "hall", openness = "auto", layer;
    bool snap = false, reservationOnly = false;
    std::vector<std::string> constraints;
    bool operator==(const Region&) const = default;
};
/// @brief A recorded planning decision. Source identifies the peer, bearing or reservation when applicable.
struct Decision {
    Id owner;
    std::string reason;
    Bounds bounds{};
    Id source{}, field{};
};
/// @brief One supported facade field. The upper outline runs left to right, the lower outline returns.
struct Panel {
    Id id, room, mount, target;
    std::vector<Id> roots;
    std::string role, reason;
    Ring outline, rim, seat;
    double depth{}, recess{};
};
/// @brief Shared hanging boundary or a crossbar fixed to two real columns.
struct Divider {
    Id id;
    std::vector<Id> mounts;
    WorldPoint a, b;
};
/// @brief One verified secondary roof assembly. Its immutable frame never enters primary gameplay geometry.
struct Building {
    Id id, owner;
    Bounds bounds{};
    Ring roof, floor;
    std::vector<Mount> roots;
    std::shared_ptr<const organic::Structure> frame;
    std::vector<Panel> panels;
    std::vector<Divider> dividers;
    double frameDepth{}, wallDepth{};
    WorldPoint eye{};
};
/// @brief Immutable dependency-local output. Renderers and inspectors may retain it across unrelated edits.
struct Plan {
    std::vector<Id> occupiedRoutes; ///< Built routes inside an unblocked, non-exterior room.
    std::vector<Building> buildings;
    std::vector<Decision> decisions;
};
/// @brief Confirmed gameplay polyline and its physical bearing evidence.
struct Route {
    organic::Path path;
    std::vector<Id> roots;
    bool operator==(const Route&) const = default;
};
/// @brief Independent planning input. Regions use the original declarative coordinates.
struct Site {
    std::uint32_t seed{};
    std::vector<Region> regions;
    std::vector<Route> routes;
    std::vector<organic::Path>
        fitSurfaces; ///< Front authored surfaces near snap-enabled marks, including drafts.
    std::vector<Mount> mounts;
    std::vector<organic::Reservation> barriers;
    std::map<Id, std::string> fields;
    bool operator==(const Site&) const = default;
};
/// @brief Exclusive stage times in milliseconds, using a technical monotonic clock.
struct Timings {
    double spatialMs{}, attachmentMs{}, frameMs{}, infillMs{};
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
WorldPoint projectBehind(WorldPoint point, WorldPoint eye, double depth);
/// @brief Return English inspector text for a recorded procedural decision code.
const char* explanation(std::string_view reason);
} // namespace riot::architecture
