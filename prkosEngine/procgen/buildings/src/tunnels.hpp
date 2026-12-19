/// @file
/// @brief Internal to the buildings module: the exact space and structure of tunnels, and their casting.
/// @details A tunnel's space is the union of one band per segment of its line, Tunnel::widthAt wide
/// square to the segment (above the line where it is the floor, round it where it is the centre, round
/// the axis of a shaft), and of a joint at every bend that closes the outside of the bend with a mitre.
/// Its outer face lies its wall's thickness outside that space; an open end is cut off square. Every
/// edge of these exact shapes is labelled with its tunnel, segment and rim, so that casting knows which
/// corner is a bend (Tunnel::cornerRadiusM), which a junction (Tunnel::junctionRadiusM) and which a
/// floor that must stay as drawn.
#pragma once
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <functional>

namespace prkos::buildings::detail {
using geometry::LabelledRing;
using Region = std::vector<LabelledRing>;

/// Ground at most this far beyond a wall or a tunnel's end leads to it.
inline constexpr double groundReachM = 1.5;
/// Ground within this of a tunnel's floor, above or below, is level with it.
inline constexpr double levelM = .3;
/// Ground within this of a room's floor, above or below, is a step from it: an entrance leads there. Rock is
/// uneven and rooms snap to a grid of half a metre, so ground a room was put on lies this far off. Half a
/// metre, and a centimetre for the millimetres by which generated ground misses its height.
inline constexpr double stepM = .51;
/// A group of rooms with no level entrance gets one where ground lies at most this far below a floor.
inline constexpr double stepDownM = 1.2;
/// @return How near a floor at `floor` the ground between `x0` and `x1` comes: 0 when it meets it, else
/// how far above or below it lies; infinity when none lies within `overM` over or stepDownM under it.
double groundGap(std::span<const Ring> walks, double x0, double x1, double floor, double overM);

/// @brief Which part of a tunnel an edge of its exact shapes comes from.
enum class Rim : std::uint32_t {
    Low,    ///< The side of a segment's band on the left of the line as drawn.
    High,   ///< The side on its right.
    Start,  ///< The square end at the tunnel's first point.
    End,    ///< The square end at its last point.
    Joint,  ///< The joint at a bend; its segment is the point's index.
    Mouth,  ///< Where an open end is cut off, or the band drawn on past it.
    Offset, ///< Inside the structure.
};
/// Set on the edges of a tunnel's outer face.
inline constexpr std::uint32_t outerBit = 1u << 31;
/// Set on the edges of a tunnel's space that are floors: the space above them, no steeper than a shaft.
inline constexpr std::uint32_t floorFlag = 1u << 30;
inline std::uint32_t tunnelLabel(size_t tunnel, size_t segment, Rim rim) {
    return std::uint32_t(std::min<size_t>(tunnel, 0x3fff)) << 16 |
           std::uint32_t(std::min<size_t>(segment, 0xfff)) << 4 | std::uint32_t(rim);
}
inline size_t tunnelOf(std::uint32_t label) {
    return (label >> 16) & 0x3fff;
}
inline size_t segmentOf(std::uint32_t label) {
    return (label >> 4) & 0xfff;
}
inline Rim rimOf(std::uint32_t label) {
    return Rim(label & 0xf);
}

/// The labels of a building's cast section: what each edge faces, and which tunnel it belongs to.
inline constexpr std::uint32_t innerBit = 1, floorBit = 2, mouthBit = 4;
/// @param tunnel 0 for a room's edge, else the tunnel's index + 1.
inline std::uint32_t sectionLabel(bool inner, bool floor, size_t tunnel) {
    return std::uint32_t(tunnel) << 16 | (floor ? floorBit : 0u) | (inner ? innerBit : 0u);
}
/// @return The tunnel of a section label, index + 1; 0 for a room's edge.
inline size_t sectionTunnel(std::uint32_t label) {
    return label >> 16;
}

/// @brief A corner of a tunnel's space, and the corner of its outer face a wall's thickness outside it.
struct OffsetCorner {
    WorldPoint at;   ///< The corner of the outer face.
    double radius{}; ///< Of the corner of the space, as cast.
    double turn{};   ///< Of the space's ring there, radians: positive where the space is convex.
    double wall{};
};
/// @brief One tunnel, exact.
struct TunnelShape {
    Region space;  ///< Its free space; edges labelled tunnelLabel(), floors with floorFlag.
    Region beyond; ///< Its band drawn on past its open ends: cast with the space, so the mouth stays open.
    Region outer;  ///< Its space with its structure round it, cut off square at its open ends.
    std::vector<OffsetCorner> offsets;
    Bounds box{}; ///< Of `outer`.
};
/// @param cells The rooms of the level with their structure: an end inside one is drawn on through its
/// wall, joined to the room, never open.
/// @param walks Where characters walk outside: an end where they meet its floor is open.
/// @param rock The terrain's rock (Surroundings::rock), or none. With it an end is also open where the
/// tunnel leaves the rock into free space (a cave, the open air: rock lies against its structure near the
/// end, and the space past the end is mostly free), and blind where the space past it is mostly rock,
/// whatever ground meets it there.
TunnelShape tunnelShape(std::span<const Tunnel> tunnels, size_t index, const Style& style,
                        std::span<const Bounds> cells, std::span<const Ring> walks,
                        const std::function<bool(WorldPoint)>& rock = {});

/// @brief Tunnels whose spaces join (Tunnel::autoConnect), exact and cast.
struct TunnelGroup {
    std::vector<size_t> members; ///< Tunnel indices, ascending.
    Region space, outer;         ///< Exact: the members' spaces and outer faces joined.
    Region face;                 ///< Cast: the outer face.
    Region structure;            ///< Cast: the outer face less the space, labelled sectionLabel().
    Region inside;               ///< Cast: the space inside the outer face, labelled sectionLabel().
    double depthM{};             ///< The deepest of its members.
};
/// @brief Join the members' shapes and cast them: bends round by Tunnel::cornerRadiusM inside and
/// thickening outside (Style::cornerThickening), junctions round by Tunnel::junctionRadiusM, the edges of
/// an open end by Style::openingRadiusM, floors exactly as drawn with a cove (Style::coveM) at a wall.
void castGroup(TunnelGroup& group, std::span<const Tunnel> tunnels, std::span<const TunnelShape> shapes,
               const Style& style);
/// @brief The floors of a tunnel space: runs of floor edges, left to right, cut where they cross the
/// edges of `cutters` and kept where `keep` accepts the middle of a piece.
std::vector<Path> tunnelFloors(const Region& space, std::span<const Tunnel> tunnels, const Region& cutters,
                               const std::function<bool(WorldPoint)>& keep);
/// @brief Round every crossing point of the rings (LabelledRing::crossings) by a curve tangent to both
/// sides, running `reach(in, out, turn)` metres along them (less where another crossing is nearer, or a
/// floor other than one the crossing lies on). `patches`, when given, receives what is cut off at the
/// convex corners.
void fillet(Region& rings, const std::function<double(std::uint32_t, std::uint32_t, double)>& reach,
            Region* patches = nullptr);
/// @return The reach of a junction's fillet in a cast section (labels from sectionLabel()): none at a
/// floor, Style::openingRadiusM at an open end, else the junction radius of the tunnels there.
double junctionReach(std::span<const Tunnel> tunnels, const Style& style, std::uint32_t in, std::uint32_t out,
                     double turn);
/// @return Whether the two regions share any area.
bool overlaps(const Region& a, const Region& b);
/// @return The box as a ring, solid on the right.
LabelledRing boxRing(const Bounds& box, std::uint32_t label);
/// @return The box of the rings; inverted (left > right) for none.
Bounds boundsOf(const Region& rings);
/// @return The rings without their labels.
std::vector<Ring> plain(const Region& rings);
/// @return The rings, each edge labelled `label`.
Region labelledAll(std::span<const Ring> rings, std::uint32_t label);
} // namespace prkos::buildings::detail
