/// @file
/// @brief Layer 3b of the terrain generator: the eroded rib lattice of the rock.
/// @details Port of `src/ribs.js` of the reference (`Rock.ribs`). Pure: depends on core, layout and
/// trace only. Everything here is visual; the collision is built from the layout and does not change.
///
/// In the reference image the mass between the cap and the ground is not a flat wall: it is a frame
/// of rounded ribs with openings between them. Two generations of that look live here:
///
/// - the RIB GAPS (layout param `ribGaps` = 1, the default): every hole of the body and of the recess
///   is the gap between two ribs of a frame. Three frames exist, chosen by the layout param
///   `ribStyle`: voronoi (2, ribs along the edges of a stretched Voronoi diagram), ribFrame (1,
///   parallel straight ribs; also the pillars of the gallery back walls) and struts (0, a warped
///   Voronoi net). Each returns a Frame: the openings as holes and the opening potential `air`. An
///   opening lies near the open air or in a swarm (layout::HOLES): on a tall rock the middle of a
///   large face stays whole;
/// - the older look (`ribGaps` = 0): round tafoni cut as STEPPED FUNNELS (plan, throughPlan, funnel,
///   rimSteps) and a packing of windows, tafoni and grooves around them (build, forBody, forRecess).
///
/// The option objects of the reference become structs whose optional members are `std::optional`:
/// an empty optional is the reference's `undefined`, and every function reads a member exactly as
/// the reference does (`o.x != null ? o.x : d` or `o.x || d`, which also replaces 0 and NaN). The
/// `Object.assign` merges of the reference are a copy of the struct followed by assignments.
///
/// @code
///   using namespace prkos::terrain;
///   ribs::FrameOptions o;                     // the grid of the traced region field F
///   o.mask = bodyMask;  o.cap = capMask;      // node masks, F.nx * F.ny values each
///   o.nx = F.nx;  o.ny = F.ny;  o.g = F.g;  o.y0 = F.y0;
///   o.small = L.P.holeDensity;                // ... and the other rib gap options
///   const ribs::Frame frame = ribs::voronoi(L, o);
///   body.holes = frame.holes;                 // the openings between the ribs
///   const bool nearOpening = frame.count && frame.air(x, y) > -6;
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/visual.hpp"
#include "prkos/procgen/terrain/visualField.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace prkos::terrain::ribs {
// ---------------------------------------------------------------- constants
/// @brief Minimum rib width between holes / grooves of the packing, world units.
inline constexpr double RIB = 10;
/// @brief The base flow angle is steepened by this factor for the ribs (reference: about 50-65 degrees).
inline constexpr double STEEPEN = 1.8;

/// @brief The compact rim of a through window (`Rock.ribs.COMPACT`, see throughPlan).
struct CompactTable {
    double deep = 0.6; ///< the terraces lie in the deepest part of the cavity (see plan)
    double r2 = 20;    ///< window radius from which a second terrace is possible
    double p2 = 0.35;  ///< probability of the second terrace
};
inline constexpr CompactTable COMPACT{};

/// @brief Large through windows of the packing, placed first (`windows` option of build).
struct WindowOptions {
    double density{};              ///< share of the part's area tried, relative to the smallest window
    double rMin{}, rMax{};         ///< window radius range
    std::array<double, 2> cap{};   ///< a window is capped at `rMax` x a random value of this range
    std::array<double, 2> gap{};   ///< range of the strut width kept to every other cut
    double margin{};               ///< rock kept to the part's outline
    std::array<double, 2> elong{}; ///< range of the elongation along the ribs
    double jitter{};               ///< random rotation, radians (full range)
    double gateBase{};             ///< share of candidates accepted outside the eroded swarms
};
/// @brief Grooves of the packing: long, narrow, shallow blind cuts along the ribs.
struct GrooveOptions {
    double density{};              ///< tries per 500 square units of the part
    std::array<double, 2> depth{}; ///< range of the cut depth
};
/// @brief Direction a tafone of the packing is elongated along.
enum class Orient {
    Flow, ///< `'flow'`: the local flow direction of the layout
    Rib   ///< `'rib'`: the steepened rib direction
};
/// @brief Tafoni of the packing (`tafoni` option of build). Sizes are window radii.
struct TafoniOptions {
    double density{};              ///< about the share of the area that is cut
    double rMax{};                 ///< radius of the largest level
    double through{};              ///< share of through tafoni
    std::array<double, 2> depth{}; ///< depth range of the blind ones
    /// Relative radii, packed from larger to smaller. Empty optional: `[1, 0.7, 0.5]`.
    std::optional<std::vector<double>> levels;
    std::optional<std::array<double, 2>> elong; ///< elongation range. Empty: `[1.3, 2.2]`.
    Orient orient{Orient::Flow};
    std::optional<double> jitter; ///< random rotation, radians. Empty: 0.6 (`!= null`).
    std::optional<double> margin; ///< rock kept to the part's outline. Empty: 3 (`!= null`).
    double gateBase{};            ///< share accepted outside the swarms (`|| 0`)
    /// Window radius from which a tafone is through with the full share; smaller ones less often.
    /// 0 = any size (`T.throughSize ? ... : 1`).
    double throughSize{};
    double tries{}; ///< tries per expected tafone. 0 = 2 (`|| 2`).
};

/// @brief The lattice of the body in the older look (`Rock.ribs.LATTICE`, see forBody).
struct LatticeTable {
    double rim = 8; ///< closed rim of material along the body outline (world units)
    double rib = 8; ///< minimum rib width between voids
    /// The strut lattice: large through windows first (window radius rMin..rMax, capped per window at
    /// cap x rMax), struts of gap units between them, margin units of rock to the body outline;
    /// compact rims (throughPlan).
    WindowOptions windows{1.0, 9, 60, {0.4, 1}, {6, 14}, 4, {1.05, 1.6}, 0.35, 0.5};
    /// The tafoni of the lattice (`margin` is added by forBody: the rim).
    struct Tafoni {
        double density = 0.9, rMax = 24;
        std::array<double, 5> levels{1, 0.75, 0.55, 0.4, 0.3};
        std::array<double, 2> elong{1.05, 1.7};
        Orient orient = Orient::Rib;
        double jitter = 0.4, gateBase = 0.3, through = 0.9, throughSize = 8;
        std::array<double, 2> depth{24, 45};
        double tries = 3;
    } tafoni;
    GrooveOptions grooves{0.35, {5, 12}};
};
inline constexpr LatticeTable LATTICE{};

/// @brief The strut frame (`Rock.ribs.STRUTS`, see struts).
/// @details In the references the thick rock between the cap and the ground is not a mass with holes
/// in it but a frame of struts - beams along the rib direction joined at nodes, with large openings
/// between them. The openings are the cells of an anisotropic Voronoi diagram (seeds about `cell`
/// apart, cells stretched `elong` x along the rib direction), each shrunk by half the strut width
/// from every neighbour, kept `rim` from the body outline and `base` above the ground. All terms are
/// joined by a smooth minimum, so the joints get fillets of radius ~`round`; the plane is warped by
/// up to `warp` units, so the struts bend and flow. Low-frequency noise closes the openings in
/// patches (a `solid` share at the layout param struts = 1). Openings under `minArea` stay closed.
/// Under the cap the openings reach up to `capRim` below it and the struts flare into its underside
/// (a smooth minimum `flare` wide).
/// RIB GAPS (options small / through / scale): the cells vary in size (down to `small` x cell);
/// openings over `blindArea` go through, of the smaller ones a `through` share, the others are blind
/// gaps `blind` deep; `ribSolid` replaces `solid`, `ribInner` / `ribBand` are the limits the terrain
/// description passes as minInner / minBand.
struct StrutsTable {
    double cell = 115, elong = 1.5;
    std::array<double, 2> width{18, 28};
    double rim = 14, capRim = 8, flare = 30, base = 24, round = 10, warp = 18, minArea = 600, solid = 0.4;
    double small = 0.45;
    std::array<double, 2> blind{30, 48};
    double blindArea = 6500, ribSolid = 0, ribInner = 0, ribBand = 34;
};
inline constexpr StrutsTable STRUTS{};

/// @brief The frame of a gallery back wall with rib gaps (`Rock.ribs.PILLARS`; used by the terrain
/// description to fill the options of struts / ribFrame for the recess).
/// @details The cells are stretched `elong` x along a nearly vertical direction (leaning `lean` x the
/// rib angle away from the vertical), so the struts between them are support pillars from the floor
/// to the ceiling, kept only `rim` from the outline. The pillar width is `width[0]` x the strut width
/// at backOpen = 0 down to `width[1]` x at backOpen = 1. With the clean ribs the pillars bend
/// (`bend` = [amplitude, wavelength along, wavelength across]) and flare into the ceiling and the
/// floor (`waist` = [share, distance]).
struct PillarsTable {
    double lean = 0.3, elong = 2.4, cell = 1.2, rim = 8, round = 30, warp = 30;
    std::array<double, 2> width{4, 1.6};
    std::array<double, 3> bend{22, 120, 140};
    std::array<double, 2> waist{0.3, 30};
};
inline constexpr PillarsTable PILLARS{};

/// @brief The Voronoi ribs (`Rock.ribs.VORONOI`, layout param ribStyle = 2; see voronoi).
/// @details Cells `cell` apart across the ribs, stretched `elong` x along them, seeds on a lattice
/// jittered by `jitter` x cell; ribs `width` wide flaring into the cap (`flare`), openings kept
/// `capRim` below it. An opening less than `minInner` deep stays closed, a blind one shorter than
/// `blindLen` x its width goes through, a gallery ceiling keeps an opening only where it is at least
/// `minThick` thick, `ribBand` replaces STRUTS.ribBand. `oval` = radius of the smoothing of every
/// outline, `through` = share of see-through openings instead of the layout param throughRatio.
/// `pillarJitter` is the jitter of the back wall's pillars (used by the terrain description).
struct VoronoiTable {
    double cell = 60, elong = 2.2, jitter = 0.45;
    std::array<double, 2> width{18, 26};
    double round = 12, flare = 16, capRim = 18, minInner = 6, minLen = 0, blindLen = 2.5, whole = 0;
    double cluster = 0, pillarJitter = 0.25, minThick = 90, ribBand = 20, oval = 10;
    /// Empty would mean "the caller's `through` option" (`V.through != null ? V.through : o.through`).
    std::optional<double> through = 1;
};
inline constexpr VoronoiTable VORONOI{};

/// @brief The Voronoi ribs of the OchreV1 look (see voronoiOchre).
/// @details The candidate lattice is that of VORONOI (`cell` x holeSize / 1.4 across the ribs, rows 0.866
/// apart, `jitter`, stretched `latticeElong` x along the ribs), laid in the level's world, so a candidate has
/// the same identity in every piece. Each candidate has its own direction and axis ratio (`elong`), the
/// metric of its cell. The widths, roundings, rims and limits are VORONOI's: openings keep `rim` from the
/// open air, `capRim` below the cap and `base` above the ground, ribs `width` wide with fillets of `round`,
/// flaring into the cap by `flare`; an opening less than `minInner` deep anywhere, or a gallery ceiling
/// thinner than `minThick`, or a thin band less than `ribBand` deep, stays closed; smaller than `minArea`
/// too.
struct OchreTable {
    double cell = 60, jitter = 0.45, latticeElong = 2.2;
    std::array<double, 2> elong{1.3, 3.2};
    std::array<double, 2> width{18, 26};
    double round = 12, flare = 16, rim = 14, capRim = 18, base = 24;
    double minInner = 6, minThick = 90, ribBand = 20, minArea = 600, oval = 10;
    /// The body grid of a full build (BuildOptions::grid by default), units. A coarser grid (a preview) keeps
    /// an opening only with a margin, so that it shows no opening the full build closes: its boundary nodes
    /// count half the area they cover beyond a full build's node, and it must be `coarseInner` deeper per
    /// unit of grid beyond this one.
    double fullGrid = 2, coarseInner = 0.5;
    /// A candidate stays with `probability = clamp01(gain * density * (openFloor + openSlope * openWeight))`,
    /// `openWeight = 1 - smoothstep(openFrom, openTo, C)`; `density = clamp(holeDensity / densityOne, 0,
    /// densityMax)`.
    double openFrom = 0.20, openTo = 0.93, openFloor = 0.08, openSlope = 1.35, densityOne = 0.45,
           densityMax = 3.333334;
    /// Near an opening of the rock face the ribs turn towards its outline: weight `arch` at the outline,
    /// fading between `archBand` metres from it.
    double arch = 0.55;
    std::array<double, 2> archBand{1, 3};
    /// The wander of the ribs' direction, degrees and the size of its features in metres: slow and fast.
    std::array<double, 2> wanderSize{18, 4};
    double fastDegrees = 5;
};
inline constexpr OchreTable OCHRE{};
/// @brief The multiplier of the keep probability that makes the body's openings 0.60 of the Legacy count at
/// the default parameters (calibrated on the seeds 0..19 of the acceptance harness; see visualTests).
inline constexpr double OCHRE_GAIN = 0.6;

/// @brief The classes of a blind cavity: the share of the blind draw `v` it takes (up to `upTo`, the first
/// that fits) and its depth range in units.
struct CavityClassTable {
    CavityKind kind;
    double upTo, lo, hi;
};
inline constexpr std::array<CavityClassTable, 3> CAVITY_CLASSES{{{CavityKind::Recess, 0.3125, 2.4, 7.2},
                                                                 {CavityKind::Shallow, 0.6875, 7.2, 19.2},
                                                                 {CavityKind::Deep, 1.0, 19.2, 48}}};

/// @brief The parallel ribs (`Rock.ribs.RIBS`, layout param ribStyle = 1; see ribFrame).
/// @details Ribs `pitch` apart (each moved by at most `jitter` x pitch), `width` wide. A gap that
/// runs on for more than `len` is tied by horizontal bands `bridge` high. The openings keep `capRim`
/// below the cap, `rim` from the open air and `base` above the ground, with fillets of radius
/// ~`round`. An opening less than `minInner` deep or shorter than `minLen` x its width stays closed.
struct RibsTable {
    double pitch = 60;
    std::array<double, 2> width{20, 28};
    double jitter = 0.1, len = 200, bridge = 22, round = 16, rim = 10, capRim = 22, base = 14;
    double minInner = 4, minLen = 2;
};
inline constexpr RibsTable RIBS{};

// ---------------------------------------------------------------- tafoni: stepped funnels
/// @brief An ellipse swept by (sx, sy): the outline of a cut, as the packing sees it.
/// @details Members in the reference's order (`ell` in ribs.js).
struct SweptEllipse {
    double cx{}, cy{}; ///< centre before the sweep
    double rx{}, ry{}; ///< radii along the rotated axes
    double ca{}, sa{}; ///< cos / sin of rot
    double rot{};      ///< rotation, radians
    double sx{}, sy{}; ///< the sweep
};

/// @brief The terraces of a funnel (the result of plan).
struct Plan {
    std::vector<double> widths; ///< width of every terrace, outermost first
    std::vector<double> depths; ///< bottom depth of every step; the last one is the cavity's depth
    /// Offset `[dx, dy]` of every terrace (a thick and a thin side). Empty = none (`P.shifts` absent).
    std::vector<std::array<double, 2>> shifts;
    double wobMax{}; ///< the largest offset of the wobble (`P.wobMax || 0`)
    /// Offset added to both radii of every outline at the parameter t: a low-frequency wobble that
    /// all outlines of a funnel share. Empty = none.
    std::function<double(double)> wob;
};

/// @brief The rings of a funnel (the result of funnel).
struct Funnel {
    Ring ring;                ///< the core (window), reversed
    std::vector<RimStep> rim; ///< the terraces, outermost first, rings reversed
    SweptEllipse outer;       ///< the outline of the outermost step, for the packing
};

/// @brief The terraces of a funnel with the window radius r.
/// @details Every terrace is wider than the projection of the depth of the step inside it, shifted
/// off-centre (mostly to the same side) and all outlines share a low-frequency wobble.
/// @param r Window radius (minor axis).
/// @param depth Depth of the cavity.
/// @param steps Number of terraces.
/// @param rnd Random stream; `steps` + 1 + 2 * `steps` + 4 numbers are drawn.
/// @param wide Terrace width multiplier (`wide || 1`: 0 selects 1).
/// @param deep 0..1: the first terrace lies at `deep` of the depth above the throat (`deep || 0`).
Plan plan(double r, double depth, int steps, core::Mulberry32& rnd, double wide = 1, double deep = 0);
/// @brief The plan of a THROUGH window: a compact rim of one terrace, two for windows from the radius
/// COMPACT.r2 (with probability COMPACT.p2), lying deep in the cavity (COMPACT.deep).
Plan throughPlan(double r, double depth, core::Mulberry32& rnd);
/// @brief The rings of a funnel: the window ellipse (rx, ry, rot) at (cx, cy) framed by the terraces
/// of `P`. Every step's outline is its ellipse moved along the sweep to the depth where the step
/// starts and swept over the depths it spans.
/// @param sweep `[vx, vy]`: how far the projection moves a point per unit depth (reversed).
Funnel funnel(double cx, double cy, double rx, double ry, double rot, const Plan& P,
              const std::array<double, 2>& sweep);
/// @return Number of terraces of a tafone with the window radius r (minor axis). Draws one number
/// from `rnd` when r > 18.
int rimSteps(double r, core::Mulberry32& rnd);

// ---------------------------------------------------------------- the packing (older look)
/// @brief Test of a world point (`solid`, `core`, `mask`, `avoid` of the reference).
using PointTest = std::function<bool(double, double)>;

/// @brief Options of build, the general packing.
struct BuildOptions {
    PointTest solid; ///< the part has rock at (x, y) with enough margin for an outline point
    PointTest core;  ///< a grid cell centre counts as part of the part (candidate centres)
    /// Existing cuts to keep away from. Only cx, cy, rx, ry, rot, sx, sy are read.
    std::vector<SweptEllipse> holes;
    double salt{};                        ///< random stream of this part (xor-ed into the seed)
    std::optional<TafoniOptions> tafoni;  ///< empty = no tafoni
    std::optional<double> rib;            ///< minimum material width between cuts. Empty: RIB.
    GrooveOptions grooves;                ///< required
    std::optional<WindowOptions> windows; ///< empty = no windows
    /// Fast approximate test of the part (e.g. its traced node mask) for sizing the windows. Empty:
    /// `solid`.
    PointTest mask;
    std::optional<std::array<double, 2>> sweep; ///< see funnel. Empty: `[0, 0.4]`.
    double partDepth{};                         ///< thickness of the part. 0 = 60 (`|| 60`).
};
/// @brief The general packing: dart throwing over the part, modulated by low-frequency noise. Windows
/// first (each sized by bisection), then tafoni from larger to smaller, then grooves (a groove that
/// does not fit is retried shorter). Deterministic: own random stream per part from the layout seed.
/// @return The cuts in the order they were placed.
std::vector<Hole> build(const layout::Layout& L, const BuildOptions& opts);

/// @brief Options of forBody.
struct BodyOptions {
    std::optional<double> band;                 ///< the cap band. Empty: 22.
    std::vector<SweptEllipse> holes;            ///< outlines of the existing cuts (the layout's tafoni)
    std::optional<std::array<double, 2>> sweep; ///< see BuildOptions::sweep
    double partDepth{};                         ///< see BuildOptions::partDepth
    PointTest mask;     ///< fast test of the body (its traced node mask). May be empty.
    bool windows{true}; ///< false = no large windows (`opts.windows === false`)
    PointTest avoid;    ///< true where no cut may lie (around the strut openings). May be empty.
};
/// @brief The body: the lattice (LATTICE; dense voids along the ribs) and a few grooves between the
/// layout's tafoni.
std::vector<Hole> forBody(const layout::Layout& L, const BodyOptions& opts);

/// @brief Options of forRecess.
struct RecessOptions {
    std::optional<std::array<double, 2>> sweep; ///< see BuildOptions::sweep
    double partDepth{};                         ///< see BuildOptions::partDepth
};
/// @brief The recess (gallery back walls): its own tafoni and grooves.
std::vector<Hole> forRecess(const layout::Layout& L, const RecessOptions& opts = {});

// ---------------------------------------------------------------- frames (rib gaps)
/// @brief Options of struts, voronoi and ribFrame (one object in the reference: the terrain
/// description passes the same rib gap options to whichever frame the rib style selects).
/// @details An empty optional is `undefined`. The comment of each member says how it is read:
/// "`!= null`" members use their default only when empty, "`||`" members also when 0 or NaN, and
/// "truthy" members switch a rule on when set to anything but 0 / NaN.
struct FrameOptions {
    /// @name The node grid
    /// @{
    std::span<const std::uint8_t> mask; ///< node mask of the part, `nx * ny` values row by row
    /// Node mask of the cap band on the same grid; empty = none. With it the openings keep `rim` from
    /// the open air (outside the part and the cap) but only `capRim` from the cap.
    std::span<const std::uint8_t> cap;
    int nx{}, ny{}; ///< number of nodes per row / per column
    double g{};     ///< node spacing, world units
    double y0{};    ///< world y of the first row (the first column is at x = 0)
    /// @}

    /// @name Read by struts and ribFrame
    /// @{
    std::optional<int> steps;                   ///< bisection steps of the outlines (`|| 5`)
    std::optional<double> eps;                  ///< tolerance of their simplification (`|| 0.5`)
    std::optional<double> salt;                 ///< seed salt: another part, another frame (`|| 0`)
    std::optional<double> through;              ///< share of through openings, clamped to 0..1 (`!= null`: 1)
    std::optional<std::array<double, 2>> blind; ///< depth range of the blind ones (`||` STRUTS.blind)
    std::optional<double> scale;                ///< factor of the cell size / of the pitch (`|| 1`)
    /// Direction of the cells / ribs in degrees, y down (`!= null`: the steepened flow angle).
    std::optional<double> angle;
    std::optional<double> rim;   ///< rock kept to the open air (`!= null`: STRUTS.rim / RIBS.rim)
    std::optional<double> round; ///< fillet radius (`||` STRUTS.round / RIBS.round)
    std::optional<std::array<double, 2>> width; ///< strut / rib width range (`||` the table's)
    std::optional<double> capRim;               ///< distance kept below the cap (`!= null`: the table's)
    /// struts: seeds on a lattice jittered by this x cell instead of dart throwing (`!= null`).
    /// ribFrame: each rib moved by at most this x pitch (`!= null`: RIBS.jitter).
    std::optional<double> jitter;
    /// Smallest largest depth of an opening (its potential). struts: truthy, default any.
    /// ribFrame: `!= null`, default RIBS.minInner.
    std::optional<double> minInner;
    /// Smallest length of an opening as a multiple of its width. struts: truthy, default any
    /// (principal axes). ribFrame: `!= null`, default RIBS.minLen (extent along / across the ribs).
    std::optional<double> minLen;
    /// @}

    /// @name Read by struts only
    /// @{
    std::optional<double> solid;      ///< solid share at struts = 1 (`!= null`: STRUTS.solid)
    std::optional<double> small;      ///< share of small cells 0..1 (`|| 0`: all about `cell`)
    std::optional<double> elong;      ///< stretch of the cells along the ribs (`||` STRUTS.elong)
    std::optional<double> warp;       ///< warp of the plane, units (`!= null`: STRUTS.warp)
    std::optional<double> widthScale; ///< factor of the strut width (`|| 1`)
    std::optional<double> flare;      ///< width of the smooth minimum towards the cap (`||` STRUTS.flare)
    std::optional<double> base;       ///< distance kept above the ground (`!= null`: STRUTS.base)
    /// Truthy: smallest largest distance of an opening to the body outline.
    std::optional<double> minBand;
    /// Truthy: smallest thickness of a gallery ceiling that keeps an opening.
    std::optional<double> minThick;
    /// Truthy: smallest share of its cell (cut only by the cap and the ground) an opening must keep.
    std::optional<double> whole;
    /// Truthy: close openings without an open neighbour cell.
    std::optional<double> cluster;
    /// Truthy: a blind opening shorter than this x its width goes through.
    std::optional<double> blindLen;
    /// Truthy: radius of the smoothing of every outline (oval openings).
    std::optional<double> oval;
    /// @}

    /// @name Read by ribFrame only
    /// @{
    std::optional<double>
        density; ///< hole density 0..1.5: shorter stretches between the bands (`!= null`: 0.45)
    std::optional<double> amount; ///< the layout param struts (`!= null`: `L.P.struts`)
    std::optional<double> pitch;  ///< distance of the ribs; not scaled by `scale` (`||` RIBS.pitch x scale)
    /// Longest stretch of a gap without a band; infinity = no bands (`!= null`: from the density).
    std::optional<double> len;
    std::optional<double> bridge; ///< height of a band (`!= null`: RIBS.bridge)
    /// `[amplitude, wavelength along, wavelength across]`: bent ribs. Empty = straight.
    std::optional<std::array<double, 3>> bend;
    /// `[share, distance]`: the gaps narrow by up to that share within the distance of the frame.
    std::optional<std::array<double, 2>> waist;
    /// @}
};

/// @brief A frame of ribs or struts: its openings and the opening potential.
/// @details Immutable once built; `air` may be called from several threads at once. It owns the data
/// the potential needs and keeps no reference to the masks it was built from.
struct Frame {
    /// The openings: through cuts (depth empty) and blind gaps, rings reversed and rounded to 0.01.
    /// They carry no `rim`.
    std::vector<Hole> holes;
    int count{}; ///< number of openings; 0 = no frame
    /// The potential of the frame; empty for "no frame". Call air instead.
    std::function<double(double, double)> potential;

    /// @return The opening potential at a world point: > 0 inside an opening, about the distance to
    /// its edge. -1e9 everywhere when there is no frame; NaN for a point that is not finite.
    [[nodiscard]] double air(double x, double y) const;
};

/// @brief The strut frame of the thick part (see StrutsTable): a warped anisotropic Voronoi net.
/// @pre `o.mask` has `o.nx * o.ny` values, and so has `o.cap` when given.
/// @return No frame when the layout param struts is at most 0.01, when the part is nowhere thick
/// enough or when no opening remains.
Frame struts(const layout::Layout& L, const FrameOptions& o);
/// @brief The Voronoi ribs (see VoronoiTable): struts with the options of VORONOI merged over `o`.
/// @details Of the caller's options only the grid, steps, eps, salt, blind, angle, rim, widthScale,
/// base, scale (multiplied by VORONOI.cell / STRUTS.cell), minInner (at least VORONOI.minInner) and
/// minBand (truthy: VORONOI.ribBand) survive the merge.
Frame voronoi(const layout::Layout& L, const FrameOptions& o);
/// @brief What the OchreV1 openings need besides FrameOptions: the look, where the piece lies in the level,
/// and the layers of the rock.
struct OchreOptions {
    VisualParamsV2 look;              ///< As built (VisualParamsV2::forBuild).
    std::uint32_t seed{};             ///< visual::noiseSeed of the level's seed.
    visual::WorldFrame frame;         ///< Where the piece's units lie in the level's metres.
    const visual::Bedding* bedding{}; ///< The layers; null: every rock is of medium hardness.
    double gain = OCHRE_GAIN;         ///< See OCHRE_GAIN.
    double partDepth{};               ///< Thickness of the part the cavities are cut into, units.
};

/// @brief The openings of the body in the OchreV1 look: a Voronoi pattern of candidate cells in the level's
/// world, each kept or closed by one decision from the compactness of the rock at its centre, kept ones
/// classified as see-through or as blind cavities of three depths.
/// @details Every decision is taken per candidate and from the level's world only: the same candidate has the
/// same direction, shape, decision and class in every piece, at every resolution and in a preview. A closed
/// candidate still bounds its neighbours. Raising the density keeps the candidates it kept and adds some;
/// raising the see-through share changes classes only. `FrameOptions` supplies the grid and masks, `scale`
/// (holeSize / 1.4) and `minBand`; the other members of it are not read. Each opening carries its candidate
/// and class in Hole::cavity.
/// @return No frame when the part is nowhere thick enough or no opening remains.
Frame voronoiOchre(const layout::Layout& L, const FrameOptions& o, const OchreOptions& ochre);
/// @brief The parallel ribs (see RibsTable): a frame of the cap above, a rim along the lower outline,
/// and between them a row of parallel straight ribs. An opening is what is left of the gap between
/// two neighbouring ribs inside the frame.
/// @pre As struts.
Frame ribFrame(const layout::Layout& L, const FrameOptions& o);
} // namespace prkos::terrain::ribs
