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
/// The joined rectangles give the building's outline (its footprint): which rooms are one building,
/// where it has notches and which spaces between rooms stay open. The rooms give it its character. In
/// this order:
///
/// 1. every edge of the footprint is divided among the rooms whose structure forms it (`sides`), also
///    where two rooms' roofs or walls run on in one line and the union shows no trace of their joint;
/// 2. each room's stretch swells by its own size (a wide room's roof broad and calm, a tall room's
///    walls softly, a narrow room hardly at all), a face draws in between two rooms' swellings where
///    one passes on to the next, and each corner is rounded by its room in a circular arc (a small
///    room almost into a capsule, a tall one's top into a dome) or, where rooms meet, filled with a
///    broad cove that narrow notches keep small;
/// 3. one smooth curve runs through all of it (riot::geometry::smoothRing): its curvature never jumps,
///    there are no kinks and no short straight pieces within a curve;
/// 4. the hollow of each room is its rectangle less the structure; its walls and ceiling follow the
///    faces outside them a wall's thickness away, so straight walls keep their thickness, and its floor
///    stays flat. Round its corners and where partitions and decks join the shell, the structure
///    thickens gradually (`Style::cornerThickening`).
///
/// The cast shapes are for the eye only: the footprint, the floors and the solid they give are exact
/// and do not depend on the style.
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
    double wallM = .5; ///< Thickness of every wall, partition, deck, roof and floor slab.
    /// How far the curve of an outer corner runs along its edges, as a share of the smaller side of its
    /// room. A room of less area than an 8 m square gets up to three times as much (the smallest become
    /// capsules), a tall room's top more, a building's foot half; where rooms meet, the cove between
    /// them takes this share of the smaller room, widened by `cornerThickening`.
    double rounding = .35;
    double maxRadiusM = 3; ///< The furthest the curve of any corner runs along an edge.
    double swell = .025;   ///< How far a room's free side bows out, per metre of its length.
    double maxSwellM = .4; ///< The furthest a side bows out; nor more than 8 % of its room across it.
    /// How much each room shows as a cell of its own: 0 lets the rooms along one face swell as one, 1
    /// swells each on its own, so the face draws in where they meet.
    double cellDefinition = .65;
    /// How deep a wall or roof draws in where two rooms meet, between their swellings: 1 as deep as the
    /// smaller of them rises, but no more than 40 % of a wall.
    double jointPinch = .5;
    double asymmetry = .35; ///< How unlike the sides of one room are: how far each swells, where it peaks.
    /// How much the structure thickens where it turns: 0 keeps every wall its thickness all round; at 1
    /// it is twice as thick in the middle of a rounded corner, and the haunches where partitions and
    /// decks join the shell, and the coves between rooms outside, are three times as wide. Straight walls
    /// keep their thickness.
    double cornerThickening = .4;
    /// How far the cove where a room's floor meets its walls runs along them; under the building's rounded
    /// foot at least as far as keeps the foot its thickness.
    double coveM = .45;
    /// How far the haunch where a partition or a deck joins a room's ceiling runs along them, as a share
    /// of the smaller side of its hollow, widened by `cornerThickening`. Under a rounded outer corner the
    /// inner corner follows that corner instead.
    double vault = .3;
    double depthM = defaultDepthM; ///< How far back from the gameplay plane the building reaches.
    double bevelM = .06;           ///< Width of the bevel along the edges of the front cross-section.
    std::uint32_t seed{};          ///< Varies how far each side swells and where.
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
/// @brief A stretch of the footprint formed by one room's structure.
struct Side {
    Id room;
    WorldPoint a, b; ///< Along its footprint ring: the solid lies on the right.
    bool operator==(const Side&) const = default;
};
/// @brief The space hollowed out of the mass for a room (for several rooms drawn over each other).
struct Hollow {
    std::vector<Id> rooms; ///< The rooms it is hollowed for, in document order.
    Ring box;              ///< Exact: the rooms' rectangles less the structure, hollow on the right.
    /// Cast: coves and haunches, its walls and ceiling following the cast faces outside them; hollow on
    /// the right. For the eye only.
    Ring outline;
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
    /// Every edge of the footprint divided among the rooms that form it, ring by ring, along each ring.
    /// Where two sides of different rooms meet in one line, a boundary between them reaches the outline.
    std::vector<Side> sides;
    std::vector<Path> floors; ///< The walking line of each room's floor, as drawn. Gameplay.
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
