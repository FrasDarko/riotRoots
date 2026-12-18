/// @file
/// @brief Layer 1 of the terrain generator: from walkable curves and parameters to a layout.
/// @details Port of `src/layout.js` of the reference (`Rock.layout`). From user-drawn curves (walkable
/// surfaces) and parameters it computes a Layout: per-surface slabs (cap), cliffs, galleries between
/// levels, undercuts, arches, tafoni, talus blocks, and a region classification of every world point.
/// Pure and deterministic: the same curves and parameters give the same layout on every platform.
/// Depends on core.hpp only. See DETERMINISM.md in this module for the rules that keep it so.
///
/// Morphological elements (after the reference image):
///  1. Cap of hard horizontal slabs (bedding) on top of every walkable surface.
///  2. Undercut below the cap at every cliff: a COVE - the cap juts out as a cantilever over a stem that
///     is narrowest just below it and flares out to its foot (anvil / mushroom profiles); see COVE.
///  3. Large arch(es) - elliptical openings reaching the ground; under tall formations also smaller,
///     rounder LEGS openings (struts of rock between them), so a formation stands on legs. A talus block
///     centred inside an opening that reaches the ground stays below 0.3 x its height there, so it does
///     not fill the opening.
///  4. Tafoni / alveolar erosion - clusters of elliptical holes elongated along the "flow", near open
///     space or in swarms (HOLES).
///  5. Talus along the ground line: heaps of tilted, overlapping slabs where the rock stands on the
///     ground (the sides of the openings at the ground, the ends of formations), long low slabs between
///     them; see TALUS.
///  6. Differential erosion: the rock is bedded (sets of beds below every walkable surface, a hard shelf
///     at the top of each set - see setAt); from every face exposed sideways to open space the soft part
///     of each set is worn back 25..45 units as one smooth concave sweep, the hard shelves stay. This
///     gives overhanging tiers, tables on stems and niches independent of the shape of the curves. Coves
///     and the openings of arches and legs do not expose the rock (their sides keep their own smooth
///     curve); a bed with little rock between it and open space or a gallery below is not worn
///     (ERODE.floor), and air the erosion would leave closed off is filled back. It removes rock only
///     (walkable caps, ramps and supports stay; a stem keeps at least `ERODE.minStem` + 0.3 * depth
///     units) and it is part of the classification, so the collision and the walkable lines follow it.
///     A piece it would cut off from the ground falls if it is smaller than `ERODE.fallArea`, otherwise
///     the eroded band around it is kept.
///
/// Multiple levels: every curve is a walkable surface. Where one curve lies above another a GALLERY
/// forms: in the front plane the upper level is only a slab, below it is a passage at least `clearance`
/// high, and the two are joined only by a recessed back wall with openings. A curve end closer than
/// JOIN to another curve is snapped to it -> a ramp between levels. Every level keeps at least one
/// back-wall pillar (no floating islands).
///
/// World size is arbitrary (params width / height / ground). Per-column arrays are O(width) and have
/// one element per integer x (`Layout::NX` elements); 2D grids only cover the band where rock can
/// exist. Units are world units, x to the right, **y downwards**.
///
/// Where the reference keeps a `Float32Array`, the field here is a `std::vector<float>`: the value was
/// rounded to float when it was stored. Convert to `double` before combining two of them (DETERMINISM.md,
/// rule 2). `Int16Array` -> `std::vector<std::int16_t>`, `Uint8Array` -> `std::vector<std::uint8_t>`.
///
/// The query functions (regionAt, regionColumn, depthAt, setAt) only read the layout and keep no
/// state between calls: they may be called from several threads on the same Layout.
///
/// @code
///   using namespace prkos::terrain;
///   layout::Params params;                       // layout::DEFAULTS
///   params.seed = 5;
///   const std::vector<layout::Curve> curves{{{0, 430}, {600, 250}, {1800, 430}}};
///   const layout::Layout L = layout::generate(curves, params);
///
///   layout::Region code = layout::regionAt(L, 640, 300);       // Region::Front: front rock
///   double bedding = 0;
///   double depth = layout::depthAt(L, 640, 300, &bedding);     // below the slab top; NaN outside rock
///   if (const auto set = layout::setAt(L, 640, bedding)) {
///       bool hardShelf = set->v < set->shelfV;
///   }
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace prkos::terrain::layout {
// ---------------------------------------------------------------- constants
/// @brief A curve end closer than this to another curve is joined to it (`Rock.layout.JOIN`).
inline constexpr double JOIN = 26;
/// @brief Rock closer than this below a walkable surface belongs to its cap (plates).
inline constexpr double CAP_BAND = 22;

/// @brief Bedding below every walkable surface: sets of `setHeight` (+- setVar), a hard shelf `shelf`
/// thick at the top of each.
struct StrataTable {
    double setHeight = 50, setVar = 0.35, shelf = 13;
};
inline constexpr StrataTable STRATA{};

/// @brief The beds lie parallel to a smooth DATUM, not to the slab tops: the slab tops smoothed over
/// +-`smooth` units, at most `dev` units off them, separately between cliffs (see generate). Terraces
/// and slab steps are cut into continuous beds (instead of every bed stepping with them into short
/// bars with square ends); large cliffs still bend them.
struct BeddingTable {
    double smooth = 45, dev = 18, cliff = 30;
};
inline constexpr BeddingTable BEDDING{};

/// @brief Differential erosion: soft beds worn back up to `depth` units from faces exposed sideways
/// (one smooth concave sweep per bed, deepest `waist` x the bed below its shelf); stems keep `minStem`;
/// the rock above open space or a gallery below keeps `floor` = [lo, hi]: no erosion closer than lo
/// above it, full erosion from hi up (a recess cut a lip a few units thin over a gallery ceiling, which
/// broke apart into specks). `grid` = spacing of the erosion grid; a cut-off piece smaller than
/// `fallArea` falls.
struct ErodeTable {
    double depth = 34, waist = 0.3, minStem = 40;
    std::array<double, 2> floor{6, 20};
    double grid = 3, fallArea = 900;
};
inline constexpr ErodeTable ERODE{};

/// @brief Legs: openings reaching the ground under formations at least `minT` tall over their whole
/// width (a lower one keeps its base: its lower beds run down to the ground, see plates). One per
/// `every` units of such formation at legs = 1; `h` x the rock height under the cap high (at least
/// `minH`, at most `maxH`: see SCALE), rx / ry in `round`; `leg` = rock kept between two openings,
/// `side` = rock kept between an opening and any other open space (flanks, undercuts, galleries).
/// Gentle curves (a hill, a ridge) stand on legs too (minT 90, a leg per 240, at least 28 high; was
/// 130 / 320 / 40: they stayed mounds).
struct LegsTable {
    double minT = 90, every = 240;
    std::array<double, 2> h{0.4, 0.65};
    double minH = 28, maxH = 192;
    std::array<double, 2> round{0.75, 1.25};
    double leg = 36, side = 26;
};
inline constexpr LegsTable LEGS{};

/// @brief SHINGLED SLOPES (layout param terrace = 0): the cap slabs on a slope tilt `share` = [lo, hi]
/// x the slope (at most `maxTilt`) and each one starts `step` = [lo, hi] above / below the end of the
/// previous one, up to 13 on slopes steeper than `steep` = [from, to] (a slab tilted at most maxTilt
/// would get short there): long slabs lying along the slope that overlap like shingles, as in the
/// references (nearly flat terraces read as a staircase of boxes). On a slope (steeper than
/// JOINT_SLOPE in the slab loop) a joint never steps against it: a broken-off top layer lowering the
/// next slab uphill left the end of the lower slab sticking out above it as a spike.
struct ShinglesTable {
    std::array<double, 2> share{0.82, 0.95}, step{3, 8};
    double maxTilt = 0.9;
    std::array<double, 2> steep{0.6, 1.0};
};
inline constexpr ShinglesTable SHINGLES{};

/// @brief COVES under the cap at cliffs (cantilevers, anvils, mushrooms): the cove reaches `reach` =
/// [lo, hi] x its height (+ `add`) behind the face, x `end` at a free end of a surface; its waist
/// (deepest point) lies at `waist` x its height above its floor, its floor at `base` x reach behind the
/// face; between them the stem's side follows 1 - (1 - v / waist)^flare (2: a straight diagonal brace,
/// 3: a concave stem flaring out only near its foot). The stem keeps `stem` x the formation's width
/// behind the face, at least `minStem`. A cove is at most `maxH` high (see SCALE): under a taller cliff
/// it is a notch below the cap with its floor on the face, not a cut down the whole cliff. The differential
/// erosion does not wear the soft beds back from a cove (its side stays one smooth sweep). Was the upper half
/// of an ellipse centred at the foot: its back wall stood vertical on the floor and the stem was narrowest at
/// its foot - a cave in a wall, not a slab jutting out over a stem.
struct CoveTable {
    std::array<double, 2> reach{0.75, 1.1};
    double add = 8, end = 0.6;
    std::array<double, 2> waist{0.62, 0.8}, base{0.06, 0.2}, flare{2.6, 3.4};
    double stem = 0.3, minStem = 30, maxH = 240;
};
inline constexpr CoveTable COVE{};

// SCALE, the size of the stone: coves, arches, legs and galleries grow with the height of the rock, but
// only up to the size they have on the rock the generator was tuned on (10-15 m, 240-370 units), and the
// holes stay as close to open space as they are there (HOLES). COVE.maxH, ARCH.maxH, LEGS.maxH,
// GALLERY.maxH, HOLES.frames and HOLES.tafoni lie just above the largest the fixtures and the example
// levels produce, so those stay as they are. A taller rock
// gets more rock around features of the same size, not larger features: its plates, beds and holes keep
// their size, openings 50 m high in a 100 m cliff would read as a coarser stone, and holes all over it
// as a sponge.

/// @brief Large ARCHES (step 7): (0.75..0.97) x the rock height under the cap high, but at most `maxH`
/// (see SCALE).
struct ArchTable {
    double maxH = 288;
};
inline constexpr ArchTable ARCH{};

/// @brief GALLERIES (step 3): the passage between a level and the one above it is at most `maxH` high
/// (see SCALE). Above it the mass of the upper level hangs down, so a level far above another stands on
/// rock with a cave along the lower one, not on a thin slab over a hall with the pillars of its back wall
/// (at a free end of the upper slab the ceiling still rises to its overhang).
struct GalleryTable {
    double maxH = 288;
};
inline constexpr GalleryTable GALLERY{};

/// @brief TIERS (step 0): a wall at least `minDrop` high - a steep part of a curve, or a free end that
/// drops to the ground - is a staircase of cliffs about `h` high with walkable benches `depth` deep between
/// them, as a tall canyon wall weathers back in ledges (see SCALE): each tier gets the cap, the cove and
/// the talus of a wall of the size the generator was tuned on. The top edge stays where the curve has
/// it. The benches take the steep part of the curve and at most `room` of the level below in front of
/// it, or of the free ground in front of a free end up to the next curve (all of it up to the edge of
/// the world, less `edge`), and never lie over or under another curve; less room gives fewer or narrower
/// benches, none narrower than `minDepth`. The cove under the cap of a tier reaches at most `cove` x the
/// depth of the bench above it behind its face (at the top edge: of the bench below it), so it stays in
/// front of the tier above. `minDrop` lies above the highest wall of the fixtures and the example levels,
/// so those stay as they are. CurveParams::tiers scales the depth of the benches.
struct TiersTable {
    double minDrop = 300;
    std::array<double, 2> h{192, 312}, depth{48, 96};
    double minDepth = 36, room = 0.45, edge = 24, cove = 0.5;
};
inline constexpr TiersTable TIERS{};
/// @return The farthest the staircase of a free end `drop` units above the ground reaches out from it,
/// with benches `share` x as deep as TIERS draws them (CurveParams::tiers); 0 for a wall that stays one
/// cliff. A world needs this much room beyond such an end (and TIERS.edge more) for all its benches.
double tierReach(double drop, double share = 1);

/// @brief HOLES lie where the rock meets open space - the air around it, its coves, arches, legs and
/// galleries (see SCALE): everywhere near it, farther in only in swarms, up to `swarm` farther where a
/// smooth noise `period` units across lies above `edge` (fully above its upper value). Near means within
/// `frames` for an opening of a rib gap frame (ribs.hpp, measured from the open air beyond the body and
/// the cap) and within `tafoni` for a tafone of step 8 (measured on the layout's grid). On the rock the
/// generator was tuned on the whole body is near; on a taller one the middle of a large face stays
/// whole but for the swarms. See holeReach.
struct HolesTable {
    double frames = 144, tafoni = 240, swarm = 700, period = 420;
    std::array<double, 2> edge{0.05, 0.45};
};
inline constexpr HolesTable HOLES{};

/// @brief TALUS at the base (step 9): HEAPS of fallen slabs where the rock stands on the ground, long
/// low slabs between them, not a row of similar bricks (user: the ground strip read as a row of bricks
/// with small teeth and chips in front).
/// @details A heap may lie at an edge of the rock on the ground (the side of an opening reaching the
/// ground, the end of a formation at least `footT` tall), with the chance `heapP`, at least `heapGap`
/// from the next one (a heap at every edge merged into an even strip where the legs stand close): a
/// ramp of overlapping slabs `heapH` = [lo, hi] x the rock's height there high (at most `heapMax` and
/// `heapOpen` x the height of the opening beside it), falling off on both sides with the slope
/// `heapSlope` = [lo, hi]; its blocks `heapW` = [lo, hi] wide, their tops following its slope.
/// Elsewhere boulders (chance `boulderP`) `boulder` = [lo, hi] high and `bw` = [lo, hi] x their height
/// wide, slabs `slab` = [lo, hi] high and `sw` = [lo, hi] x their height wide, every block
/// `minW`..`maxW` wide. Neighbours overlap by `overlap` = [lo, hi] x the width and a block lower than a
/// neighbour leans on it (the end next to the taller one raised by `lean` = [lo, hi] x its height);
/// smaller blocks lie in front of larger ones (the heaps read layered). A second layer only on blocks
/// at least `stackMin` wide (chance `stack`), at least `stackW` x its own height wide (the narrow ones
/// were the teeth). In front a few low wide slabs (`front`: chance per slot, width, height, gap)
/// instead of the row of small pebbles (they read as chips along the bottom edge).
/// `strip` = 1 (painted look, step 4: references/ref6_painted.png): the ground is paved by the ground
/// strip of the plates layer (visual only), so the base keeps only the heaps at the legs and the
/// boulders - no slabs between them, no arch floors, no front slabs - and the heaps are lower (heapH
/// 0.18 .. 0.34 -> 0.12 .. 0.22, heapMax 72 -> 40: the painting's heaps are a few slabs leaning on the
/// legs). The ground walk line between the heaps is the flat ground line. strip = 0: the talus as
/// before (with groundStrip: false in the terrain build, the old base).
struct TalusTable {
    double footT = 25, heapP = 0.9, heapGap = 180;
    std::array<double, 2> heapH{0.12, 0.22};
    double heapMax = 40, heapOpen = 0.5;
    std::array<double, 2> heapSlope{0.25, 0.45}, heapW{45, 100};
    double boulderP = 0.1;
    std::array<double, 2> boulder{18, 32}, bw{1.4, 2.3}, slab{7, 16}, sw{4.5, 9};
    double minW = 40, maxW = 230;
    std::array<double, 2> overlap{0.1, 0.25}, lean{0.3, 0.7};
    double stack = 0.4, stackMin = 70, stackW = 4;
    /// @brief The low wide slabs in front: chance per slot, width, height, gap.
    struct Front {
        double p = 0.35;
        std::array<double, 2> w{45, 120}, h{3.5, 7}, gap{70, 260};
    } front;
    double strip = 1; ///< A number used as a flag, as in the reference (0 = off).
};
inline constexpr TalusTable TALUS{};

/// @brief Generator parameters (`Rock.layout.DEFAULTS`). Every JavaScript number is a double.
/// @details The fields are declared in the reference's key order, which is the order in which the
/// terrain description writes `source.params` (without width, height and ground).
struct Params {
    double seed = 37;
    double width = 1800, height = 600, ground = 472;
    double capThick = 30; ///< thickness of the hard cap
    /// 1 = separate cap plates (see plates PLATES), 0 = the top of a level is one lip of the rock
    double capPlates = 1;
    double arches = 1; ///< number of large arches
    /// density of the legs: smaller openings reaching the ground under tall formations (0 = none)
    double legs = 1.0;
    /// the thick rock as a frame of struts with large openings (0 = none, see ribs STRUTS)
    double struts = 1.0;
    /// 1 = every hole is a gap between the struts / ribs (holeSize, holeDensity, throughRatio shape the
    /// gaps), 0 = round tafoni and the lattice between the struts (see the terrain description)
    double ribGaps = 1;
    /// with ribGaps: 2 = ribs following a Voronoi pattern (ribs VORONOI), 1 = parallel straight ribs in
    /// a frame (ribs RIBS), 0 = the warped Voronoi strut net (ribs STRUTS)
    double ribStyle = 2;
    double archSize = 1.0;     ///< relative arch width
    double holeDensity = 0.45; ///< tafoni density
    double holeSize = 1.4;     ///< tafoni size (calibrated against reference.png)
    double throughRatio = 0.7; ///< share of through holes
    double flowAngle = -30;    ///< tilt of the "flow" (streaks, hole elongation), degrees
    double undercut = 1.0;     ///< strength of the undercut below the cap
    double slabLen = 110;      ///< average length of the top slabs
    double rubble = 1.0;       ///< amount of talus at the base
    /// differential erosion of soft beds (0 = none): tiers, tables on stems, niches
    double erosion = 1.0;
    /// 0 = slabs lie along the slope and overlap like shingles with small steps (SHINGLES), 1 = slopes
    /// become terraces of nearly flat slabs with steps up to 13 units (walkable without jumping); both
    /// centred on the curve
    double terrace = 0;
    double clearance = 100; ///< minimum passage height in a gallery (above the lower surface)
    double hang = 0.4;      ///< 0 = thin upper slab, 1 = mass hangs down to the passage height
    /// openness of the gallery back wall (arches / windows; with ribGaps the width of its pillars)
    double backOpen = 0.5;
};
inline constexpr Params DEFAULTS{};

/// @brief Name and member of one parameter.
struct ParamField {
    std::string_view name;  ///< The key of the reference object (`capThick`, `flowAngle`, ...).
    double Params::* field; ///< The member holding it.
};
/// @brief Every parameter by name, in the reference's key order.
/// @details For code that handles parameters generically: reading and writing them in files,
/// listing them in an editor. The terrain description writes `source.params` in this order.
/// @code
///   layout::Params params;
///   for (const layout::ParamField& p : layout::PARAM_FIELDS) {
///       if (p.name == "slabLen") { params.*p.field = 140; }
///   }
/// @endcode
inline constexpr std::array<ParamField, 24> PARAM_FIELDS{{
    {"seed", &Params::seed},
    {"width", &Params::width},
    {"height", &Params::height},
    {"ground", &Params::ground},
    {"capThick", &Params::capThick},
    {"capPlates", &Params::capPlates},
    {"arches", &Params::arches},
    {"legs", &Params::legs},
    {"struts", &Params::struts},
    {"ribGaps", &Params::ribGaps},
    {"ribStyle", &Params::ribStyle},
    {"archSize", &Params::archSize},
    {"holeDensity", &Params::holeDensity},
    {"holeSize", &Params::holeSize},
    {"throughRatio", &Params::throughRatio},
    {"flowAngle", &Params::flowAngle},
    {"undercut", &Params::undercut},
    {"slabLen", &Params::slabLen},
    {"rubble", &Params::rubble},
    {"erosion", &Params::erosion},
    {"terrace", &Params::terrace},
    {"clearance", &Params::clearance},
    {"hang", &Params::hang},
    {"backOpen", &Params::backOpen},
}};

/// @brief The parameters one curve may set for the rock under it, overriding Params there: its arches,
/// legs, coves, holes and tiers, and the cave above it. Unset = the terrain's value.
/// @details The rock under a curve is the mass it owns: the coves at its cliffs, the arches and legs
/// in the columns where it is the lowest surface (they reach the ground under it). A curve that sets
/// any of these gets all of its coves, arches and legs from streams of its own (seeded from the seed,
/// its index and the feature), with the terrain's value for what it does not set - for the number of
/// arches, as many as the terrain put under it. The shared passes run exactly as if no curve set
/// anything (on a cavity grid with the shared coves) and only leave out what they put under such a
/// curve; its own features follow on the grid with the coves the layout keeps. So a terrain where no
/// curve sets anything stays exactly as it was, and changing one curve's values does not re-roll the
/// coves, arches and legs of the others (the tafoni and the talus, packed over the whole terrain from
/// one stream each, may move). `holes` takes no random draws: it scales how far from open space the
/// holes of the rock the curve owns may lie (holeReach), so it changes no cove, arch or leg. `tiers`
/// scales the depth of the benches of its tall walls (TIERS); every curve draws its tiers from a stream
/// of its own, set or not. `clearance`, `hang` and `backOpen` shape the gallery whose floor the curve
/// is - a cave of its own: a low passage under a hanging ceiling with a closed back wall, next to an open
/// arcade; such a gallery takes the openings of its back wall from a stream of its own, so changing its
/// values leaves those of the other galleries where they are. `dark` makes that gallery a closed cave
/// (Parts::caves) without changing its rock.
/// @code
///   std::vector<layout::CurveParams> own(curves.size());
///   own[1].arches = 0;   // the second curve stands on solid rock ...
///   own[1].legs = 0;
///   own[2].arches = 2;   // ... the third has two arches of its own
///   const layout::Layout L = layout::generate(curves, params, own);
/// @endcode
struct CurveParams {
    std::optional<double> arches{};   ///< number of large arches under the curve
    std::optional<double> archSize{}; ///< relative width of its arches
    std::optional<double> legs{};     ///< density of its legs (0 = none)
    std::optional<double> undercut{}; ///< strength of the coves at its cliffs (0 = none)
    /// Share of the holes in the rock it owns, 0..1: how far from open space they may lie as a share of
    /// HOLES (0 = solid rock, 1 = as everywhere else).
    std::optional<double> holes{};
    /// Depth of the benches of its walls higher than TIERS.minDrop, 0..2 x as TIERS draws them (0 = such
    /// a wall stays one cliff).
    std::optional<double> tiers{};
    std::optional<double> clearance{}; ///< height of the passage of the gallery it is the floor of
    std::optional<double> hang{};      ///< how far that gallery's ceiling hangs down
    std::optional<double> backOpen{};  ///< openness of that gallery's back wall (0 = closed)
    /// How far that gallery is a closed cave, 0..1 (0 = an open gallery, as everywhere else): dark rock
    /// behind its back wall and only the light its mouths and shafts let in (Parts::caves). It shapes no
    /// rock and takes no random draws.
    std::optional<double> dark{};
    bool operator==(const CurveParams&) const = default;
    /// @return Whether the curve sets a parameter of its coves, arches or legs (they become its own).
    bool openings() const {
        return arches || archSize || legs || undercut;
    }
    /// @return Whether the curve sets a parameter that shapes the gallery it is the floor of (not `dark`,
    /// which only lights it).
    bool cave() const {
        return clearance || hang || backOpen;
    }
    /// @return Whether the curve sets any parameter.
    bool any() const {
        return openings() || holes || tiers || cave() || dark;
    }
};
/// @brief Name and member of one curve parameter.
struct CurveParamField {
    std::string_view name; ///< Its name (in Params and PARAM_FIELDS, but for holes, tiers and dark).
    std::optional<double> CurveParams::* field; ///< The member holding it.
};
/// @brief Every curve parameter by name.
/// `holes`, `tiers` and `dark` are the only ones Params does not have.
inline constexpr std::array<CurveParamField, 10> CURVE_PARAM_FIELDS{{
    {"arches", &CurveParams::arches},
    {"archSize", &CurveParams::archSize},
    {"legs", &CurveParams::legs},
    {"undercut", &CurveParams::undercut},
    {"holes", &CurveParams::holes},
    {"tiers", &CurveParams::tiers},
    {"clearance", &CurveParams::clearance},
    {"hang", &CurveParams::hang},
    {"backOpen", &CurveParams::backOpen},
    {"dark", &CurveParams::dark},
}};

/// @brief Region of a world point (`Rock.layout.REGION`, same numeric codes).
enum class Region : std::uint8_t {
    Air = 0,   ///< air: background, openings, undercuts and the opening of an arch
    Front = 1, ///< front rock (tafoni are part of it; the geometry layer cuts them out separately)
    Back = 2,  ///< recessed gallery rock (back wall and ceiling band of a gallery)
    Block = 3, ///< talus block
    Arch = 4,  ///< inner surface of an arch (between its front and back opening)
};
/// @brief Kind of a cavity (`Rock.layout.VOID`, same numeric codes).
/// @note Not named `VOID` as in the reference: that is a macro of the Windows headers.
enum class VoidKind : std::uint8_t {
    Under = 0, ///< undercut (cove) below the cap at a cliff
    Arch = 1,  ///< large arch or leg opening reaching the ground
    Hole = 2,  ///< tafone
    Open = 3,  ///< opening in a gallery back wall
};

// ---------------------------------------------------------------- the layout
/// @brief A curve: the points of one walkable surface (`[[x, y], ...]` in the reference).
using Curve = std::vector<Point>;

/// @brief One cap slab: a gently tilted segment of the top face of a surface.
struct Plate {
    double xa{}, xb{};   ///< left / right end, world x
    double ya{}, yb{};   ///< top of the slab at xa / xb, world y (before the chamfers and the noise)
    double face{};       ///< height of the lit top face, 5..11 units (11..15 on a gallery floor)
    double slab{};       ///< thickness of the slab's top layer, 7..14 units
    double crack{};      ///< length of the crack at the slab's left joint, 8..34 units
    double chL{}, chR{}; ///< chamfer of the left / right top corner, units (0 = none)
    int si{};            ///< index of the owning surface in Layout::surfs
    int li{};            ///< index of the slab within Surface::plates
};

/// @brief A cliff of a surface: a steep part of its curve, or a free end.
struct Cliff {
    double xm{};            ///< x of the cliff face (the higher end of the steep part)
    double xFoot{};         ///< x of the lower end of the steep part (= xm at a free end)
    double yHigh{}, yLow{}; ///< top of the upper / lower level, world y
    bool highLeft{};        ///< the higher level lies on the left of the face
    bool end{};             ///< a free end of the surface (not a steep part of its curve)
    double yBot{};          ///< floor of the undercut: yLow - 3, or the ceiling of a gallery below
    bool galEnd{};          ///< the cliff is the end of a slab above a gallery (the overhang shapes it)
};

/// @brief A cavity: an ellipse with harmonic distortion (`makeVoid` in the reference).
/// @details Layout::voids holds the undercuts, arches, legs and tafoni; Layout::openings the openings
/// of the gallery back walls. The cove fields are only meaningful for VoidKind::Under.
struct Void {
    VoidKind kind{};
    double cx{}, cy{}; ///< centre, world units
    double rx{}, ry{}; ///< radii along the rotated axes
    double rot{};      ///< rotation, radians
    double ca{}, sa{}; ///< cos / sin of rot
    /// The hole goes through the rock (the background shows); false = a blind hole with a back wall.
    bool through{true};
    double s{0.8};     ///< scale of the back opening of the tunnel relative to the front one
    double ox{}, oy{}; ///< offset of the back opening, in local normalised coordinates
    double A2{}, B2{}, A3{}, B3{}, A4{}, B4{}; ///< harmonic distortion of the radius (see harmR)
    double amp{};                              ///< sum of the harmonic amplitudes
    double R{}; ///< bounding radius: every point of the cavity is closer than R to the centre
    /// @name Cove of an undercut (kind Under)
    /// u = distance behind the cliff face, v = height above the cove floor; see COVE.
    /// @{
    double xm{};    ///< x of the cliff face
    double yBot{};  ///< floor of the cove, world y
    double ext{};   ///< height of the cove
    double reach{}; ///< how far the cove reaches behind the face at its waist
    double tw{};    ///< height of the waist as a share of ext
    double U0{};    ///< reach at the floor
    double flare{}; ///< exponent of the stem's side between floor and waist
    /// The undercut only cuts above this y. NaN = no clip (`yClip == null` in the reference).
    double yClip{std::numeric_limits<double>::quiet_NaN()};
    double xClip{}; ///< x of the cliff face the undercut is clipped at
    /// Direction towards the higher side of the face, +1 or -1. 0 = no clip (`xDir == null`).
    double xDir{};
    double foot{}; ///< distance from the face to the lower end of the steep part
    double cap{};  ///< depth below the top of the owning surface that the undercut leaves (the cap)
    int si{-1};    ///< surface whose cliff the undercut belongs to
    /// @}
    int gi{-1}; ///< for kind Open: index of the gallery the opening belongs to
};

/// @brief A talus block: a convex hexagon (chamfered top corners, slightly inset bottom corners).
struct Block {
    double xl{}, xr{};   ///< left / right end, world x
    double yb{};         ///< bottom, world y
    double yTL{}, yTR{}; ///< top at the left / right end, world y
    /// The six edges of the outline, four numbers each: `[dx, dy, x, y]` = direction and start point.
    /// Order: bottom left, left chamfer, top, right chamfer, right side, bottom.
    std::array<double, 24> edges{};
    double minx{}, maxx{}, miny{}, maxy{}; ///< bounding box
    double face{};                         ///< height of the lit top face, 2.5..6.5 units
    double nx{}, ny{};                     ///< tilt of the front face's normal (shading variety)
    double tilt{};                         ///< slope of the top, (yTR - yTL) / width
    double alb{};                          ///< brightness factor, 0.9..1.1
    double layer{};                        ///< 0..1: how far in front of the other blocks it lies
};

/// @brief A gallery: the passage between a surface (its floor) and the levels above it.
struct Gallery {
    int si{};                     ///< index of the floor surface
    int ga{}, gb{};               ///< first / last column (world x) of the gallery
    bool leftOpen{}, rightOpen{}; ///< the slab above ends at that side (an overhang, not a closed cave)
    double Rl{}, Rr{};            ///< length of the overhang at the left / right end
    int runs{};                   ///< number of runs of columns with the same upper level
    int runL{}, runR{};           ///< number of columns of the first / last run
};

/// @brief A curve end that was snapped to another curve (a ramp between levels).
struct Join {
    int a{};    ///< index of the curve whose end was joined
    int b{};    ///< index of the curve it was joined to
    double x{}; ///< x of the joined end
    int dir{};  ///< +1 = the left end of a (the curve runs right from x), -1 = the right end
};

/// @brief The end of an upper level's slab above a gallery.
struct SlabEnd {
    int x{};    ///< column of the end
    int side{}; ///< -1 = left end, +1 = right end
    double R{}; ///< length over which the gallery ceiling rises towards the cap
};

/// @brief One walkable surface (one input curve) with its per-column data.
/// @details All per-column arrays have Layout::NX elements (index = integer world x) unless noted.
struct Surface {
    int si{}; ///< index in Layout::surfs
    /// Index of its curve in the list given to generate (a curve that was too short is not a surface, so
    /// this is not `si`). Bookkeeping for what is looked up per curve, such as its persistent identity
    /// (BuildOptions::surfaceIds); no decision of the layout reads it.
    int inputIndex{};
    double x0{}, x1{}; ///< first / last x of the curve (with the benches of a tiered free end)
    int xi0{}, xi1{};  ///< first / last integer column inside [x0, x1]
    double seed{};     ///< Layout::seed
    /// The cap slabs, left to right. The same slabs are in Layout::plates at plateBase + li (the
    /// reference shares the objects; here Layout::plates holds copies made at the end of generate).
    std::vector<Plate> plates;
    std::vector<std::int32_t> plateIdx; ///< per column: index of the slab covering it (Int32Array)
    int plateBase{};                    ///< index of the first slab in Layout::plates
    std::vector<float> topC; ///< per column: the curve with its tiers, at most the ground (Float32Array)
    /// Per column: the "flattened" curve - steep parts lowered to their lower level (Float32Array).
    std::vector<float> topF;
    std::vector<Cliff> cliffs; ///< steep parts first (left to right), then the free ends
    /// Per column, NX + 1 elements: ceiling of the gallery above this surface, NaN = none
    /// (Float32Array). Empty when the surface has no gallery (`null` in the reference).
    std::vector<float> ceil;
    bool hasGal{}; ///< the surface is the floor of at least one gallery
    /// Per column: flattened top of the nearest surface above (more than JOIN higher), NaN = none
    /// (Float32Array).
    std::vector<float> above;
    std::vector<std::int16_t> aboveId; ///< per column: index of that surface, -1 = none (Int16Array)
    std::vector<std::uint8_t> ramp;    ///< per column: 1 = part of a ramp between two joined curves
    /// Per column, NX + 1 elements: index of the gallery in Layout::galleries, -1 = none (Int16Array).
    std::vector<std::int16_t> galId;
    /// Per column: flattened top of the nearest surface below, NaN = none (Float32Array).
    std::vector<float> belowTop;
    std::vector<std::int16_t> belowId; ///< per column: index of that surface, -1 = none (Int16Array)
    /// Per column: bedding datum = offset of the smoothed slab top from the slab top, within
    /// +-BEDDING.dev (Float32Array).
    std::vector<float> bedOff;
    /// Ends of this level's slab above galleries. Stays empty when the layout has one surface.
    std::vector<SlabEnd> ends;
    CurveParams own; ///< the parameters its curve sets for the rock under it
};

/// @brief A window of 1-unit samples around a group of eroded cells (crumbs and fills of the erosion).
struct ErodeWindow {
    double x0{}, y0{};              ///< world position of sample (0, 0)
    int w{}, h{};                   ///< number of samples
    std::vector<std::uint8_t> mask; ///< w * h flags, row by row
};

/// @brief Data of the differential erosion (step 11): a grid with spacing `g` over the rock.
/// @details Node (i, j) lies at (x0 + i * g, y0 + j * g); arrays are row by row, nx * ny elements.
struct Erode {
    double x0{}, y0{}; ///< world position of node (0, 0)
    double g{};        ///< grid spacing (ERODE.grid)
    int nx{}, ny{};
    std::vector<float> dL, dR; ///< distance to open space on the left / right (Float32Array)
    /// The least rock below on the way from the left / right face (Float32Array).
    std::vector<float> fL, fR;
    double amount{};                   ///< Params::erosion
    std::vector<std::uint8_t> protect; ///< 1 = kept to hold rock that would otherwise float
    std::vector<std::uint8_t> fallen;  ///< 1 = part of a small piece the erosion cut off: air
    std::vector<ErodeWindow> crumbs;   ///< crumbs below the grid's resolution: mask = air
    std::vector<ErodeWindow> fills;    ///< closed air pockets: mask = not eroded (filled back)
};

/// @brief Counters of what was generated.
struct Stats {
    int arches{}, legs{}, holes{}, through{}, blind{}, undercuts{}, blocks{}, levels{}, galleries{},
        openings{};
};

/// @brief The set of beds at a bedding depth (the result of setAt).
struct BedSet {
    int j{};         ///< index of the set, 0 = the first one below the cap band
    double v{};      ///< position within the set: 0 at its top .. 1 at its bottom
    double H{};      ///< height of the set, units
    double shelfV{}; ///< the hard shelf is the part with v < shelfV
};

/// @brief The layout: everything `generate` computes (`L` in the reference).
struct Layout {
    double W{}, H{}, G{}; ///< world width, height and the y of the ground line
    Params P;             ///< the parameters it was generated with
    double seed{};        ///< `(P.seed | 0) >>> 0`: an unsigned 32-bit integer value
    /// Horizontal extent of all surfaces. +infinity / -infinity when there is no surface.
    double x0{std::numeric_limits<double>::infinity()}, x1{-std::numeric_limits<double>::infinity()};
    std::vector<Surface> surfs; ///< the walkable surfaces, in the order of the input curves
    std::vector<Plate> plates;  ///< the cap slabs of all surfaces (surface by surface, left to right)
    /// Cavities of the front rock: undercuts first, then arches and legs, then tafoni.
    std::vector<Void> voids;
    std::vector<Block> blocks;  ///< talus blocks
    std::vector<Void> openings; ///< openings of the gallery back walls (kind Open, `gi` set)
    std::vector<Gallery> galleries;
    std::vector<Cliff> cliffs; ///< the cliffs of all surfaces (copies of Surface::cliffs)
    std::vector<Join> joins;   ///< curve ends that were snapped to another curve
    /// The curves after clamping, sorting and joining, rounded to 0.01: `source.curves` of the
    /// terrain description. Curves that are too short are left out. The surfaces follow them with the
    /// staircases of their tall walls (TIERS), which are not in them.
    std::vector<Curve> curves;
    Stats stats;
    int NX{}; ///< number of columns of the per-column arrays: ceil(W) + 2
    /// Per column: cos / sin of the flow direction, which follows the general slope of the envelope
    /// (Float32Array).
    std::vector<float> flowCos, flowSin;
    double warpA{5}; ///< amplitude of the domain warp of cavity outlines, units
    int BK{32};      ///< width of a bucket of the spatial indices, units
    int NB{};        ///< number of buckets
    /// Per bucket: indices into voids / blocks / openings of the elements that reach into it.
    std::vector<std::vector<int>> voidBk, blockBk, openBk;
    std::vector<std::vector<int>> colList; ///< per column: indices of the surfaces covering it
    std::vector<float> topC; ///< per column: highest surface (envelope), ground if none (Float32Array)
    /// Per column: lowest surface - the mass that reaches the ground (Float32Array).
    std::vector<float> lowTop;
    /// Top of the highest talus block, +infinity when there are none.
    double blockMinY{std::numeric_limits<double>::infinity()};
    double minTop{}; ///< no rock lies above this y (highest slab - 4, highest block - 2)
    /// Differential erosion; empty when Params::erosion is 0 or there is no surface.
    std::optional<Erode> erode;
};

// ---------------------------------------------------------------- API
/// @brief Generate the layout of a terrain.
/// @param curves The walkable surfaces. Points need not be sorted; non-finite points are dropped,
/// curves shorter than 8 units or with fewer than two points are ignored.
/// @param params Generator parameters; `params.seed` selects the terrain.
/// @param own Per curve, in the order of `curves`: the parameters it sets for the rock under it
/// (CurveParams). May be shorter than `curves` (the rest set nothing).
Layout generate(const std::vector<Curve>& curves, const Params& params = {},
                std::span<const CurveParams> own = {});

/// @return The region of the world point (x, y).
Region regionAt(const Layout& L, double x, double y);
/// @brief Regions (and optionally depths) of many points of one column; the surface stack is
/// evaluated once.
/// @param ys The y of every point.
/// @param out Receives one code per point; at least `ys.size()` elements.
/// @param depths If not empty: depth below the top of the owning surface for Front points, NaN
/// otherwise.
/// @param bdepths If not empty: bedding depth (below the smooth bedding datum, see BEDDING) for Front
/// points, NaN otherwise.
void regionColumn(const Layout& L, double x, std::span<const double> ys, std::span<Region> out,
                  std::span<double> depths = {}, std::span<double> bdepths = {});
/// @return Depth below the top of the owning slab for Front points, NaN otherwise.
/// @param out If not null, receives the bedding depth (NaN if the point is not Front); `out[0]` of
/// the reference.
double depthAt(const Layout& L, double x, double y, double* out = nullptr);
/// @brief The set of beds at a bedding depth below the owning surface.
/// @return Empty when `depth` is NaN (`null` in the reference).
std::optional<BedSet> setAt(const Layout& L, double x, double depth);
/// @brief Radius of an ellipse with harmonic distortion, relative to the plain ellipse.
/// @param c,s cos / sin of the angle in the cavity's local normalised coordinates.
double harmR(const Void& e, double c, double s);
/// @return How far from open space a hole at (x, y) may lie (HOLES): `near`, or more in a swarm; times
/// the share of holes of the curve that owns the rock there (CurveParams::holes), negative at 0.
double holeReach(const Layout& L, double x, double y, double near);
/// @return The surface whose rock (x, y) is: the one above it whose mass reaches down there, for a point
/// in a gallery the level above it, for a point above every level the highest one; -1 where no surface
/// covers x.
int ownerAt(const Layout& L, double x, double y);
/// @return The floor surface of the gallery (x, y) lies in - its passage or its back wall; -1 for a point
/// in no gallery.
int galleryFloorAt(const Layout& L, double x, double y);
} // namespace prkos::terrain::layout
