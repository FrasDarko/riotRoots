#pragma once
/// @file
/// @brief Internal contracts between enclosure fitting, bearing validation and solid boundary generation.
#include "enclosure.hpp"

namespace riot::architecture::enclosure {
inline constexpr double jointM = .025;
inline constexpr double personM = 1.75;
inline constexpr double doorDepthM = 1.4;   ///< Width of a doorway back from the gameplay plane.
inline constexpr double propDepthM = .9;    ///< Depth of a prop's column and arms (roomProps.cpp).
inline constexpr double columnM = 1.1;      ///< Least clear drop under a slab for a prop's column.
inline constexpr double tunnelDepthM = 1.8; ///< Depth of a tunnel from the gameplay plane to its rear wall.
inline constexpr double lowNeighbourM =
    1.2; ///< How far below a room's roof a neighbour's must stand to free its wall.
inline constexpr double neighbourSlabM = .6; ///< The slab taken to stand over a neighbour's roof.
/// @brief A branching support under a floor corner that nothing carries at floor level: a column
/// with an arm out under the wall and an arm in under the floor, cast like the columns under a deck.
struct Prop {
    Mount foot;                ///< The receiver under the column's axis.
    Ring outline;              ///< The column and its arms, fused into one casting.
    std::vector<Ring> holes{}; ///< The apertures that lighten its arms.
};
/// @brief A place a prop's column may stand: its offset inward from the floor corner and the reach of
/// its inner arm.
struct PropLayout {
    double offset, reach;
};
/// @brief One unpublished space with borrowed authored intent and owned metric output.
struct Room {
    const Region* mark{};
    Building building;
    Id floorOwner, roofOwner, parent;
    std::map<std::string, Prop> lowerSeats;
    std::map<Id, size_t> pieceCounts;  ///< Distinguish repeated intervals between the same two source owners.
    Bounds clusterBounds{};            ///< Extent of the connected grounded rooms, before surface treatment.
    std::set<std::string> absentSides; ///< Explicit open frontage, distinct from a cut in a bearing wall.
    std::set<std::string> entrances;   ///< Sides that get an automatic exterior door (chooseEntrances).
    bool reachable{};                  ///< The room or a room it opens into has a way in from outside.
    bool shapeLimited{};               ///< The ground kept the shell's shape from departing fully.
    bool grounded{};
    std::string refusal;
    /// @return The joined roof, walls and fitted floor in clockwise order in the +Y-down world.
    Ring outline() const;
};

/// @return Authored choice for this boundary, or the stable default if absent.
const BoundaryEdit& choice(const Region& region, const std::string& side);
/// @return Whether two metric intervals intersect by more than the assembly joint tolerance.
bool overlaps(double a, double b, double c, double d);
/// @return Whether a distinct region is fully contained in another.
bool contains(Bounds outer, Bounds inner);
/// @brief Fit four joined wall and deck profiles to the intent and confirmed walking surfaces.
/// @param unbuilt Rooms that will not be built: they do not limit this room's shape.
Room prepare(const Region& mark, const Site& site, const std::set<Id>& unbuilt = {});
/// @return Specified or span-derived horizontal slab depth in metres.
double slabDepth(const Room& room, const std::string& side);
/// @brief Shape only published bearing intervals after all rooms have resolved openings and supports.
/// @param clearances Stable world-space exclusions from the neutral topology of this site.
void shapeBearings(Room& room, const Site& site, std::span<const organic::Reservation> clearances,
                   std::span<const Room> rooms, Plan& plan);
/// @brief Let the free outer faces of a room's walls and slabs swell irregularly, as a cast or grown
/// shell does: outwards only, by smooth noise up to 17 cm, tapering where a face meets another piece,
/// another room, rock, a doorway or protected space. Upper faces keep their line.
void swellExterior(Room& room, const Site& site, std::span<const organic::Reservation> clearances,
                   std::span<const Room> rooms, Plan& plan);
/// @brief Stand the room's structural frame in front of its rear wall: ribs between its floor and its
/// ceiling at about the frame's spacing, each a little different, flaring into both and tied by a beam
/// under the ceiling and a sill on the floor. A tunnel meets a room with one heavier portal rib. Ribs
/// keep clear of the rear windows and inside the shell; they never collide.
void frameRoom(Room& room, const std::vector<Room>& rooms, const Site& site);
/// @brief Join touching organic rooms where they leave a re-entrant corner: a lower roof, or a roof
/// running on past the room standing on it, meets the other's wall in a concave round (a cove); a
/// higher floor, or one overhanging the room under it, is carried into the other's wall by a bracket
/// under it. Each is a physical piece of the room whose roof or floor it lies on, named `joint`, and
/// only where it stays out of every space, doorway, opening, protected space, rock and walk.
void joinRooms(std::vector<Room>& rooms, const Site& site, std::span<const organic::Reservation> clearances);
/// @brief Reconcile complete adjacent profiles before support resolution. Locks retain priority.
/// Rooms in `unbuilt` share nothing.
void shareProfiles(std::vector<Room>& rooms, const std::set<Id>& unbuilt = {});
/// @return Whether all profiles join around a usable interior in the +Y-down metric plane.
bool validRoom(const Room& room);
/// @brief Grow grounded load paths from real receivers and already grounded rooms.
void findBearings(Room& room, const Site& site, const std::vector<Room>& rooms);
/// @brief Publish one connected polygon with optional walking line and stable terminal IDs.
void addPiece(Room& room, const std::string& side, RoomRole role, RoomProperties properties, Ring outline,
              Ring walk = {}, Id peer = {}, Id from = {}, Id to = {});
/// @brief Build the optical rear wall, its windows, and recessed bays where its infill leaves the frame
/// bare (InfillDesign).
void backWall(Room& room);
/// @brief Cut the rear wall's windows: one in the middle, or up to three spread along it, glazed or
/// open, as wide in all as the infill's window density asks.
/// @param rear The rear wall's place in the room's shell.
void windows(Room& room, size_t rear);
/// @brief Give every group of connected rooms a way in. A side wall gets an automatic door where
/// walkable ground, a route or another room's floor lies at its threshold. A group with no such
/// side, no open frontage and no route through it gets one door where the drop outside is least.
void chooseEntrances(std::vector<Room>& rooms, const Site& site);
/// @brief Cut shared, reserved and traversed intervals before emitting any physical wall or slab.
void boundary(Room& room, const std::string& side, const std::vector<Room>& rooms, const Site& site,
              std::vector<organic::Reservation>* clearances);
/// @brief Give every piece of every grounded room its depth and its exposed upper edges, once all
/// shells are final. A piece shared with another room reaches as deep as the deeper of the two; a
/// landing or a ramp only as deep as the doorway it leads through. An edge is covered where a physical piece
/// of any room rests on it or ground lies over it, including a dug room's roof under the rock it was cut
/// from.
void exposeTops(std::vector<Room>& rooms, const Site& site);
/// @return Where a prop may stand under the room, best first: a column well inside the corner whose
/// arms spread both ways, then one nearer the corner, then one on the corner with an inner arm only.
std::vector<PropLayout> propLayouts(const Room& room);
/// @brief What a prop casts besides its trunk: how far its long inner limb reaches along the floor
/// (none under .6 m), the limbs left out, and the sill that carries the wall's foot.
struct PropCast {
    double reach;
    unsigned dropped = 0; ///< Bit k leaves out the part named `limb<k>` (a twig goes with its limb 1).
    bool outer = true, sill = true;
    bool operator==(const PropCast&) const = default;
};
/// @brief Cast a prop under one side of the room: a trunk rising from `foot` that forks into limbs
/// (out to the wall's face, along the floor inwards, a twig from the long one), each arriving upright
/// under the slab with a flaring head, as a deck column's arms spread under its deck. A receiver
/// less than columnM under the slab gets a pedestal under the wall instead, its foot following `bed`.
/// @return The trunk, then its limbs `limb0` to `limb3` and its sill; or the pedestal.
std::vector<organic::Part> propParts(const Room& room, const std::string& side, const Mount& foot,
                                     const Ring& bed, PropCast cast, std::uint32_t seed);
/// @brief Fuse a prop's column and arms into one casting, as a deck's are fused.
Prop fuseProp(const Mount& foot, std::span<const organic::Part> parts);
/// @return Whether one casting of a prop keeps clear of other rooms, protected space, routes and the
/// runner's headroom over them, and the ground (but for its sole, standing at `footY`).
bool propFits(const Room& room, const organic::Part& part, const Id& receiver, double footY,
              const std::vector<Room>& rooms, const Site& site);
} // namespace riot::architecture::enclosure
