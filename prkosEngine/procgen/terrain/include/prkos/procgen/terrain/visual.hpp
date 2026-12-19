/// @file
/// @brief The second visual procedure of the rock, OchreV1: its parameters, the noise it is made of and
/// the frame that ties its noise to the level's world.
/// @details A terrain is built with one of two visual procedures. `Legacy` (visualVersion 1) is the look
/// the generator had before; every level saved without a version has it, and it is left exactly as it
/// was. `OchreV1` (visualVersion 2) is chosen for new levels: openings of the body that follow the
/// rock's compactness, see-through openings and blind cavities of three depths, plates that overlap and
/// peel, and pigment from numbers (masks) mapped through a palette (palette.hpp). It is on only when the
/// terrain also uses the Voronoi ribs with rib gaps (`layout::Params::ribStyle` 2, `ribGaps` 1): see
/// visualV2Active in build.hpp.
///
/// Everything OchreV1 decides from a position takes that position in the level's world, in metres, never
/// in the coordinates of a piece, of the camera or of a bounding box. A terrain is built in pieces, each in
/// a world of its own whose origin lies somewhere in the level; WorldFrame is the one place that turns a
/// local point into level metres, with the same arithmetic the merge of the pieces uses, so the same rock
/// gets the same number on both sides of a seam.
///
/// The noise is a counter-based hash, not a stream: a value depends on where and what it is asked for and
/// on nothing drawn before, so adding a feature or changing the order of work moves nothing else. The
/// channel `k` names what the value is for; the channels in use are listed in visualChannels below.
///
/// @code
///   using namespace prkos::terrain;
///   const std::uint32_t seed = visual::noiseSeed(levelSeed);            // once per terrain
///   const visual::WorldFrame frame{pieceLeftM, pieceTopM};              // where the piece's origin lies
///   const double xm = frame.xM(xUnits), ym = frame.yM(yUnits);          // a local point, level metres
///   const double zone = visual::N(seed, xm / 18, ym / 18, 11);          // smooth noise in 0..1
///   const double u = visual::random01(seed, cellI, cellJ, 22);          // a cell's own number in 0..1
/// @endcode
#pragma once
#include <cmath>
#include <cstdint>

namespace prkos::terrain {
/// @brief Which visual procedure built a terrain.
inline constexpr std::uint32_t legacyVisualVersion = 1; ///< The look before OchreV1.
inline constexpr std::uint32_t ochreVisualVersion = 2;  ///< OchreV1.

/// @brief The parameters of the OchreV1 look, as a designer sets them (the ranges are those of the
/// Inspector, see TerrainLook in prkos/level/levelTerrain.hpp).
/// @details The defaults are the initial values of the specification; they are meant to be tuned by
/// looking at the result. `holeDensity` and `throughRatio` belong to the BODY's decorative openings and are
/// not the layout parameters of the same names, which keep serving the tafoni and the back walls.
/// Numbers are `double`, as everywhere in the generator.
struct VisualParamsV2 {
    std::uint32_t visualVersion = ochreVisualVersion;
    std::uint32_t paletteId = 0; ///< Index in PALETTES (palette.hpp), 0..3. Colours only.
    double compactness = 0.65;   ///< Mean compactness of the rock, 0..1: 1 is solid, 0 is eaten away.
    double variation = 0.70;     ///< How far the compactness varies from zone to zone, 0..1.
    double zoneM = 18;           ///< Size of a compactness zone, metres, 8..30.
    double holeDensity = 0.45;   ///< Density of the body's decorative openings, 0..1.5 (0 = none).
    double throughRatio = 0.20;  ///< Share of the openings that are see-through, 0..1.
    double angleDeg = 15;        ///< Largest slow change of the openings' direction, degrees, 0..25.
    double warpM = 0.35;         ///< Warp of the sampling point of the openings' outline, metres, 0..0.75.
    double macro = 0.55;         ///< Large patches of the body's tone, 0..1. Colours only.
    double layer = 0.30;         ///< Tone of the layers, 0..1. Colours only.
    double roughness = 0.80;     ///< Roughness of the rock's surface, 0..1. Colours only.
    double highlights = 0.35;    ///< Strength of the glint on edges, 0..1. Colours only.
    double peel = 0.20;          ///< How often the outer layer of the rock has broken away (0 = never), 0..1.
    double micro = 0.40;         ///< Fine detail of the pigment, 0..1. Colours only.

    bool operator==(const VisualParamsV2&) const = default;

    /// @return A copy that keeps what changes what is BUILT (version, compactness, variation, zone size,
    /// the body's openings and their direction and warp) and has the members that only colour the rock at
    /// their defaults. A terrain generated from it is the same for every colouring, so changing the
    /// palette or the paint never regenerates it.
    constexpr VisualParamsV2 forBuild() const {
        VisualParamsV2 kept;
        kept.visualVersion = visualVersion;
        kept.compactness = compactness;
        kept.variation = variation;
        kept.zoneM = zoneM;
        kept.holeDensity = holeDensity;
        kept.throughRatio = throughRatio;
        kept.angleDeg = angleDeg;
        kept.warpM = warpM;
        return kept;
    }
};

/// @return The parameters of the Legacy look: visualVersion 1, everything else at its default.
constexpr VisualParamsV2 legacyVisual() {
    VisualParamsV2 legacy;
    legacy.visualVersion = legacyVisualVersion;
    return legacy;
}

namespace visual {
/// Generator world units in one metre (24 units, y downwards: the level's metres and the generator's
/// units differ by this factor and by the origin of the piece, nothing else).
inline constexpr double unitsPerMetre = 24;

/// @brief Where a piece's world lies in the level, and the way from its units to level metres.
/// @details A piece's local origin (0, 0) is the top left corner of its box, whose level position in
/// metres is `originM`; y grows downwards on both sides, so nothing is mirrored. The merge of the pieces
/// moves a point by `(box - extent) * 24` units and the level reads it back as `extent + units / 24`, which
/// is `box + local / 24`, the arithmetic of xM and yM. Boxes lie on whole metres (terrainBlockM), so a
/// point on a whole metre comes out the same number on both ways, and any other differs by the rounding of
/// a double, below 1e-12 m: no noise value moves visibly, and a decision compares a lattice index or a draw,
/// which a point that close to a lattice line would have to straddle.
struct WorldFrame {
    double originXM{}, originYM{};
    /// @return The level x in metres of a local x in units.
    double xM(double xUnits) const {
        return originXM + xUnits / unitsPerMetre;
    }
    /// @return The level y in metres of a local y in units.
    double yM(double yUnits) const {
        return originYM + yUnits / unitsPerMetre;
    }
    /// @return The local x in units of a level x in metres.
    double xUnits(double xMetres) const {
        return (xMetres - originXM) * unitsPerMetre;
    }
    /// @return The local y in units of a level y in metres.
    double yUnits(double yMetres) const {
        return (yMetres - originYM) * unitsPerMetre;
    }
};

/// @brief Scramble 32 bits (a finalizer of the "lowbias32" family): every input bit changes about half of
/// the output bits. mix32(0) is 0, which is why callers mix a constant in first.
constexpr std::uint32_t mix32(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

/// @return The seed of all OchreV1 noise of a level: `mix32(worldSeed ^ 2)`. `worldSeed` is the level's
/// terrain seed, the same in every piece.
constexpr std::uint32_t noiseSeed(std::uint32_t worldSeed) {
    return mix32(worldSeed ^ 2u);
}

/// @brief The integer lattice index of a coordinate: `floor` first, then the conversion to int32. A
/// coordinate beyond +-2e9 (never met in a level) is treated as 0 instead of overflowing.
inline std::int32_t latticeIndex(double v) {
    const double f = std::floor(v);
    return (f > -2.0e9 && f < 2.0e9) ? static_cast<std::int32_t>(f) : 0;
}

/// @brief The value of channel `k` at the integer lattice point (x, y): uniform in [0, 1), 24 bits.
/// @details A negative index becomes its two's complement modulo 2^32, so the lattice has no seam at 0.
inline double U(std::uint32_t seed, std::int32_t x, std::int32_t y, std::uint32_t k) {
    std::uint32_t h = mix32(seed ^ 0x9e3779b9u);
    h = mix32(h ^ static_cast<std::uint32_t>(x));
    h = mix32(h ^ static_cast<std::uint32_t>(y));
    return static_cast<double>(mix32(h ^ k) >> 8) * (1.0 / 16777216.0);
}

/// @brief The number of a Voronoi candidate cell for channel `k`: `U` at the cell's global lattice
/// indices. The same cell gives the same number in every piece, at every resolution.
inline double random01(std::uint32_t seed, std::int32_t cellI, std::int32_t cellJ, std::uint32_t k) {
    return U(seed, cellI, cellJ, k);
}

/// @brief Smooth value noise of channel `k` at (x, y), in [0, 1): `U` at the four corners of the lattice
/// cell around the point, blended with the weights `t * t * (3 - 2 t)` of the fractions of x and y.
/// @details Pass the position already divided by the feature size: `N(seed, xm / 18, ym / 18, 11)` has
/// features about 18 m wide. Coordinates are doubles; they are floored before they become indices.
inline double N(std::uint32_t seed, double x, double y, std::uint32_t k) {
    const double fx = std::floor(x), fy = std::floor(y);
    const std::int32_t ix = latticeIndex(fx), iy = latticeIndex(fy);
    // (the neighbour index wraps through unsigned arithmetic instead of overflowing)
    const std::int32_t jx = static_cast<std::int32_t>(static_cast<std::uint32_t>(ix) + 1u);
    const std::int32_t jy = static_cast<std::int32_t>(static_cast<std::uint32_t>(iy) + 1u);
    const double tx = x - fx, ty = y - fy;
    const double wx = tx * tx * (3 - 2 * tx), wy = ty * ty * (3 - 2 * ty);
    const double a = U(seed, ix, iy, k), b = U(seed, jx, iy, k);
    const double c = U(seed, ix, jy, k), d = U(seed, jx, jy, k);
    const double top = a + (b - a) * wx, bottom = c + (d - c) * wx;
    return top + (bottom - top) * wy;
}

/// @brief The seed of the details of one plate: the level's noise seed mixed with both halves of its
/// curve's persistent identity, the index of the source segment and the index of the plate.
/// @details Not the number of the surviving curve and not the order the threads got to it: an edit
/// elsewhere in the level leaves this plate's details where they were.
constexpr std::uint32_t detailSeed(std::uint32_t seed, std::uint64_t surfaceId, std::uint32_t segment,
                                   std::uint32_t plate) {
    std::uint32_t h = mix32(seed ^ 0x7f4a7c15u);
    h = mix32(h ^ static_cast<std::uint32_t>(surfaceId));
    h = mix32(h ^ static_cast<std::uint32_t>(surfaceId >> 32));
    h = mix32(h ^ segment);
    return mix32(h ^ plate);
}

/// @brief The channels of the noise, one for everything that has its own random value, so that a
/// decision added to one procedure cannot move another.
/// @details Noise channels (smooth, `N`): 11, 12 compactness zones; 13 hardness of a bed; 31, 32 the warp of
/// the sampling point; 33, 34 the direction; 35 the elongation; 40..50 the pigment of the painter
/// (prkos/procgen/terrainPaint/ochre.hpp): 40 wet, 41 the fine grain, 42 the large patches of tone, 43 the
/// tone of the layers, 44 old paint, 45 oxidation, 47 the grain of the walk plates, 48
/// the wandering of the secondary layer boundaries, 49 the interruptions of their grooves, 50 the wear of the
/// visual erosion of the body's front face (ErosionTable); 65 the wandering of the layer boundaries. Cell
/// channels (`random01`, `U` at a cell's or a layer's index): 21 whether a candidate is kept; 22, 23, 24 an
/// opening's see-through draw, the draw of its class and its depth within the class, each +64 for every
/// further ring of the same cell; 61, 62, 63 the thickness, the hardness and the change of hardness at the
/// top of a layer. Plate channels (`U` with detailSeed, at a place along the plate's slab): 70 the width of a
/// crack between two cap plates (plates::OchreCapTable). The peeled rock has seeds of its own and the
/// channels 121 to 159 (PeelChannels).
struct VisualChannels {
    static constexpr std::uint32_t zoneLarge = 11, zoneSmall = 12, hardness = 13;
    static constexpr std::uint32_t warpX = 31, warpY = 32, directionLarge = 33, directionSmall = 34,
                                   elongation = 35;
    static constexpr std::uint32_t keepCell = 21, throughDraw = 22, classDraw = 23, depthDraw = 24;
    static constexpr std::uint32_t wet = 40, fine = 41, macroTone = 42, layerTone = 43, oldPaint = 44,
                                   oxide = 45, plateGrain = 47, secondaryWander = 48, crack = 49,
                                   erosion = 50;
    static constexpr std::uint32_t layerThickness = 61, layerHardness = 62, layerBand = 63, layerWander = 65;
    static constexpr std::uint32_t capGap = 70;
    /// The channel of a cell's i-th ring (rings sorted by centroid, x then y).
    static constexpr std::uint32_t ring(std::uint32_t channel, std::uint32_t i) {
        return channel + 64u * i;
    }
};
inline constexpr VisualChannels visualChannels{};

/// @brief The channels of the peeled rock (prkos/procgen/terrainPaint/peel.hpp), with the seeds of a surface,
/// a class of size and a candidate.
/// @details Noise: 121 where patches gather, 128 to 130 the outline of a shape, 154 the relief of the floor,
/// 155 to 157 its minerals, its grain and where its broken edge is light. The rest are draws: 122 to 127 a
/// candidate, 131 to 135 the breaks at its rim, 136 to 141 an island, 142 to 149 crumbs, 150 to 153 the
/// profile, 158 and 159 where and in which direction the kinds of edge begin.
struct PeelChannels {
    static constexpr std::uint32_t cluster = 121, keep = 122, x = 123, y = 124, length = 125, aspect = 126,
                                   turn = 127;
    static constexpr std::uint32_t bend = 128, edgeLarge = 129, edgeSmall = 130;
    static constexpr std::uint32_t breakCount = 131, breakPlace = 132, breakLength = 133, breakWidth = 134,
                                   breakTurn = 135;
    static constexpr std::uint32_t island = 136, islandX = 137, islandY = 138, islandLength = 139,
                                   islandWidth = 140, islandTurn = 141;
    static constexpr std::uint32_t crumbs = 142, crumbCount = 143, crumbPlace = 144, crumbOff = 145,
                                   crumbLength = 146, crumbAspect = 147, crumbTurn = 148, crumbDepth = 149;
    static constexpr std::uint32_t depth = 150, sharpWidth = 151, softWidth = 152, lipHeight = 153;
    static constexpr std::uint32_t floor = 154, mineral = 155, floorGrain = 156, fracture = 157;
    static constexpr std::uint32_t phase = 158, direction = 159;
};
} // namespace visual
} // namespace prkos::terrain
