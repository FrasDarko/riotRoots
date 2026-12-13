#pragma once
/// @file
/// @brief Internal contracts between enclosure fitting, bearing validation and solid boundary generation.
#include "enclosure.hpp"

namespace riot::architecture::enclosure {
inline constexpr double jointM = .025;
inline constexpr double personM = 1.75;
/// @brief One unpublished space with borrowed authored intent and owned metric output.
struct Room {
    const Region* mark{};
    Building building;
    Id floorOwner, roofOwner, parent;
    std::map<std::string, Mount> lowerSeats;
    std::map<Id, size_t> pieceCounts;  ///< Distinguish repeated intervals between the same two source owners.
    Bounds clusterBounds{};            ///< Extent of the connected grounded rooms, before surface treatment.
    std::set<std::string> absentSides; ///< Explicit open frontage, distinct from a cut in a bearing wall.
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
/// @return Membership in the effective rock solid, excluding its erosion holes and cut cavities.
bool stoneAt(const legacyTerrain::RockSurface& rock, WorldPoint point);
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
/// @brief Cut shared, reserved and traversed intervals before emitting any physical wall or slab.
void boundary(Room& room, const std::string& side, const std::vector<Room>& rooms, const Site& site,
              std::vector<organic::Reservation>* clearances);
} // namespace riot::architecture::enclosure
