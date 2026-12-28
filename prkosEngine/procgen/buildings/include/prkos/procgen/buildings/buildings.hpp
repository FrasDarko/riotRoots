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
/// The footprint, the openings' boxes, the floors and the solid they give are exact: what the generator lays
/// out with. What characters meet is the mass as it is cast (`section`), every curve of it: rounded roofs,
/// coves and haunches (prkos/level/builtGround.hpp).
///
/// Tunnels (`Tunnel`) are drawn as lines of points: corridors, slopes and shafts in one line. A tunnel is
/// the band of its clear width along its line, measured square to each segment: above the line where
/// it is the floor (`TunnelLine::Floor`, the line is where characters walk), on both sides where it is
/// the centre; a segment steeper than `shaftDeg` is a shaft round its axis. Its structure is a wall's
/// thickness round that band, thicker round its bends (`Style::cornerThickening`), its bends and
/// junctions round, its floors exactly as drawn. Tunnels that cross join into one space
/// (`Tunnel::autoConnect`). A tunnel that reaches a room is cast with its building in one piece: an
/// entrance is proposed where it passes through the room's wall, roof or floor slab, from the room's
/// floor up where the two floors meet. An end of a tunnel where ground meets its floor stays open.
///
/// Platforms (`Platform`) are drawn as lines of points too: the top of a slab, exactly where characters
/// walk; out of a wall or a cliff a cantilever, between two a bridge, between two heights a ramp. A
/// platform that reaches a room, a tunnel or another platform is cast with it in one piece: its top meets
/// a tunnel mouth's floor with no threshold and a closed wall without opening it, its underside blends
/// into what it joins. Under a slab that hangs free the generator places a support (`Support`): a bridge,
/// a cantilever or a branching column, anchored in the rock the caller describes (`Surroundings`) or in
/// the buildings; where nothing can anchor one, the place is reported (`Unsupported`). Supports are for
/// the eye only, like the casting. Windows (`Window`, prkos/procgen/buildings/windows.hpp) are cut into the
/// rear walls of rooms and tunnels last, where the finished building and the rock leave them room.
///
/// Buildings are set into the terrain: each room, tunnel and platform that asks to (`terrainMasking`, on
/// by default) takes the rock of its cast envelope (Building::cut),
/// derived again from the terrain and the buildings whenever either changes, so the terrain is never cut
/// for good and the order in which the two were drawn does not matter. Supports stand on the rock that
/// is left, a tunnel's end opens where the tunnel leaves the rock, and an entrance into the rock is not
/// proposed. terrainCut.hpp samples the cut for a renderer, prkos/level/builtGround.hpp the collision.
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
///
///   // A tunnel from the hall's floor out to the left, down a slope and into a shaft:
///   prkos::buildings::Tunnel tunnel{u"tunnel", {{{-12, 0}}, {{-6, 2}}, {{-3, 2}}, {{-3, 9}}}};
///   built = prkos::buildings::generate(rooms, style, {}, {}, std::span{&tunnel, 1});
///   built.front().tunnels;  // {u"tunnel"}: cast with the hall
///   built.front().openings; // ... and an entrance through the hall's left wall, from its floor
///
///   // A balcony out of the store's right wall, halfway up, over rock that ends at the wall:
///   prkos::buildings::Platform balcony{.id = u"balcony", .points = {{18.25, -2}, {26, -2}}};
///   prkos::buildings::Surroundings around;
///   around.rock = [](prkos::WorldPoint p) { return p.x < 18.25 && p.y > .5; };
///   built = prkos::buildings::generate(rooms, style, {}, {}, {}, std::span{&balcony, 1}, around);
///   built.front().supports; // one SupportLayout::Cantilever, anchored in the wall under the balcony
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/procgen/buildings/supports.hpp"
#include "prkos/procgen/buildings/windows.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace prkos::buildings {
/// How far a building reaches back from the gameplay plane by default, metres: as deep as the rock's
/// walkable plates in the default view.
inline constexpr double defaultDepthM = 3.8;

/// A level may ask for so many creatures in a room or a tunnel.
inline constexpr int mostInhabitants = 1000;
/// @brief One room as the designer drew it: authored.
struct Room {
    Id id;
    Bounds bounds{};               ///< Its place in the level; `bottom` is its floor.
    std::vector<Window> windows{}; ///< In its rear wall and its roof (prkos/procgen/buildings/windows.hpp).
    /// Set into the terrain where it lies in it: its envelope, inside and all, takes the rock
    /// (Building::cut). Off: the rock stays whole over it and it is drawn behind the rock, with no space
    /// of its own in the rock's collision.
    bool terrainMasking = true;
    /// How many creatures live in it, at the start and at most: for the game, the building is the same. None:
    /// the level says nothing about it.
    std::optional<int> inhabitants{};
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
    /// Width of the bevel along the edges of the front cross-section, where the edges are not `rounded`.
    double bevelM = .06;
    /// Round every edge of the cast section in depth (profile E): the front curves back into the faces
    /// running back over about 0.436 of the structure's local thickness (less than half of it and of the
    /// depth), the back likewise, and the rear wall meets floors and ceilings in a cove. Off: a flat front
    /// with a bevel. Supports are always rounded.
    bool rounded = true;
    double rearCoveM =
        .4; ///< With `rounded`: how far the cove where the rear wall meets a floor runs along them.
    /// How far forward from the rear wall the side wall returns at a doorway (a passage, or an entrance
    /// through a side wall): a jamb in the back of the depth; in front of it the passage stays free.
    double jambM = 1.42;
    /// How wide the end ribs of supports are: the scale of the support material. Bridges and columns
    /// scale their ribs by it, cantilevers are drawn in it.
    double ribM = .36;
    std::uint32_t seed{}; ///< Varies how far each side swells and where.
    /// How far the rock a building is set into covers its outer edge, metres: the contact. The rock is cut
    /// back to the building's envelope less this (Building::cut), so the rounded edge of the shell (profile
    /// E) disappears into it, but never nearer the building's inside, its openings and its tunnels' space
    /// than 4 cm: it never fills a passage. For the eye only; the terrain itself does not change.
    double contactM = .22;
    /// @return Whether every value is finite and inside the range Foundry offers.
    bool valid() const;
    bool operator==(const Style&) const = default;
};

/// @brief Where a tunnel's drawn line lies across it.
enum class TunnelLine {
    Floor,  ///< The line is the floor, where characters walk: the tunnel's space lies above it.
    Centre, ///< The line runs through the middle of the space: a wider tunnel widens to both sides.
};
/// A segment of a tunnel steeper than this, degrees from the horizontal, is a shaft: its line is the
/// shaft's axis, whatever the tunnel's line.
inline constexpr double shaftDeg = 70;
/// @return Whether the segment from `a` to `b` is a shaft.
bool isShaft(WorldPoint a, WorldPoint b);
/// @brief A point of a tunnel's line: authored.
struct TunnelPoint {
    WorldPoint at;
    /// The clear width here, metres; none: the tunnel's. Between two points the width changes evenly.
    std::optional<double> widthM{};
    bool operator==(const TunnelPoint&) const = default;
};
/// @brief A tunnel as the designer drew it: authored. Corridors, slopes and shafts are one tunnel.
struct Tunnel {
    Id id;
    std::vector<TunnelPoint> points; ///< At least two, in the order drawn; either way along.
    TunnelLine line = TunnelLine::Floor;
    /// The free space across it, metres, square to each segment and without the walls: the clear height
    /// of a corridor, the clear width of a shaft.
    double clearWidthM = 2.4;
    double wallM = .5;             ///< Thickness of its structure; the style's when `inherit`.
    double depthM = defaultDepthM; ///< How far back it reaches; the style's when `inherit`.
    double cornerRadiusM = 1;      ///< How round its bends are inside, metres.
    double junctionRadiusM = .5;   ///< How round its junctions with other tunnels and with rooms are.
    /// Join its space with the tunnels it crosses (that allow it too): no walls inside a junction. Off:
    /// each keeps its walls, and the designer joins them.
    bool autoConnect = true;
    /// Cut the terrain where it lies in it, so the passage shows: an editor draws it in front of the rock,
    /// otherwise behind.
    bool terrainMasking = true;
    bool inherit = true;              ///< Take the wall thickness and the depth from the buildings' style.
    std::vector<Window> windows{};    ///< In its rear wall, in the level's plane: vents, mostly.
    std::optional<int> inhabitants{}; ///< How many creatures live in it, as `Room::inhabitants`.
    /// @return Its wall thickness, as cast with `style`.
    double wall(const Style& style) const {
        return inherit ? style.wallM : wallM;
    }
    /// @return How far back it reaches, as cast with `style`.
    double depth(const Style& style) const {
        return inherit ? style.depthM : depthM;
    }
    /// @return The clear width at point `k`.
    double widthAt(size_t k) const {
        return points[k].widthM.value_or(clearWidthM);
    }
    /// @return Whether it has two points apart, and every value is finite and inside the range Foundry
    /// offers.
    bool valid() const;
    bool operator==(const Tunnel&) const = default;
};

/// A segment of a platform may be no steeper than this, degrees from the horizontal.
inline constexpr double platformSlopeDeg = 70;
/// @brief Whether a platform is carried by supports the generator places.
enum class SupportMode {
    Auto, ///< Supports where nothing carries it: a bridge, a cantilever or a column (see generate()).
    None, ///< None: the slab hangs free, its joints with what it reaches kept.
    /// As Auto, and inside a room too: there the room's own walls and floor carry it, and its supports stand
    /// in the room, in front of the rear wall. With Auto a room is kept free of them.
    Indoors,
};
/// @brief A platform as the designer drew it: authored. A slab whose top is its drawn line, where
/// characters walk; from a building or a cliff it is a cantilever, between two a bridge, between two
/// heights a ramp.
struct Platform {
    Id id;
    /// The top of the slab, at least two points, in the order drawn (either way along); x strictly
    /// monotonic, no segment steeper than platformSlopeDeg. Every point stays where it is drawn.
    std::vector<WorldPoint> points;
    double thicknessM = .4;    ///< Square to each segment; the same however far it spans.
    double endRoundingM = .15; ///< How round the lower corner of a free end is.
    /// How far it blends into the wall or the structure it joins, along the joint: its underside, and its
    /// top where a face rises from it. Two slabs that cross blend their tops by half of it.
    double jointRadiusM = .8;
    SupportMode supports = SupportMode::Auto;
    double depthM = defaultDepthM; ///< How far back it reaches; what it joins decides when `inherit`.
    double ribM = .36;             ///< The width of its supports' end ribs; the style's when `inherit`.
    /// Take the depth from the building it joins (the style's for rooms, the deepest tunnel's for
    /// tunnels alone, else the style's) and the rib width from the style.
    bool inherit = true;
    /// Set into the terrain where its slab lies in it: the slab takes the rock it overlaps and what stands
    /// on its ends lower than 2 m (the edge of a ledge a little higher than it), and nothing more: it digs
    /// no passage into a cliff it runs into. Off: the rock stays whole over it.
    bool terrainMasking = true;
    /// @return The width of its supports' end ribs, as cast with `style`.
    double rib(const Style& style) const {
        return inherit ? style.ribM : ribM;
    }
    /// @return Whether it has two points apart, x strictly monotonic, no segment too steep, and every
    /// value finite and inside the range Foundry offers.
    bool valid() const;
    bool operator==(const Platform&) const = default;
};
/// @brief Which layout a support has.
enum class SupportLayout {
    Bridge,     ///< bridgeGraph(): a free span between two bearings.
    Cantilever, ///< cantileverGraph(): a span from one bearing, its end free.
    Column,     ///< treeGraph(): a column under what no face holds, from what lies straight below it.
};
/// @brief A support the generator placed under a platform or under a building that hangs over the open.
/// Derived, for the eye only: it adds no walk surfaces and no solid; characters walk on the slab.
struct Support {
    Id platform; ///< The platform it carries; none for a support of the building's own underside.
    SupportLayout layout{};
    SupportGraph graph; ///< In the level's frame.
    /// supportOutline() of the graph, its joints with the buildings it is seated in rounded.
    std::vector<Ring> outline;
    SurfaceSettings depth; ///< Its depth, as supportSurface() takes it.
    /// supportSurface() of the outline with `depth`: what the rock and the structure it is joined to
    /// (SurfaceSettings::joined) hide left out, blended into that structure at its joints; empty in a
    /// draft (Surroundings::draft).
    std::vector<SurfaceVertex> surface;
    /// Of the rock the surface was made with: the terrain's revision (Surroundings::rockRevision) and what
    /// the buildings cut out of it near the support.
    std::uint64_t rockRevision{};
    /// A column whose foot stands on the top of a building (a slab, a deck, a roof) rather than on the
    /// ground: that building, into generate()'s result. SupportGraph::feet holds the foot and the stretch
    /// of that top it covers. None for a column on the ground and for the other layouts.
    std::optional<size_t> standsOn{};
    bool operator==(const Support&) const = default;
};
/// @brief Where a platform needs a support and nothing could anchor one: shown to the designer.
struct Unsupported {
    Id platform;
    WorldPoint at; ///< The middle of the stretch left free, on the slab's underside.
    bool operator==(const Unsupported&) const = default;
};
/// @brief What an opening goes through.
enum class OpeningKind {
    Passage,  ///< The partition between two rooms side by side.
    Hatch,    ///< The deck between two rooms one above the other.
    Entrance, ///< The outer structure of one room: a side wall or its roof.
};
/// @brief Which of its room's walls an entrance goes through. Only a tunnel goes through a floor slab.
enum class Wall { Left, Right, Roof, Floor };
/// @brief An opening as the designer decided it: authored. One opening at most goes through one place
/// (its kind, rooms and wall); an authored opening overrides the opening proposed there, or adds one
/// where none is.
struct Opening {
    OpeningKind kind{};
    Id room; ///< Passage: the room on the left. Hatch: the room above. Entrance: the room it leads into.
    /// Passage: the room on the right. Hatch: the room below. Entrance: the tunnel it leads to, or none.
    Id other;
    Wall wall{};   ///< Entrance: which wall of its room. Left for the others.
    bool closed{}; ///< Shut: the structure stays whole there.
    /// Where it starts along its track (Cut::track), metres: up from the track's foot for a passage or a
    /// side entrance, right from its left end for a hatch or an entrance through a roof or a floor. None:
    /// where proposed (a passage or a side entrance at its foot, an entrance from a tunnel where the
    /// tunnel passes, the others in the middle).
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
    /// It leads into solid rock (Surroundings::rock), not out: the rock that lies against it outside is not
    /// cut away for it. Only a side or roof entrance from outside can be; a proposal is never made where it
    /// would be, an authored opening stays, so the designer sees it. Derived.
    bool blocked{};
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
    Ring ring; ///< Solid on the right.
    /// For each edge (from point k to point k + 1): whether it faces into the building (a room, an
    /// opening, a tunnel) rather than out of it.
    std::vector<bool> inner;
    /// For each edge: how far back the face running back from it reaches, metres: the style's depth on a
    /// room, its tunnel's on a tunnel.
    std::vector<double> depth;
    /// For each edge: which platform's slab it is of, into Building::platforms; -1 for the rest. For what
    /// tells the parts of a finished building apart, not for the eye.
    std::vector<std::int32_t> platform;
    bool operator==(const SectionRing&) const = default;
};
/// @brief The part of a building's inside that a rear wall closes at one depth.
struct Interior {
    /// Solid on the right, as holes of the section are; filled even-odd (one may lie in another). For the
    /// eye only.
    std::vector<Ring> rings;
    double depthM{}; ///< Where the rear wall stands.
    bool operator==(const Interior&) const = default;
};
/// @brief What a part of a building's cut is the envelope of.
enum class CutOf { Rooms, Tunnels, Platform, Openings };
/// @brief A part of the rock a building takes: its envelope there, and how far back it reaches.
struct CutPart {
    std::vector<Ring> rings; ///< Solid on the right, filled by non-zero winding.
    double depthM{};         ///< How far back from the front of the building it reaches, metres.
    /// How far the rock left covers its outer edge, metres (cutField()): Style::contactM, for a platform's
    /// slab a quarter of its thickness at most, so that the slab shows.
    double contactM{};
    /// Where it does: the stretches of the rings' edges that the rock (Surroundings::rock, less what the
    /// buildings take) lies against outside, as lines. Along the rest the rock is cut right up to the edge,
    /// so that none of its surface shows on the shell where the rock only reaches the edge, as on a slab
    /// laid on it. Unset when the rock is not known: along every edge.
    std::optional<std::vector<std::vector<WorldPoint>>> covered{};
    CutOf of{}; ///< Its elements.
    bool operator==(const CutPart&) const = default;
};
/// @brief The surfaces of a fitting, three vertices a triangle, closed or open towards the back: what of them
/// is turned away from the eye is not drawn.
struct FittingSurfaces {
    std::vector<SurfaceVertex> wall;  ///< Of the building's own cast: where the fitting grows out of it.
    std::vector<SurfaceVertex> metal; ///< Of its own metal, drawn over `wall` and `glass`; casts no shadow.
    std::vector<SurfaceVertex> glass; ///< Its glass, which casts none either.
    bool operator==(const FittingSurfaces&) const = default;
};
/// @brief Something that hangs or stands in a building's rooms and is cast into its walls, such as a lamp
/// (prkos/procgen/lightFixtures/casting.hpp). generate() makes none: whoever derives them adds them. For the
/// eye only: no part of the solid, the walking lines or the cut.
struct Fitting {
    Id id;
    /// Its number among the caller's fittings: a renderer finds its colours and its light by it, so that
    /// these can change without its shape.
    std::uint16_t number{};
    std::shared_ptr<const FittingSurfaces> surfaces; ///< Shared, as long as the shape stays the same.
    bool operator==(const Fitting& that) const {
        return id == that.id && number == that.number &&
               (surfaces == that.surfaces || (surfaces && that.surfaces && *surfaces == *that.surfaces));
    }
};
/// @brief One building: rooms that touch, and the tunnels that reach them or each other, cast as one piece.
struct Building {
    std::vector<Id> rooms;   ///< In document order; none for tunnels on their own.
    std::vector<Id> tunnels; ///< In document order.
    /// The outline of the rooms with their structure, exact: the outline first (clockwise on screen),
    /// then any court enclosed by rooms (counter-clockwise). Solid on the right of each ring.
    std::vector<Ring> footprint;
    /// The footprint cast, ring for ring, then the cast outer faces of its tunnels: the silhouette of the
    /// building, its openings left out. For the eye only.
    std::vector<Ring> outline;
    std::vector<Hollow> hollows;      ///< Top to bottom, then left to right.
    std::vector<Boundary> boundaries; ///< Every shared stretch of edge, in the order of the room pairs.
    /// Every edge of the footprint divided among the rooms that form it, ring by ring, along each ring.
    /// Where two sides of different rooms meet in one line, a boundary between them reaches the outline.
    std::vector<Side> sides;
    /// Every opening at a place that exists, open or closed: passages in the order of the boundaries,
    /// then hatches, then entrances by room (left, right, roof), then entrances from tunnels by room and
    /// tunnel (left, right, roof, floor).
    std::vector<Cut> openings;
    /// Where characters walk inside: the top of every floor and deck, through open passages and
    /// entrances to the outer face, as straight lines from left to right, each with the room it lies
    /// in; by room, then left to right. Then the floors of the tunnels, as lines from left to right with
    /// the tunnel's identifier, exactly on its drawn line where that is the floor, cut where a shaft, a
    /// junction or a room's hollow takes over. Exact. Gameplay.
    std::vector<Path> floors;
    /// The solid before it is cast, exact: the footprint less the hollows and the open openings, with
    /// the tunnels' structure (solid on the right of each ring: the outer rings clockwise on screen,
    /// holes counter-clockwise).
    std::vector<Ring> solid;
    /// The free space of its tunnels, exact: the band of each one's clear width along its line, tunnels
    /// that join as one; solid on the right as a hollow's box is. Gameplay.
    std::vector<Ring> tunnelSpace;
    /// The solid cast, ring for ring: what is drawn, and gameplay: what characters stand on and run into.
    std::vector<SectionRing> section;
    /// The inside of the building cast as the section is: its hollows with the open passages and hatches
    /// between them (and the entrances into tunnels) at the style's depth, then the space of its tunnels
    /// outside them, deepest first. Behind each lies its rear wall; an entrance or a tunnel's open end
    /// opens to the outside, the rear wall ending on the inner edge of the entrance. For the eye only.
    std::vector<Interior> interior;
    std::vector<Id> platforms; ///< In document order.
    /// By platform in document order, along each from left to right; then the building's own, under
    /// its rooms (Support::platform empty).
    std::vector<Support> supports;
    std::vector<Unsupported> unsupported; ///< In the order of `supports`.
    /// The windows in the rear walls of its rooms and its tunnels, by room, then by tunnel, in document
    /// order, then those in its roofs, by room: fitted to the wall, the supports and the rock as they finally
    /// stand. For the eye only.
    std::vector<CastWindow> windows;
    /// The stretches of its roofs that have windows, by room, left to right.
    std::vector<RoofStretch> roofs;
    std::vector<Fitting> fittings; ///< What was hung in its rooms afterwards. For the eye only.
    /// The rock it takes where it is set into the terrain (Room::terrainMasking, Tunnel::terrainMasking,
    /// Platform::terrainMasking), as cast: the whole envelope of its rooms and of its tunnels (walls, floors,
    /// roofs and the space inside them, to the rear wall), the open openings through it and the slabs of its
    /// platforms, part by part with how far back each reaches; less the parts of the elements that keep the
    /// rock (their exact place, a room's grown by Style::maxSwellM). The terrain itself is never changed:
    /// T = T0 - cut, recomputed whenever either changes, so the order in which they were drawn does not
    /// matter. Its supports stand on the rock that is left. Gameplay too: the terrain's collision less this,
    /// with `section`, is what characters meet.
    std::vector<CutPart> cut;
    /// It cuts the terrain where it lies in it (`cut` is not empty): it has an element that does.
    bool masksTerrain{};
    Bounds bounds{}; ///< Of the cast outline and the supports.
    bool operator==(const Building&) const = default;
};

/// @brief What the buildings stand in: the rock, and what an editor already has.
struct Surroundings {
    /// Whether a point lies in the rock as the terrain has it, with its own caves (T0): supports anchor in
    /// what of it the buildings leave (Building::cut) and stand on it, and what of them lies in it is left
    /// out; a tunnel's end opens where the tunnel leaves it into free space and stays blind where it ends
    /// in it; an entrance that leads into it is `blocked`. None: no rock. Must be pure (the same point, the
    /// same answer).
    std::function<bool(WorldPoint)> rock;
    /// Whether rock lies behind a point of the plane anywhere between two depths, metres behind the gameplay
    /// plane: what closes off a rear wall from outside although the plane itself is free there (the back of a
    /// cave). None: only `rock` tells, which is taken to run on behind the plane. Must be pure.
    std::function<bool(WorldPoint, double, double)> rockBehind;
    /// Changes whenever `rock` does: supports cast with another revision are not reused.
    std::uint64_t rockRevision{};
    /// Leave out the supports' surfaces (an editor shows the outline while a gesture lasts).
    bool draft = false;
    /// Buildings generated before: a support with the same outline, depth and rock revision keeps its
    /// surface instead of solving it again.
    std::span<const Building> previous;
};

/// @brief Cast the buildings and tunnels of a level.
/// @param rooms Authored rooms; one with no width or height is left out.
/// @param openings Authored openings; one at a place that does not exist (rooms that no longer touch, a
/// tunnel that no longer passes) is left out.
/// @param ground Where characters walk outside the buildings, such as the terrain's walking lines;
/// every building's roofs are ground too. With `Style::autoEntrances` an entrance is proposed through
/// every side wall whose room's floor ground meets: ground at most a step of 0.5 m over or under the floor,
/// at most 1.5 m outside the wall. A group of rooms that open into each other with no such entrance gets one
/// where ground lies at most 1.2 m below a floor, the nearest; one with no ground near gets none. An end of a
/// tunnel is open where ground lies at most 0.3 m over or 1.2 m under its floor, as near as an entrance's,
/// unless the rock (`around`) fills the space past it.
/// @param tunnels Authored tunnels; an entrance is proposed where one passes through a room's outer wall,
/// roof or floor slab, unless an opening there already lets it through.
/// @param platforms Authored platforms. A platform that reaches a room's structure, a tunnel's or
/// another platform's, or lies on one, is cast with it in one piece: the seam goes, the openings stay open
/// (a platform never fills a tunnel's space or an open opening), and it blends into what it joins by
/// Platform::jointRadiusM, under the slab and above it, where a wall rises from its top in a cove; the tops
/// of two slabs that cross blend by half as much. The floors stay the drawn lines, up to the wall: the cove
/// rises over their end. Where what it joins is cast rounded away at the joint, the slab's cast runs on into
/// it and fills the notch under the drawn end, so only the joint is rounded; where the wall it joins is cast
/// thinner than drawn, the slab ends inside the wall and never shows in the room behind. Touching a closed
/// wall opens no entrance, but its top is ground for the open end of a tunnel: level with the tunnel's floor,
/// the two are one floor. A free end is rounded from below by Platform::endRoundingM, its top kept to the
/// drawn point. With SupportMode::Auto, where nothing lies under the slab (within 0.3 m of its underside: the
/// rock, other buildings and platforms, not rooms that stand on it), a stretch held at both ends is a bridge,
/// one held at one end a cantilever, and what no face holds stands on columns, each from what lies straight
/// below it: as many as the stretch's height asks for (a crown is about one and a half times as wide as
/// its column is tall), chosen for the least height in all. On the ground a column's foot spreads in ribs
/// the rock buries; on the top of another slab, a deck or a roof that reaches as far back, the trunk widens
/// into that top with no ribs along it (Support::standsOn, SupportFoot), its foot moved along the top where
/// the axis leaves the footprint no room. The slabs are taken from the highest down and each puts a column
/// under those it carries, so a load runs straight down from slab to slab; no column crosses another
/// structure or another support. With rock given, a building that hangs over the open is carried the same
/// way under its own underside (Support::platform empty), its columns 1.8 times as wide and under what
/// stands on its roofs. Short stretches the slab spans alone. A stretch that nothing under it can carry is
/// left free and listed in Building::unsupported.
/// @param around The rock as the terrain has it (T0) and what an editor already has (see Surroundings):
/// supports anchor in what the buildings leave of the rock, a tunnel's end opens only where it leaves the
/// rock into free space, and no entrance is proposed into it (Cut::blocked).
/// @return One building per group of touching rooms, joined by the tunnels and platforms that reach
/// them, in the order of each group's first room; then the tunnels on their own, joined by the platforms
/// that reach them, in the order of their first tunnel; then the platforms on their own. Pure and
/// deterministic: the same input gives the same bytes on every platform. Linear in the number of
/// points it makes, quadratic in the rooms of one building.
/// @throws std::invalid_argument when the style, a tunnel or a platform is not valid().
std::vector<Building> generate(std::span<const Room> rooms, const Style& style,
                               std::span<const Opening> openings = {}, std::span<const Path> ground = {},
                               std::span<const Tunnel> tunnels = {}, std::span<const Platform> platforms = {},
                               const Surroundings& around = {});
/// @brief Every place an opening can go through the buildings of `rooms`, open or not: for an editor that
/// adds openings.
/// @return Building by building, in the order of Building::openings: each with its track and where a new
/// opening there lies; `proposed` and `authored` are false.
/// @throws std::invalid_argument when the style or a tunnel is not valid().
std::vector<Cut> openingPlaces(std::span<const Room> rooms, const Style& style,
                               std::span<const Tunnel> tunnels = {});
} // namespace prkos::buildings
