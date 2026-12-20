/// @file
/// @brief The rules of drawing and editing building tunnels (prkos/procgen/buildings), without a window:
/// what a point snaps to, Shift's 15° steps, which part of a tunnel lies under the pointer, the width
/// handles and inserting a point. The Building tool's Tunnel mode and the Select tool apply them.
/// @code
///   const auto& doc = session.document();
///   const auto snap = foundry::snapTunnelPoint(pointer, .4, grid, doc.buildingTunnels, doc.buildingRooms,
///                                              session.buildings());
///   if (snap.target == foundry::TunnelTarget::Tunnel) {
///       // a click here starts a branch of snap.owner
///   }
///   auto tunnel = doc.buildingTunnels[0];
///   if (const auto part = foundry::tunnelPartAt(tunnel, pointer, .2, true)) {
///       if (part->kind == foundry::TunnelPart::Segment) {
///           tunnel = foundry::withPoint(tunnel, part->index, part->at); // a double click inserts one
///       }
///   }
/// @endcode
#pragma once
#include "editing/gridSettings.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <optional>
#include <span>

namespace foundry {
/// @brief What a point of a tunnel snapped to, from the weakest to the strongest.
enum class TunnelTarget {
    Free,      ///< Nothing: snapping is off.
    Grid,      ///< The grid.
    Step,      ///< A 15° step from the point before (Shift).
    RoomFloor, ///< A room's floor.
    Tunnel,    ///< Another tunnel's line: a branch.
    Opening,   ///< An opening of a cast building: its foot.
    TunnelEnd, ///< The end of another tunnel.
};
/// @return What the canvas calls a target, in English: "room floor", "tunnel end".
const char* targetName(TunnelTarget target);
/// @brief Where a point of a tunnel goes, and why.
struct TunnelSnap {
    prkos::WorldPoint at{};
    TunnelTarget target = TunnelTarget::Free;
    prkos::Id owner; ///< The room or tunnel snapped to; none for the grid.
};
/// @brief Snap a point of a tunnel. Within `reach` of the pointer, the first that applies: the end of a
/// tunnel, the foot of an open opening of `cast` (the middle of its floor edge in a side wall, of its
/// outer face in a roof or a floor), the nearest tunnel's line (where the grid's nearest point falls on
/// it, if that is in reach too), a room's floor (at the grid's nearest x); else the grid.
/// @param grid The grid; without a step on an axis the point keeps its place there.
/// @param skip A tunnel the point belongs to (being edited): not a target.
TunnelSnap snapTunnelPoint(prkos::WorldPoint point, double reach, const SnapGrid& grid,
                           std::span<const prkos::buildings::Tunnel> tunnels,
                           std::span<const prkos::buildings::Room> rooms,
                           std::span<const prkos::buildings::Building> cast, const prkos::Id& skip = {});
/// @return The point of the segment from `a` to `b` nearest `point`; with a step in `grid` the one nearest
/// the grid's point nearest `point`, where that is within `reach` of `point`.
prkos::WorldPoint pointOnSegment(prkos::WorldPoint point, prkos::WorldPoint a, prkos::WorldPoint b,
                                 const SnapGrid& grid, double reach);
/// @return `point` at its distance from `from` along the nearest whole multiple of 15° (Shift), the
/// distance a whole number of steps of the axis the direction follows more closely, where it has one.
prkos::WorldPoint constrainDirection(prkos::WorldPoint from, prkos::WorldPoint point, const SnapGrid& grid);

/// @return The unit vector square to the segment from `a` to `b` on its upper side: where the space of a
/// tunnel drawn along its floor lies.
prkos::WorldPoint freeSide(prkos::WorldPoint a, prkos::WorldPoint b);
/// @return Whether the tunnel's space at point `k` lies on one side of its line (its floor), rather than
/// on both (its centre line, or a shaft's axis): as the generator casts the segment from `k` (the last
/// point: the one to it).
bool alongFloor(const prkos::buildings::Tunnel& tunnel, size_t k);
/// @return Where the handle of the clear width at point `k` is drawn: across the line from the point by
/// the width, on its free side (alongFloor), or by half of it.
prkos::WorldPoint widthHandle(const prkos::buildings::Tunnel& tunnel, size_t k);
/// @return The clear width at point `k` that puts its handle as near `point` as it goes, within the
/// range Foundry offers; with `stepM` above 0 a whole number of its steps. A floor stays where it is.
double widthFromHandle(const prkos::buildings::Tunnel& tunnel, size_t k, prkos::WorldPoint point,
                       double stepM);

/// @brief A part of a tunnel under the pointer.
struct TunnelPart {
    enum Kind {
        Point,   ///< Its point `index`.
        Width,   ///< The width handle of point `index`.
        Segment, ///< Its line from point `index` to the next, or the space along it.
    } kind{};
    size_t index{};
    prkos::WorldPoint at{}; ///< The nearest point of its line.
};
/// @return The part within `reach` of `point`: a point, then (with `handles`) a width handle, then a
/// segment of its line; else the segment whose clear space holds `point`.
std::optional<TunnelPart> tunnelPartAt(const prkos::buildings::Tunnel& tunnel, prkos::WorldPoint point,
                                       double reach, bool handles);
/// @return The tunnel with a point at `at` inserted after point `segment`; its width is the width there
/// where the two points around it set their own, none otherwise.
prkos::buildings::Tunnel withPoint(const prkos::buildings::Tunnel& tunnel, size_t segment,
                                   prkos::WorldPoint at);
/// @return The box round the clear space of the tunnel's longest segment, its points' widths included.
prkos::Bounds spaceOf(const prkos::buildings::Tunnel& tunnel);
/// @brief A tunnel moved as a whole from `was` takes its windows with it; one that only bends or changes its
/// widths leaves them where they are, and so do windows that differ from those of `was` already.
void carryWindows(const prkos::buildings::Tunnel& was, prkos::buildings::Tunnel& tunnel);
/// @return How steep the segment from `a` to `b` is, degrees from the horizontal, up positive: what the
/// canvas shows while it is drawn.
double slopeDeg(prkos::WorldPoint a, prkos::WorldPoint b);
} // namespace foundry
