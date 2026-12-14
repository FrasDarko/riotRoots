#pragma once
/// @file
/// @brief Internal contracts between enclosure fitting, bearing validation and solid boundary generation.
#include "enclosure.hpp"

namespace riot::architecture::enclosure {
inline constexpr double jointM = .025;
inline constexpr double personM = 1.75;
inline constexpr double doorDepthM = 1.4; ///< Width of a doorway back from the gameplay plane.
/// @brief One unpublished space with borrowed authored intent and owned metric output.
struct Room {
    const Region* mark{};
    Building building;
    Id floorOwner, roofOwner, parent;
    std::map<std::string, Mount> lowerSeats;
    std::map<Id, size_t> pieceCounts;  ///< Distinguish repeated intervals between the same two source owners.
    Bounds clusterBounds{};            ///< Extent of the connected grounded rooms, before surface treatment.
    std::set<std::string> absentSides; ///< Explicit open frontage, distinct from a cut in a bearing wall.
    std::set<std::string> entrances;   ///< Sides that get an automatic exterior door (chooseEntrances).
    bool reachable{};                  ///< The room or a room it opens into has a way in from outside.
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
Room prepare(const Region& mark, const Site& site);
/// @return Specified or span-derived horizontal slab depth in metres.
double slabDepth(const Room& room, const std::string& side);
/// @brief Shape only published bearing intervals after all rooms have resolved openings and supports.
/// @param clearances Stable world-space exclusions from the neutral topology of this site.
void shapeBearings(Room& room, const Site& site, std::span<const organic::Reservation> clearances,
                   std::span<const Room> rooms, Plan& plan);
/// @brief Reconcile complete adjacent profiles before support resolution. Locks retain priority.
void shareProfiles(std::vector<Room>& rooms);
/// @return Whether all profiles join around a usable interior in the +Y-down metric plane.
bool validRoom(const Room& room);
/// @brief Grow grounded load paths from real receivers and already grounded rooms.
void findBearings(Room& room, const Site& site, const std::vector<Room>& rooms);
/// @brief Publish one connected polygon with optional walking line and stable terminal IDs.
void addPiece(Room& room, const std::string& side, RoomRole role, RoomProperties properties, Ring outline,
              Ring walk = {}, Id peer = {}, Id from = {}, Id to = {});
/// @brief Build the optical rear wall and an optional integrated aperture from its interior.
void backWall(Room& room);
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
} // namespace riot::architecture::enclosure
