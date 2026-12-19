/// @file
/// @brief The numbers of the traces buildings leave on the rock: which kind of joint leaves how much, and
/// the noise that breaks the traces up along it.
/// @details Pure functions of a point of the level (metres: x right, y down, z into the depth), of the rock
/// there and of the distance d to the joint along the surface. Nothing here knows a triangle, a block or the
/// order things were built in, so the same joint gets the same traces however it was reached.
///
/// With N3 the value noise of visual.hpp in three dimensions, N2 in two, both with the seed
/// `mix32(noiseSeed ^ 0xC06A21)`, SS = smoothstep and band(d, w) = 1 - SS(0, w, d):
/// @verbatim
///   gate  = SS(0.31, 0.57, 0.68 N3(p / 1.35, 101) + 0.32 N3(p / 0.36, 102))    gaps along the joint
///   grain = N2(q / (0.43, 0.095), 103)                                         q = (s, t), the bedding
///   weak  = clamp01(0.52 (1 - H) + 0.28 (1 - SS(0.012, 0.095, B)) + 0.20 grain)
///   wi, ws, we, wm = 0.15..0.60, 0.20..0.80, 0.10..0.50, 0.05..0.25 m by N3(p / 0.61, 104..107)
///   I = kI gate band(d, wi) (0.35 + 0.65 weak) SS(0.22, 0.62, grain)
///   E = kE gate band(d, we) weak SS(0.20, 0.66, N3(p / 0.31, 108))
///   M = kM gate band(d, wm) (0.30 + 0.70 wet) SS(0.32, 0.69, N3(p / 0.17, 109))
///   S = kS gate band(d, ws) up feed (0.30 + 0.70 pocket) SS(0.22, 0.58, N3(p / 0.24, 110))
/// @endverbatim
/// I and E are 0 on anything but rock; at an anchor every channel is multiplied by band(d, 0.18).
///
/// @code
///   const Traces traces(scene.noiseSeed);
///   const Geology rock = geologyAt(scene, x, y, edgeM);              // the rock's own hardness, beds, wet
///   const Amounts a = traces.at({x, y, z}, rock, d, Joint::Side);    // I, E and M, 0..1
///   const double s = traces.sediment({x, y, z}, d, Joint::Roof, {.up = 1, .feed = 1, .pocket = .5});
/// @endcode
#pragma once
#include "prkos/procgen/terrain/scene.hpp"

#include <array>
#include <cstdint>

namespace prkos::terrainContact {
/// No trace reaches further from a joint than this, metres.
inline constexpr double reachM = .80;

/// @brief What meets the rock where. In the order that decides where two lie equally near: the first wins.
enum class Joint : std::uint8_t {
    Anchor,     ///< A support's rib in the rock.
    Portal,     ///< The outer rim of an open entrance or of the mouth of a tunnel.
    Foundation, ///< The underside of a building.
    Roof,       ///< The top of a buried roof.
    Platform,   ///< The slab of a platform.
    Side,       ///< A side, upright or leaning.
    Threshold   ///< The inner rim of an open opening, on the building's inside.
};
inline constexpr std::size_t jointKinds = 7;
/// @brief How much a kind of joint leaves of each channel, and how far the rock's edge may break back.
struct Weights {
    double excavation, sediment, erosion, minerals, edgeM;
};
/// @return The weights of a kind; the closed inside of a building has none.
constexpr Weights weightsOf(Joint joint) {
    constexpr std::array<Weights, jointKinds> table{{{.45, 0, .15, 1.00, 0},
                                                     {1.20, .60, 1.10, .70, .20},
                                                     {.60, 1.00, .40, .85, .05},
                                                     {.65, 1.00, .65, .75, .10},
                                                     {.25, .45, .25, .45, 0},
                                                     {1.00, .35, 1.00, .85, .15},
                                                     {0, .15, 0, .25, 0}}};
    return table[static_cast<std::size_t>(joint)];
}

/// @brief A point of the level, metres: x right, y down, z into the depth from the buildings' front.
struct Point3 {
    double x{}, y{}, z{};
};
/// @brief The rock at a point, from the fields of the OchreV1 look.
struct Geology {
    double hardness{.5}; ///< H.
    double boundaryM{1}; ///< B, the distance to the nearest boundary between layers.
    double wet{.5};      ///< Where water lingers.
    double s{}, t{};     ///< q: metres along and across the layers.
};
/// @return The rock's fields at a level point of the scene's own picture plane (a prism's outline, before its
/// depth moves it in the projection).
/// @param edgeM The distance to the edge of its face, metres.
Geology geologyAt(const terrain::scene::Scene& scene, double x, double y, double edgeM);

/// @brief The channels that need no support: 0..1.
struct Amounts {
    double excavation{}, erosion{}, minerals{};
};
/// @brief What a surface offers to sediment: how far it looks up, what reaches it, how far it is sheltered.
struct Receiver {
    double up{}, feed{}, pocket{};
};
/// @return How much of a surface with this outward normal's y carries sediment: 0 at 63 degrees and steeper.
double upOf(double normalY);
/// @return 1 - SS(0, w, d).
double band(double d, double w);
/// The sediment a heap begins at, and the height of the highest one, metres.
inline constexpr double heapFrom = .42, highestHeapM = .09;
/// @return The height of a heap `rimM` from its rim, metres.
double heapHeight(double sediment, double pocket, double rimM);
/// @return How far the edge of rock `thicknessM` thick may break back at a joint, metres.
double retreatLimit(Joint joint, double thicknessM);

/// @brief The noise of one level's traces.
class Traces {
public:
    /// @param noiseSeed scene::Scene::noiseSeed.
    explicit Traces(std::uint32_t noiseSeed);
    double noise(Point3 p, double size, std::uint32_t channel) const;         ///< N3(p / size), 0..1.
    double cell(std::int32_t x, std::int32_t y, std::uint32_t channel) const; ///< U at a lattice point.
    double gate(Point3 p) const;
    double grain(const Geology& rock) const;
    /// @return How easily the rock breaks, 0..1.
    double weak(const Geology& rock, double grain) const;
    /// @return I, E and M at the distance d from a joint; I and E only on the rock.
    Amounts at(Point3 p, const Geology& rock, double d, Joint joint, bool onRock = true) const;
    /// @return S there. A foundation's wedge (1 - SS(0, 0.35, d)) is in it.
    double sediment(Point3 p, double d, Joint joint, const Receiver& receiver) const;
    /// @return How far the edge breaks back there, 0..`limitM`, before it is smoothed along the joint.
    double retreat(Point3 p, const Amounts& amounts, double limitM) const;
    /// @return The height of the fine relief of the traces, metres: the rock's, or a shell's (4 mm at most).
    double relief(Point3 p, const Amounts& amounts, double sediment, double weak, bool onRock) const;

private:
    std::uint32_t seed{};
};
} // namespace prkos::terrainContact
