/// @file
/// @brief Buildings cast in one piece from rectangles a designer draws: a monolithic mass with the rooms
/// hollowed out of it.
/// @details Metres, +X right, +Y down. Each drawn rectangle is one room's place in the level: its
/// bottom edge is the room's floor, exactly where characters walk. Rooms that share part of an edge,
/// or overlap, are one building; rooms that do not touch are separate buildings. Every edge of a room
/// is the line of the structure there, `Style::wallM` thick:
///
/// - a side wall stands on the side edge, half inside the rectangle and half outside it, so two rooms
///   side by side share one partition;
/// - the slab above a room (its roof, or the deck the room above stands on) lies inside the top of the
///   rectangle, so two rooms one above the other share one deck, which is floor of the upper room and
///   ceiling of the lower;
/// - the floor slab of a room with nothing under it lies under its bottom edge.
///
/// The joined rectangles give the building's outline (its footprint), which is cast: corners rounded,
/// free faces bowed out between the joints of the rooms behind them. The hollow of each room is its
/// rectangle less the structure, with coves where the floor meets the walls and haunches under the
/// ceiling. The cast shapes are for the eye only: the footprint, the floors and the solid they give
/// are exact and do not depend on the style.
///
/// @code
///   std::vector<riot::buildings::Room> rooms{{u"hall", {0, 12, -5, 0}}, {u"store", {12, 18, -3, 0}}};
///   riot::buildings::Style style;                         // 0.5 m walls, the default casting
///   auto built = riot::buildings::generate(rooms, style); // one building: the two share a wall
///   const auto& hall = built.front();
///   hall.outline;     // the cast outline, drawn
///   hall.hollows;     // the two rooms' hollows
///   hall.boundaries;  // the partition between them, centred on x = 12
///   hall.floors;      // where characters walk: y = 0 in both
/// @endcode
#pragma once
#include "riot/geometry/shapes.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace riot::buildings {
/// How far a building reaches back from the gameplay plane by default, metres: as deep as the rooms
/// of the architecture generator and the rock's walkable plates in the default view.
inline constexpr double defaultDepthM = 3.8;

/// @brief One room as the designer drew it: authored.
struct Room {
    Id id;
    Bounds bounds{}; ///< Its place in the level; `bottom` is its floor.
    bool operator==(const Room&) const = default;
};

/// @brief How buildings are cast. Authored with the level; every value has a sensible default.
struct Style {
    double wallM = .5;       ///< Thickness of every wall, partition, deck, roof and floor slab.
    double rounding = .3;    ///< Radius of an outer corner, as a share of the smaller side of its room.
    double maxRadiusM = 2.4; ///< The largest radius of any corner of the outline.
    double swell = .02;      ///< How far a free face bows out, per metre of its length between two joints.
    double maxSwellM = .4;   ///< The furthest a face bows out.
    double coveM = .3;       ///< Radius of the cove where a room's floor meets its walls.
    double vault = .25; ///< Radius of a room's upper corners, as a share of the smaller side of its hollow.
    double depthM = defaultDepthM; ///< How far back from the gameplay plane the building reaches.
    double bevelM = .06;           ///< Width of the bevel along the edges of the front cross-section.
    std::uint32_t seed{};          ///< Varies how far each face bows.
    /// @return Whether every value is finite and inside the range Foundry offers.
    bool valid() const;
    bool operator==(const Style&) const = default;
};

/// @brief What two rooms share.
enum class Joint {
    Partition, ///< A wall between two rooms side by side.
    Deck,      ///< A slab between two rooms one above the other.
};
/// @brief A stretch of edge two rooms share: one partition or one deck, never two walls.
struct Boundary {
    Id first;  ///< The room on the left of a partition, or above a deck (the deck is its floor).
    Id second; ///< The room on the right of a partition, or below a deck (the deck is its ceiling).
    Joint joint{};
    WorldPoint a, b; ///< The shared stretch of the two rectangles' edges, left to right or top to bottom.
    bool operator==(const Boundary&) const = default;
};
/// @brief The space hollowed out of the mass for a room (for several rooms drawn over each other).
struct Hollow {
    std::vector<Id> rooms; ///< The rooms it is hollowed for, in document order.
    Ring box;              ///< Exact: the rooms' rectangles less the structure, hollow on the right.
    Ring outline;          ///< Cast: with coves and haunches, hollow on the right. For the eye only.
    bool operator==(const Hollow&) const = default;
};
/// @brief One building: rooms that touch, cast as one piece.
struct Building {
    std::vector<Id> rooms; ///< In document order.
    /// The outline of the rooms with their structure, exact: the outline first (clockwise on screen),
    /// then any court enclosed by rooms (counter-clockwise). Solid on the right of each ring.
    std::vector<Ring> footprint;
    std::vector<Ring> outline;        ///< The footprint cast, ring for ring. For the eye only.
    std::vector<Hollow> hollows;      ///< Top to bottom, then left to right.
    std::vector<Boundary> boundaries; ///< Every shared stretch of edge, in the order of the room pairs.
    std::vector<Path> floors;         ///< The walking line of each room's floor, as drawn. Gameplay.
    /// The solid in the gameplay plane, exact: the footprint with the hollows' boxes cut out (even-odd,
    /// solid on the right of each ring). Gameplay: the cast outline never changes it.
    std::vector<Ring> solid;
    Bounds bounds{}; ///< Of the cast outline.
    bool operator==(const Building&) const = default;
};

/// @brief Cast the buildings of a level.
/// @param rooms Authored rooms; one with no width or height is left out.
/// @return One building per group of touching rooms, in the order of each group's first room. Pure and
/// deterministic: the same rooms and style give the same bytes on every platform. Linear in the number
/// of points it makes, quadratic in the rooms of one building.
/// @throws std::invalid_argument when the style is not valid().
std::vector<Building> generate(std::span<const Room> rooms, const Style& style);
} // namespace riot::buildings
