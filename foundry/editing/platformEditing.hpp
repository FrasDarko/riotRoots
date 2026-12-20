/// @file
/// @brief The rules of drawing and editing building platforms (prkos/procgen/buildings), without a window:
/// what a point snaps to, where a point may go so that the platform stays one a generator casts (running
/// one way across, no segment steeper than prkos::buildings::platformSlopeDeg), which part of a platform
/// lies under the pointer and inserting a point. The Building tool's Platform mode and the Select tool
/// apply them.
/// @code
///   const auto& doc = session.document();
///   auto snap = foundry::snapPlatformPoint(pointer, .4, grid, doc.buildingPlatforms, doc.buildingTunnels,
///                                          doc.buildingRooms, session.buildingGround());
///   auto platform = doc.buildingPlatforms[0];
///   platform.points.back() = foundry::keepPlatformPoint(platform, platform.points.size() - 1, snap.at);
///   if (const auto part = foundry::platformPartAt(platform, pointer, .2)) {
///       if (part->kind == foundry::PlatformPart::Segment) {
///           platform = foundry::withPlatformPoint(platform, part->index, part->at); // a double click
///       }
///   }
/// @endcode
#pragma once
#include "editing/gridSettings.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <optional>
#include <span>

namespace foundry {
/// @brief What a point of a platform snapped to, from the weakest to the strongest.
enum class PlatformTarget {
    Free,        ///< Nothing: snapping is off.
    Grid,        ///< The grid.
    Step,        ///< A 15° step from the point before (Shift).
    Ground,      ///< A walking line of the terrain or an authored path: where it lands on the ground.
    RoomFloor,   ///< A room's floor.
    Platform,    ///< Another platform's top.
    TunnelFloor, ///< The floor at the end of a tunnel: its mouth, without a threshold.
    PlatformEnd, ///< The end of another platform.
};
/// @return What the canvas calls a target, in English: "room floor", "tunnel floor".
const char* targetName(PlatformTarget target);
/// @brief Where a point of a platform goes, and why.
struct PlatformSnap {
    prkos::WorldPoint at{};
    PlatformTarget target = PlatformTarget::Free;
    prkos::Id owner; ///< The room, tunnel, platform or path snapped to; none for the grid.
};
/// @brief Snap a point of a platform. Within `reach` of the pointer, the first that applies: the end of a
/// platform, the floor at the end of a tunnel (its line where that is its floor, else the floor under its
/// centre line), the nearest platform's top, a room's floor (at the grid's nearest x), the nearest
/// walking line of `ground` (where the grid's nearest point falls on it, if that is in reach too); else
/// the grid.
/// @param grid The grid; without a step on an axis the point keeps its place there.
/// @param skip A platform the point belongs to (being edited): not a target.
PlatformSnap snapPlatformPoint(prkos::WorldPoint point, double reach, const SnapGrid& grid,
                               std::span<const prkos::buildings::Platform> platforms,
                               std::span<const prkos::buildings::Tunnel> tunnels,
                               std::span<const prkos::buildings::Room> rooms,
                               std::span<const prkos::Path> ground, const prkos::Id& skip = {});
/// @return The point nearest `point` that point `k` of `platform` may take: across, between the points
/// beside it and at least prkos::minimumPointSpacingM from them, on the side the platform runs; up or
/// down, no segment to them steeper than prkos::buildings::platformSlopeDeg. `k` equal to the number of
/// points places a new last point (a platform being drawn): its first segment may run either way.
prkos::WorldPoint keepPlatformPoint(const prkos::buildings::Platform& platform, size_t k,
                                    prkos::WorldPoint point);

/// @brief A part of a platform under the pointer.
struct PlatformPart {
    enum Kind {
        Point,   ///< Its point `index`.
        Segment, ///< Its top from point `index` to the next, or the slab under it.
    } kind{};
    size_t index{};
    prkos::WorldPoint at{}; ///< The nearest point of its top.
};
/// @return The part within `reach` of `point`: a point, then a segment of its top; else the segment
/// whose slab (its thickness under the top) holds `point`.
std::optional<PlatformPart> platformPartAt(const prkos::buildings::Platform& platform,
                                           prkos::WorldPoint point, double reach);
/// @return The platform with a point at `at` inserted after point `segment`.
prkos::buildings::Platform withPlatformPoint(const prkos::buildings::Platform& platform, size_t segment,
                                             prkos::WorldPoint at);
} // namespace foundry
