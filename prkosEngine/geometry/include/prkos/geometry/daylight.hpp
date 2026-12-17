/// @file
/// @brief How much of the sky and of the sun reaches the inside of rooms, tunnels and other enclosed
/// spaces, worked out in the plane of the level.
/// @details A level is drawn as a cut through it: the front of a room is not there, so that its inside
/// shows, and the rock in front of a cave is cut away. The light inside must come in as if they were
/// there: in the plane only through the gaps in what encloses it (a doorway, the open end of a tunnel,
/// glass), and through the windows of its rear wall. daylight() casts rays from a lattice over every
/// enclosure towards the sky and towards the sun: a ray stopped by something opaque brings nothing, a ray
/// that leaves every enclosure brings the light outside where it left them (DaylightScene::outside, less
/// than all of it in a dark cave). The rear windows let in the light outside them. Outside the enclosures
/// the lattice holds the outside light itself.
///
/// A renderer multiplies the ambient light by `sky` and the sun's by `sun`; lamps are not changed. So a
/// room with neither a window nor a gap is lit by its lamps only, a room with a doorway gets light near
/// it, and a room whose windows see the sky is lit as if it stood in the open. Whatever generates the
/// rooms describes them the same way: what stops light, the bounds of each room with its shell, and how
/// much its rear windows let in.
///
/// @code
///   prkos::geometry::DaylightScene scene;
///   // a closed box: walls, floor and roof 0.3 m thick around a 5.4 x 3.4 m inside
///   scene.opaque.push_back(prkos::solidRegion({{0, 0}, {6, 0}, {6, 4}, {0, 4}},
///                                            {{{.3, .3}, {5.7, .3}, {5.7, 3.7}, {.3, 3.7}}}));
///   scene.enclosures.push_back({{0, 6, 0, 4}});
///   scene.sun = {-.4, -1}; // towards the sun: up and to the left (+y is down)
///   const prkos::geometry::Daylight light = prkos::geometry::daylight(scene);
///   light.at({3, 2});      // {DAYLIGHT.keep, 0}: the light thrown about inside, no sun
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <cstdint>
#include <functional>
#include <vector>

namespace prkos::geometry {
/// @brief How much of the light outside reaches a point: 0 none, 1 all of it.
struct DaylightSample {
    double sky = 1; ///< Of the ambient light, the sky's.
    double sun = 1; ///< Of the sun's light.
    bool operator==(const DaylightSample&) const = default;
};
/// @brief A space lit only through its openings: a room, a tunnel, a cellar.
struct Enclosure {
    /// All of it, what encloses it included: a ray that leaves these bounds has left the space.
    Bounds bounds{};
    /// How much of the light outside its rear wall comes in through its windows, 0 to 1: 0 without windows
    /// or where they look into rock, 1 where they see the open sky.
    double rear = 0;
    bool operator==(const Enclosure&) const = default;
};
/// @brief What daylight() works the light out from. Metres, +y down.
struct DaylightScene {
    /// What light does not pass in the plane: rock, walls, floors and roofs. Glass is not opaque.
    std::vector<SolidRegion> opaque;
    std::vector<Enclosure> enclosures;
    /// The light outside the enclosures where it is less than all of it (in a dark cave); empty: all of it
    /// everywhere. It is looked up where a ray leaves the enclosures and at every node in `outsideArea`.
    std::function<DaylightSample(WorldPoint)> outside;
    /// Where `outside` may be less than all of it: the lattice covers these too.
    std::vector<Bounds> outsideArea;
    /// Towards the sun in the plane (+y down); its length does not matter.
    WorldPoint sun{0, -1};
};
/// @brief How the light is worked out. The rays, `keep` and `open` are those of the terrain's caves
/// (terrain::scene::CAVE_LIGHT), so a room and a cave next to it are lit alike.
struct DaylightRules {
    double cell = .25; ///< Metres between the nodes of the lattice, less than the thinnest wall.
    int skyRays = 24;  ///< Rays over the upper half, from the left to the right, weighted to the zenith.
    int sunRays = 5;   ///< Rays towards the sun, a fan `spread` degrees to either side, as wide as its disc.
    double spread = 6;
    double keep = .4; ///< The share of the ambient light left where no ray finds the sky: light thrown about.
    double open = .5; ///< The share of the sky a point must see to take all of it: an open side is lit.
    int smooth = 2;   ///< Passes of a 3 x 3 mean over the inside, to soften the rays' steps.
    double margin = 1; ///< Metres of lattice around every enclosure and outside area.
};
inline constexpr DaylightRules DAYLIGHT{};
/// @brief The light worked out on a lattice of nodes. Immutable once made; share it.
struct Daylight {
    WorldPoint corner{};   ///< Where the first node lies, metres.
    double cell{};         ///< Metres between nodes.
    int width{}, height{}; ///< Nodes across and down; none: all of the light everywhere.
    /// Per node, row by row from the top: its sky and its sun, 0 to 255 (all of it).
    std::vector<std::uint8_t> light;
    /// @return The light at a point, bilinear between the nodes; all of it outside the lattice.
    DaylightSample at(WorldPoint point) const;
    bool operator==(const Daylight&) const = default;
};
/// @brief Work out the light of `scene`. Deterministic.
Daylight daylight(const DaylightScene& scene, const DaylightRules& rules = DAYLIGHT);
} // namespace prkos::geometry
