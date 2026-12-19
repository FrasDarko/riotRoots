/// @file
/// @brief Layer 3a of the terrain generator: plates, the slab parts of the rock.
/// @details Port of `src/plates.js` of the reference (`Rock.plates`). Pure and re-entrant; reads a
/// layout and queries its regions (core.hpp, layout.hpp, trace.hpp).
///
/// A plate is a 2.5D prism: a FRONT polygon in screen space (world units, y down), a front depth z
/// (smaller = closer to the viewer) and a thickness `depth`. Under the oblique projection (a point at
/// depth d is drawn shifted by (px * d, -py * d)) the top edge of the front polygon extrudes upwards
/// into a visible TOP FACE of height depth * py.
///
/// The rock is sedimentary: every plate is a piece of a BED, a continuous strip that is CRACKED into
/// flakes which stay in place (shared crack lines, small offsets in depth, chipped corners). Three
/// functions make the plates of a terrain; the reference stores their results unchanged, one after
/// the other, in `parts.plates` of the terrain description:
///  - build(): the cap on top of every walkable surface (kinds Cap, CapLow, CapRaised; two styles,
///    see BEDS and PLATES) and the talus at the base (kind Talus, see TALUS);
///  - body(): a few large flakes laid over the body below the cap (kind BodyPlate, BODY_PLATES);
///  - ground(): the paving slabs below the ground line along the whole world (kind Ground, GROUND).
///
/// SHEAR: the back outline of a plate is its front polygon shifted in x by k(x) (linear between two
/// points, Plate::shear). A crack runs across the top face diagonally, continuing the lean of the
/// crack on the front; broken ends recede inwards.
///
/// `KIND` of the reference is PlateKind (description.hpp).
///
/// @code
///   using namespace prkos::terrain;
///   const layout::Layout L = layout::generate(curves, params);
///
///   // cap and talus; the lower beds leave the visual openings of the body open
///   std::vector<Plate> all = plates::build(L, {.py = 0.4, .dTop = 16, .zBody = -30.0, .open = isOpening});
///
///   // flakes on the body: its node mask (node (i, j) at x = i * g, y = y0 + j * g), kept off the
///   // body's openings and the plates above
///   plates::BodyOptions bo;
///   bo.mask = bodyMask, bo.nx = nx, bo.ny = ny, bo.g = g, bo.y0 = y0;
///   bo.voids = holeRings, bo.plates = all;
///   const plates::BodyFlakes flakes = plates::body(L, bo);       // OchreV1 (bo.ochre): also flakes.peels
///   all.insert(all.end(), flakes.plates.begin(), flakes.plates.end());
///
///   const std::vector<Plate> strip = plates::ground(L, {.py = 0.4, .zBody = -30});
///   all.insert(all.end(), strip.begin(), strip.end());
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/visualField.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace prkos::terrain::plates {
// ---------------------------------------------------------------- constant tables
/// @brief Lower beds (`Rock.plates.LOWER`).
struct LowerTable {
    double endLean = 0.12; ///< The slanted ends lean at most endLean x the segment length each.
};
inline constexpr LowerTable LOWER{};

/// @brief Talus: the blocks at the base and inside arches as BOULDERS (`Rock.plates.TALUS`).
/// @details Every block is one rounded mass, not a stack of bricks: the top corners rounded, the ends
/// leaning out to a foot, broken by a few wide cracks into large pieces.
struct TalusTable {
    std::array<double, 2> round{0.35, 0.8}; ///< Corner radius = [lo, hi] x the height at that end.
    double roundW = 0.3;                    ///< ... at most roundW x the block's width.
    /// How round a corner is, [lo, hi]: 0 = a chamfer (broken off), 1 = a quadratic curve (worn).
    std::array<double, 2> worn{0.25, 1};
    int seg = 5; ///< Segments per corner.
    /// The foot beyond the block's bottom corner = [lo, hi] x the height of the straight end.
    std::array<double, 2> foot{0.3, 0.6};
    double footFlat = 2.2;                      ///< `hi` of the foot grows up to this on flat slabs.
    std::array<double, 2> cracks{80, 170};      ///< Distance between two cracks, [lo, hi].
    std::array<double, 3> relief{0.15, 3.5, 4}; ///< Edge rounding = [share of the height, min, max].
};
inline constexpr TalusTable TALUS{};

/// @brief The SECOND COURSE under separate cap plates (`Rock.plates.PLATES.course`).
/// @details One continuous bed under a group of touching runs of a surface, recessed behind the caps
/// (a dark seam), thinning out over the openings of the body.
struct CourseTable {
    std::array<double, 2> thick{0.6, 0.85}; ///< Thickness = [lo, hi] x Params::capThick.
    std::array<double, 2> recess{2, 5};     ///< Recess behind the caps' front, [lo, hi].
    double seam = 3;                        ///< Largest gap under a cap.
    double smooth = 24;                     ///< The top follows the caps' bottoms smoothed over +-smooth.
    double gap = 0.05;                      ///< Chance of a gap after a segment.
    double minLen = 140;                    ///< Shortest group of runs that gets a course.
    double margin = 5;                      ///< Room kept above an opening of the body.
    double minT = 8;                        ///< Thinnest course; where less room is left it is cut.
};

/// @brief ONE ROCK: the cap as the lip of the rock mass (`Rock.plates.BEDS`; Params::capPlates = 0).
/// @details The walkable bed is one slab per run of layout slabs; lower beds only as the BASE beds
/// near the ground. With Params::capPlates >= 0.5 the members of PLATES replace their namesakes.
struct BedsTable {
    /// Flakes of the walkable bed about [lo, hi] apart. Empty (`null`): one slab per run, cracked
    /// only where it loses its support.
    std::optional<std::array<double, 2>> cracks;
    double joinStep = 13; ///< A run goes on across a step of at most this between two layout slabs.
    double jitterY = 0.5; ///< +- height offset per flake.
    double jitterZ = 0.6; ///< +- depth offset per flake.
    double spread = 0.4;  ///< Spread of the flakes' normals.
    /// The cap's front lies this far in front of the body's (BuildOptions::zBody). Empty (`null`):
    /// the plates' own frame, the back face at z = 0.
    std::optional<double> lip = 2;
    bool under = false;                           ///< Partial lower beds under an upper level.
    double protrude = 0.3;                        ///< Share of the partial lower beds that stand out.
    double baseProtrude = 0.4;                    ///< Share of the base beds that stand out.
    std::array<double, 2> lift{1, 2.5};           ///< A protruding bed stands out by [lo, hi].
    std::array<double, 2> recess{2, 5};           ///< The others are recessed by [lo, hi].
    std::array<double, 2> lowCracks{90, 200};     ///< Cracks of the lower beds, [lo, hi] apart.
    double lowMinRun = 140;                       ///< A shorter run has no partial lower bed.
    std::array<double, 2> baseCracks{150, 320};   ///< Cracks of the base beds, [lo, hi] apart.
    std::array<double, 3> baseRelief{0.35, 3, 7}; ///< Edge rounding = [share of the thickness, min, max].
    std::array<double, 3> baseBeds{16, 26, 6};    ///< [thickness lo, hi, more per bed downwards].
    std::array<double, 2> baseWave{5, 100};       ///< Bedding lines wave by +-[0] over about [1].
    /// The second course under the caps; empty = the partial beds per run. BEDS has none.
    std::optional<CourseTable> course;
};
inline constexpr BedsTable BEDS{};

/// @brief SEPARATE CAP PLATES (`Rock.plates.PLATES`; Params::capPlates = 1): overrides of BEDS.
/// @details The walkable bed is cracked into flakes and starts a new slab at every step of more than
/// `joinStep`; its front lies in the plates' own frame and upper levels get a second course.
struct PlatesTable {
    std::optional<std::array<double, 2>> cracks{{130, 300}}; ///< See BedsTable::cracks.
    double joinStep = 2;                                     ///< See BedsTable::joinStep.
    std::optional<double> lip;                               ///< See BedsTable::lip (`null` here).
    bool under = true;                                       ///< See BedsTable::under.
    std::optional<CourseTable> course{CourseTable{}};        ///< See BedsTable::course.
};
inline constexpr PlatesTable PLATES{};

/// @brief ENDS and thickness of the beds (`Rock.plates.ENDS`).
/// @details Slabs end in worn noses that thin out. End types: free = surface end / cliff, step =
/// higher than the neighbour, up = lower than the neighbour.
struct EndsTable {
    /// Radius of the rounded end of the walkable bed per end type, [lo, hi].
    struct Round {
        std::array<double, 2> free{6, 12}, step{5, 10}, up{4, 8};
    } round;
    /// [length lo, hi, thickness share at the end lo, hi] per end type: the bed thins out.
    struct Taper {
        std::array<double, 4> free{18, 40, 0.32, 0.47}, step{16, 30, 0.42, 0.55}, up{10, 20, 0.65, 0.8};
    } taper;
    /// Thickness profile of the walkable bed: long waves (control points about [0] apart, +-[1])
    /// times short ones ([2] apart, +-[3]).
    std::array<double, 4> thick{90, 0.25, 22, 0.1};
    std::array<double, 2> lowRound{4, 8}; ///< Radius of the broken ends of the lower and base beds.
};
inline constexpr EndsTable ENDS{};

/// @brief BODY PLATES: large flakes over the body (`Rock.plates.BODY_PLATES`); see body().
struct BodyPlatesTable {
    double share = 0.6;                       ///< Chance of a plate per cell (0 = none).
    std::array<double, 2> len{100, 250};      ///< Cell length along a bed, [lo, hi].
    std::array<double, 2> top{1, 4};          ///< Gap under the top of the set, [lo, hi].
    std::array<double, 2> bottom{0.12, 0.35}; ///< Share of the set height left open at its bottom.
    /// Distance kept from the body's outline, its openings and the other plates, [lo, hi] (noise).
    std::array<double, 2> margin{5, 8};
    double minArea = 1100;                 ///< Smallest piece kept: area.
    double minCore = 7;                    ///< Smallest piece kept: half its largest width beyond the margin.
    std::array<double, 2> lift{11, 19};    ///< Front face in front of the body's front face, [lo, hi].
    std::array<double, 2> depth{8, 12};    ///< Thickness, [lo, hi] (top face = depth x py).
    double overlap = 0.5;                  ///< Share of the cracks where the two plates overlap.
    std::array<double, 2> gap{2, 4};       ///< Gap at the other cracks, [lo, hi].
    std::array<double, 2> over{3, 8};      ///< Overlap, [lo, hi].
    double overStep = 3.5;                 ///< Overlapping plates differ in depth by at least this.
    std::array<double, 2> slant{0.6, 1.2}; ///< Lean of most cracks per unit of height, [lo, hi].
    std::array<double, 2> wave{2, 60};     ///< [+-, step] of the top edge.
    std::array<double, 2> rough{3.5, 22};  ///< [+-, step] of the bottom edge (broken).
    std::array<double, 2> lean{0.04, 0.13};    ///< [top, bottom] +- slope of the edges against the bed.
    std::array<double, 2> corner{3, 7};        ///< Radius of the corners, [lo, hi].
    std::array<double, 3> relief{0.1, 2, 3.5}; ///< Edge rounding = [share of the height, min, max].
    std::array<double, 2> up{-0.1, 0.04};      ///< Upward tilt of the normal, [lo, hi].
    double stack = 0.3;                        ///< Factor of the share under a plate of the bed above.
    double jump = 2.5; ///< Largest change of the bedding depth per unit length that a plate crosses.
};
inline constexpr BodyPlatesTable BODY_PLATES{};

/// @brief GROUND STRIP: one row of long flat paving slabs (`Rock.plates.GROUND`); see ground().
struct GroundTable {
    double top = 22;                         ///< Top face height (depth = top / py).
    double back = 0.35;                      ///< Share of the top face behind the ground line.
    std::array<double, 2> thick{12, 16};     ///< Front face height, [lo, hi].
    std::array<double, 2> len{70, 115};      ///< Slab length, [lo, hi].
    double slant = 0.08;                     ///< +- lean of the joints per unit of height.
    double kink = 1.5;                       ///< +- offset of a joint's middle.
    std::array<double, 2> chamfer{1.5, 3.5}; ///< Chipped top corners, [lo, hi].
    double jitterY = 0.5, jitterZ = 0.8;     ///< +- offset per slab.
    double spread = 0.35;                    ///< Normal spread.
    double up = -0.15;                       ///< Upward tilt of the normal.
    double relief = 3;                       ///< Edge rounding.
    std::array<double, 2> wave{0.08, 60};    ///< [+-, step] of the front height along the strip.
    double rough = 1;                        ///< Jitter of the bottom edge.
    double sort = 0;                         ///< Draw order key (Plate::sortZ): behind the body.
};
inline constexpr GroundTable GROUND{};

/// @brief The cap in the OchreV1 look (visual.hpp): staggered joints, contact joints and clean jump edges.
/// @details Only for a terrain built in that look (BuildOptions::ochre); nothing here changes the collision
/// or the walk lines, and a Legacy terrain does not read it. The walkable plates keep their flow and their
/// test for rock.
///  - STAGGERED JOINTS: a joint of a lower bed (the second course, the base beds, the partial beds) keeps
///    `stagger` x the length of the shorter plate meeting at a joint of the row above from that joint, as
///    courses of masonry do. A crack is moved within its bed, or dropped when it has no room (its two pieces
///    join); a cut of the bed's length is moved too. A cut where the support ends stays. A remainder shorter
///    than `minPiece` joins the piece before it.
///  - CONTACT JOINTS: a crack between two cap plates opens to a width in `gapM`, a thin contact shadow.
///    Behind every crack between two cap plates, and behind the joint of two runs whose plates touch (a
///    step), that rests on rock lies a FILL: a plate of the body's rock (kind BodyPlate, Plate::surf = its
///    surface) `recess` behind the plates and drawn one depth group before them, so a joint never shows the
///    sky and the draw order of the plates stays. Where the cap overhangs open space (a free end, an
///    undercut) nothing is filled: the air stays.
///  - JUMP EDGES: no raised plate lies within `jumpClearM` of the start or the end of a jump (an end of a
///    walkable line), and the plate under that end is cut off where it rises above its take-off plane, the
///    highest point of the walk line on it (beside a notch of the collision): the walk line stays in the
///    middle of its top face.
struct OchreCapTable {
    double stagger = 0.15; ///< Share of the local plate length a lower joint keeps from the joints above.
    double minPiece = 24;  ///< Shortest piece of a lower bed between two of its joints.
    /// Width of a crack between two cap plates, metres, [lo, hi] (a number per crack, noise channel 70).
    /// Tried over 0.03 .. 0.08 at 2.5 pixels per unit: a gap under 0.05 is lost at the scale of the game, up
    /// to 0.08 it still reads as a contact shadow and not as an open slot.
    std::array<double, 2> gapM{0.05, 0.08};
    /// The fill lies this far behind the plates on either side of its joint: the painter's contact line under
    /// a nearer part reaches its full strength 17 behind it.
    double recess = 17;
    double margin = 4;       ///< The fill reaches this far past the crack or the joint on both sides.
    double jumpClearM = 0.5; ///< Metres around the end of a walkable line kept free of raised plates.
};
inline constexpr OchreCapTable OCHRE_CAP{};

/// @brief What the cap of the OchreV1 look needs from the rest of the build.
struct OchreCap {
    std::uint32_t seed{};                      ///< The level's noise seed (visual::noiseSeed).
    std::span<const std::uint64_t> surfaceIds; ///< The persistent identity of every surface, by Surface::si.
    std::span<const Polyline> walk;            ///< The walkable lines: where every jump begins and ends.
    OchreCapTable table = OCHRE_CAP;
};

/// @brief The peeled patches of the OchreV1 look (Parts::peels): sparse, irregular, 0.5 to 4 m, on the body.
/// @details Only for a terrain built in that look (BodyOptions::ochre); nothing here changes the collision,
/// the walk lines or a prism. The candidates lie on a lattice of the level's world, `cellM` apart, and every
/// number of a candidate is a cell channel of visual.hpp (`U` at the cell's global indices): 71 whether it is
/// kept, 72 and 73 its centre within the cell, 74 its size, 75 its axis ratio, 76 the turn of its long axis
/// against the layers, 77 the direction of its sharp edge; its outline wanders by the smooth noise of
/// channel 78. So a patch is the same in every piece, at every resolution and in a preview, and no draw of
/// the shared random streams moves. A patch keeps to the free space of the body plates (off the body's
/// outline, the cap, the talus and the other plates by `marginM`) and `openingM` off the final outline of
/// every opening; the part of a candidate that fits is kept if it is still at least `sizeM[0]` across and has
/// no hole, and a candidate that would touch a patch kept before it (cells left to right, rows top to bottom)
/// is dropped.
///
/// `cellM` and `share` are calibrated on the seeds 0..19 of the specification's test world
/// (engine.terrain.ochre-erosion): 2.2 patches per 100 m^2 of the body's front face (1 to 3 were asked for),
/// more than half of them under 1.5 m.
struct OchrePeelTable {
    double cellM = 4;                       ///< Spacing of the candidate lattice, metres.
    double share = 0.8;                     ///< Chance that a cell holds a candidate.
    std::array<double, 2> sizeM{0.5, 4};    ///< Largest extent of a patch, metres; small ones more often.
    std::array<double, 2> aspect{1.3, 2.4}; ///< Ratio of the long axis over the short one.
    double turnDeg = 20;                    ///< The long axis follows the layers within +- this.
    double lipDeg = 50;                     ///< The sharp edge faces up (-90 degrees) within +- this.
    double rough = 0.22;                    ///< How far the outline wanders, share of the radius.
    double openingM = 0.25;                 ///< Clearance from the final outline of every opening, metres.
    double marginM = 0.25;                  ///< Clearance from the body's outline and the plates, metres.
};
inline constexpr OchrePeelTable OCHRE_PEEL{};

/// @brief What the peeled patches of the OchreV1 look need from the rest of the build.
struct OchreBody {
    std::uint32_t seed{};             ///< The level's noise seed (visual::noiseSeed).
    visual::WorldFrame frame;         ///< Where the piece's world lies in the level.
    const visual::Bedding* bedding{}; ///< The layers the patches lie along; null: horizontal.
    OchrePeelTable table = OCHRE_PEEL;
};

// ---------------------------------------------------------------- options
/// @brief `open(x, y)`: true inside a visual opening of the body. Empty = `null` (no openings).
using Open = std::function<bool(double, double)>;

/// @brief Options of build().
struct BuildOptions {
    double py = 0.4;  ///< Projection (`opts.py || 0.4`: 0 and NaN also mean 0.4).
    double dTop = 16; ///< Height of the top face of the walkable bed (`opts.dTop`, default 16).
    /// Depth of the body's front face: the cap's front lies BedsTable::lip in front of it. Empty
    /// (`null`): the cap's back face lies at z = 0 and the walkable beds carry a `sortZ`.
    std::optional<double> zBody;
    Open open; ///< The lower beds leave these openings open.
    /// The cap style tables. The reference reads its module tables `BEDS` and `PLATES`, which its
    /// tools may tune; they are options here because the port has no mutable globals.
    BedsTable beds = BEDS;
    PlatesTable plates = PLATES; ///< Applied over `beds` when Params::capPlates >= 0.5.
    /// The OchreV1 look of the cap (OchreCapTable). Empty: the Legacy look, plate for plate as before.
    std::optional<OchreCap> ochre;
};

/// @brief Options of body().
struct BodyOptions {
    /// The body's nodes, row by row (`nx * ny`): not 0 = body below the cap band. Node (i, j) lies at
    /// x = i * g, y = y0 + j * g.
    std::span<const std::uint8_t> mask;
    int nx{}, ny{};                      ///< Number of nodes per row / per column.
    double g{};                          ///< Node spacing, world units.
    double y0{};                         ///< World y of row 0.
    std::span<const Ring> voids;         ///< Rings kept open: the body's openings.
    std::span<const Plate> plates;       ///< The plates already built (cap, lower beds, talus): kept clear.
    double zBody = -30;                  ///< Depth of the body's front face (`o.zBody`, default -30).
    double py = 0.4;                     ///< Projection (`o.py || 0.4`).
    BodyPlatesTable style = BODY_PLATES; ///< `o.style` merged over BODY_PLATES.
    /// The peeled patches of the OchreV1 look (OchrePeelTable). Empty: the Legacy look, no patches.
    std::optional<OchreBody> ochre;
};

/// @brief What body() makes.
struct BodyFlakes {
    std::vector<Plate> plates; ///< The large flakes over the body (kind BodyPlate).
    std::vector<Peel> peels;   ///< OchreV1: the patches of its front face that have peeled off.
};

/// @brief Options of ground().
struct GroundOptions {
    double py = 0.4;            ///< Projection (`o.py || 0.4`).
    double zBody = -30;         ///< Depth of the body's front face (`o.zBody`, default -30).
    GroundTable style = GROUND; ///< `o.style` merged over GROUND.
};

// ---------------------------------------------------------------- API
/// @brief The cap of every walkable surface and the talus (`Rock.plates.build`).
/// @details Per surface, run by run from left to right: the walkable bed (Cap; here and there a
/// CapRaised slab right after the flake it lies on), then the partial lower beds, then the base beds
/// of the surface and its second course (CapLow), in the OchreV1 look then the fills behind the joints of
/// its cap (BodyPlate, OchreCapTable). After all surfaces: the talus blocks that are not covered by base
/// beds (Talus). Plates are only placed where the layout has rock.
/// @return The plates in the order they were made; rings are clockwise on screen (solid on the right).
std::vector<Plate> build(const layout::Layout& L, const BuildOptions& opts = {});

/// @brief Large flakes laid over the body along its bedding (`Rock.plates.body`).
/// @details Every bed (a set of layout::setAt) is cracked into cells; a share of the cells carries a
/// plate, cut around the body's openings (Plate::holes) and kept off the body's outline and the
/// other plates. Small or narrow pieces are dropped. Decoration only: not part of the collision.
/// With `o.ochre` (the OchreV1 look) it also shapes the peeled patches of the body's front face in the space
/// the plates leave free (OchrePeelTable); the plates are the same with and without.
/// @return Plates of kind BodyPlate, empty when `style.share` is not positive or no node is free; the
/// patches.
BodyFlakes body(const layout::Layout& L, const BodyOptions& o);

/// @brief The ground strip: paving slabs from x = 0 to Layout::W (`Rock.plates.ground`).
/// @details A lit top face behind the ground line, a low front below it, cracked into slabs with
/// diagonal joints. Drawn behind the body. Decoration only: not part of the collision.
/// @return Plates of kind Ground, left to right, each with `sortZ = style.sort`.
std::vector<Plate> ground(const layout::Layout& L, const GroundOptions& o = {});
} // namespace prkos::terrain::plates
