/// @file
/// @brief Buildings cast in one piece from rectangles a designer draws: a monolithic mass with the rooms
/// hollowed out of it, partitions and decks between them, and openings through them.
/// @details Metres, +X right, +Y down. Each drawn rectangle is one room's place in the level: its
/// bottom edge is the room's floor, exactly where characters walk. Rooms that share part of an edge,
/// or overlap, are one building; rooms that do not touch are separate buildings. Every edge of a room
/// is the line of the structure there:
///
/// - a side wall stands on the side edge, half inside the rectangle and half outside it; two rooms side
///   by side share one partition, `Style::partitionM` thick, centred on the edge they share;
/// - the slab above a room lies inside the top of the rectangle: its roof, `Style::wallM` thick, or, where
///   a room stands on it, a deck `Style::partitionM` thick, the floor of the upper room and the ceiling of
///   the lower;
/// - the floor slab of a room with nothing under it lies under its bottom edge.
///
/// Rooms drawn over each other share one hollow: an open space, with no wall through it.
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
/// 3. one smooth curve runs through all of it (prkos::geometry::smoothRing): its curvature never jumps,
///    there are no kinks and no short straight pieces within a curve;
/// 4. openings are cut (`openings`): a passage through a partition where two rooms have the height for
///    it, from the higher of their floors; a hatch through a deck; an entrance through an outer wall at
///    a room's floor, where ground outside meets it. The generator proposes them (`Style::autoPassages`
///    and the others); authored openings (`Opening`) move, resize, close or add them;
/// 5. the solid left (the footprint less the rooms' hollows and the open openings) is cast as one
///    piece (`section`): its outer faces as in step 2, the walls and ceilings inside following them a
///    wall's thickness away, partitions and decks straight, floors flat, every corner round. Round the
///    corners and where partitions and decks join the shell the structure thickens gradually
///    (`Style::cornerThickening`); the edges of openings are rounded by `Style::openingRadiusM`.
///
/// The cast shapes are for the eye only: the footprint, the openings' boxes, the floors and the solid
/// they give are exact and do not depend on how buildings are cast.
///
/// @code
///   std::vector<prkos::buildings::Room> rooms{{u"hall", {0, 12, -5, 0}}, {u"store", {12, 18, -3, 0}}};
///   prkos::buildings::Style style;                         // 0.5 m walls, 0.4 m partitions
///   auto built = prkos::buildings::generate(rooms, style); // one building: the two share a partition
///   const auto& hall = built.front();
///   hall.section;     // the cast cross-section, drawn
///   hall.hollows;     // the two rooms' hollows
///   hall.boundaries;  // the partition between them, centred on x = 12
///   hall.openings;    // a passage through it, proposed: 2.2 m tall, from the floor
///   hall.floors;      // where characters walk: y = 0, through the passage
///
///   // The designer raises the passage half a metre and closes it again later:
///   prkos::buildings::Opening raised{prkos::buildings::OpeningKind::Passage, u"hall", u"store"};
///   raised.at = .5;
///   built = prkos::buildings::generate(rooms, style, std::span{&raised, 1});
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace prkos::buildings {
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
    double wallM = .5; ///< Thickness of the outer structure: outer walls, roofs and floor slabs.
    /// Thickness of a partition between two rooms side by side and of a deck between two rooms one above
    /// the other. A wall partly shared and partly outside holds half a partition and half a wall.
    double partitionM = .4;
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
    /// How tall a passage or a side entrance is. A passage is proposed where two rooms have three
    /// quarters of it in common, an entrance where a room is that tall; where less than 0.5 m would be
    /// left over it, the opening takes all the height.
    double passageHeightM = 2.2;
    double passageWidthM = 1.2;  ///< How wide a hatch or a roof entrance is.
    double openingRadiusM = .35; ///< How far the rounding of an opening's edges runs along them.
    bool autoPassages = true;    ///< Propose a passage between rooms side by side.
    bool autoHatches = false;    ///< Propose a hatch between rooms one above the other.
    /// Propose entrances where ground outside meets a room's floor (see generate()).
    bool autoEntrances = true;
    double depthM = defaultDepthM; ///< How far back from the gameplay plane the building reaches.
    double bevelM = .06;           ///< Width of the bevel along the edges of the front cross-section.
    std::uint32_t seed{};          ///< Varies how far each side swells and where.
    /// @return Whether every value is finite and inside the range Foundry offers.
    bool valid() const;
    bool operator==(const Style&) const = default;
};

/// @brief What an opening goes through.
enum class OpeningKind {
    Passage,  ///< The partition between two rooms side by side.
    Hatch,    ///< The deck between two rooms one above the other.
    Entrance, ///< The outer structure of one room: a side wall or its roof.
};
/// @brief Which of its room's walls an entrance goes through.
enum class Wall { Left, Right, Roof };
/// @brief An opening as the designer decided it: authored. One opening at most goes through one place
/// (its kind, rooms and wall); an authored opening overrides the opening proposed there, or adds one
/// where none is.
struct Opening {
    OpeningKind kind{};
    Id room;     ///< Passage: the room on the left. Hatch: the room above. Entrance: the room it leads into.
    Id other;    ///< Passage: the room on the right. Hatch: the room below. Entrance: none.
    Wall wall{}; ///< Entrance: which wall of its room. Left for the others.
    bool closed{}; ///< Shut: the structure stays whole there.
    /// Where it starts along its track (Cut::track), metres: up from the track's foot for a passage or a
    /// side entrance, right from its left end for a hatch or a roof entrance. None: where proposed (a
    /// passage or a side entrance at its foot, the others in the middle).
    std::optional<double> at{};
    /// Its length along the track: the height of a passage or a side entrance, the width of a hatch or a
    /// roof entrance. None: the style's.
    std::optional<double> size{};
    /// @return Whether the two go through the same place.
    bool samePlace(const Opening& that) const {
        return kind == that.kind && room == that.room && other == that.other && wall == that.wall;
    }
    bool operator==(const Opening&) const = default;
};
/// @brief An opening of a cast building, open or closed.
struct Cut {
    /// As in force: the authored one, or the proposal; `at` and `size` are always set, kept inside the
    /// track.
    Opening opening;
    bool proposed{}; ///< The generator proposes an opening here.
    bool authored{}; ///< An authored opening decides it.
    /// The structure the opening can go through, exact: the partition or the deck the two rooms share,
    /// or the stretch of the room's outer wall or roof outside which no other room stands. A side
    /// wall's track starts at its lowest such stretch.
    Bounds track{};
    Bounds box{}; ///< What it takes away from the structure, exact, inside `track`; nothing when closed.
    bool operator==(const Cut&) const = default;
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
    bool operator==(const Hollow&) const = default;
};
/// @brief One ring of a building's cast cross-section.
struct SectionRing {
    Ring ring; ///< Solid on the right. For the eye only.
    /// For each edge (from point k to point k + 1): whether it faces into the building (a room, an
    /// opening) rather than out of it.
    std::vector<bool> inner;
    bool operator==(const SectionRing&) const = default;
};
/// @brief One building: rooms that touch, cast as one piece.
struct Building {
    std::vector<Id> rooms; ///< In document order.
    /// The outline of the rooms with their structure, exact: the outline first (clockwise on screen),
    /// then any court enclosed by rooms (counter-clockwise). Solid on the right of each ring.
    std::vector<Ring> footprint;
    /// The footprint cast, ring for ring: the silhouette of the building, its openings left out. For
    /// the eye only.
    std::vector<Ring> outline;
    std::vector<Hollow> hollows;      ///< Top to bottom, then left to right.
    std::vector<Boundary> boundaries; ///< Every shared stretch of edge, in the order of the room pairs.
    /// Every edge of the footprint divided among the rooms that form it, ring by ring, along each ring.
    /// Where two sides of different rooms meet in one line, a boundary between them reaches the outline.
    std::vector<Side> sides;
    /// Every opening at a place that exists, open or closed: passages in the order of the boundaries,
    /// then hatches, then entrances by room (left, right, roof).
    std::vector<Cut> openings;
    /// Where characters walk inside: the top of every floor and deck, through open passages and
    /// entrances to the outer face, as straight lines from left to right, each with the room it lies
    /// in; by room, then left to right. Exact. Gameplay.
    std::vector<Path> floors;
    /// The solid in the gameplay plane, exact: the footprint less the hollows and the open openings
    /// (solid on the right of each ring: the outer rings clockwise on screen, holes counter-clockwise).
    /// Gameplay: the cast shapes never change it.
    std::vector<Ring> solid;
    std::vector<SectionRing> section; ///< The solid cast, ring for ring: what is drawn.
    /// The inside of the building cast as the section is: its hollows with the open passages and hatches
    /// between them, solid on the right as holes of the section are. Behind it lies the rear wall; an
    /// entrance opens to the outside. For the eye only.
    std::vector<Ring> interior;
    Bounds bounds{}; ///< Of the cast outline.
    bool operator==(const Building&) const = default;
};

/// @brief Cast the buildings of a level.
/// @param rooms Authored rooms; one with no width or height is left out.
/// @param openings Authored openings; one at a place that does not exist (rooms that no longer touch) is
/// left out.
/// @param ground Where characters walk outside the buildings, such as the terrain's walking lines;
/// every building's roofs are ground too. With `Style::autoEntrances` an entrance is proposed through
/// every side wall whose room's floor ground meets: ground within 0.3 m of the floor, at most 1.5 m
/// outside the wall. A group of rooms that open into each other with no such entrance gets one where
/// ground lies at most 1.2 m below a floor, the nearest; one with no ground near gets none.
/// @return One building per group of touching rooms, in the order of each group's first room. Pure and
/// deterministic: the same input gives the same bytes on every platform. Linear in the number of points
/// it makes, quadratic in the rooms of one building.
/// @throws std::invalid_argument when the style is not valid().
std::vector<Building> generate(std::span<const Room> rooms, const Style& style,
                               std::span<const Opening> openings = {}, std::span<const Path> ground = {});
/// @brief Every place an opening can go through the buildings of `rooms`, open or not: for an editor that
/// adds openings.
/// @return Building by building, in the order of Building::openings: each with its track and where a new
/// opening there lies; `proposed` and `authored` are false.
/// @throws std::invalid_argument when the style is not valid().
std::vector<Cut> openingPlaces(std::span<const Room> rooms, const Style& style);
} // namespace prkos::buildings
