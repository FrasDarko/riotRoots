/// @file
/// @brief The terrain description: what the generator produces and every renderer and the game consume.
/// @details Port of the data side of `src/terrain.js` of the reference (`Rock.terrain`): the
/// description object (format `rockgen-terrain`, version 3), its JSON form and the collider.
///
/// The description is plain data in WORLD UNITS (x to the right, **y downwards**), independent of
/// resolution and of appearance. The rock is described as 2.5D PARTS: prisms with a front polygon at
/// a depth z, extruded backwards by a thickness. DEPTH grows away from the viewer (smaller = closer).
/// Next to the parts it carries the collision outline and the walkable lines computed from it.
/// `scene.hpp` turns the parts into a depth-sorted list of prisms for a renderer.
///
/// Rings follow the conventions of `core.hpp`: flat coordinates, the solid to the right of the
/// walking direction, even-odd fill.
///
/// The legacy sections `layers` and `sprites` of the reference (flat data for its old textured view)
/// are not part of this model: reading ignores them, writing omits them.
///
/// @code
///   using namespace prkos::terrain;
///   Description terrain = fromJson(text);          // JSON or JSONC; throws std::runtime_error
///
///   Collider collider(terrain);                    // build once, query as often as needed
///   bool blocked = collider.solid(x, y);
///
///   for (const Polyline& line : terrain.walkable.lines) {
///       // line = [x0, y0, x1, y1, ...] from left to right: where a character can stand
///   }
///   std::string saved = toJson(terrain);           // the text JSON.stringify gives in the reference
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::terrain {
/// @brief An open line as flat coordinates `[x0, y0, x1, y1, ...]`.
using Polyline = std::vector<double>;

/// @brief Oblique 2.5D projection shared by all parts.
/// @details A point of a part at depth d is drawn shifted by `(px * d, -py * d)` relative to its
/// front polygon, so a prism of thickness t shows its top face as a band `t * py` high above every
/// upward-facing edge (the rock is seen slightly from above).
struct Projection {
    double px{0};   ///< Shift in x per unit of depth.
    double py{0.4}; ///< Shift upwards (towards smaller y) per unit of depth.
};

/// @name Fixed 2.5D constants of the description
/// The constants at the top of `terrain.js` (see ARCHITECTURE.md of the reference, section 4). The
/// generator writes them into every description; a default-constructed Description carries them too.
/// @{
/// @brief `z` (front depth), `depth` (thickness) and `relief` (rounding radius) of a fixed part.
struct PartConstants {
    double z, depth, relief;
};
/// A point at depth d is drawn shifted by `(px * d, -py * d)`.
inline constexpr Projection PROJECTION{0, 0.4};
/// Front rock below the cap (the walkable plates overhang it by about 10); relief: the ribs as tubes.
inline constexpr PartConstants BODY{-30, 60, 22};
/// Gallery back walls (just behind the body).
inline constexpr PartConstants RECESS{32, 30, 8};
/// @brief View tunnels of the through gaps between ribs: `steps` rim steps per gap (0 = cut straight).
/// @details Used when the description is built: a through gap gets a `rim` that moves it along the
/// projection step by step, so the whole gap is see-through (see Hole::rim).
struct TunnelConstants {
    int steps;
};
inline constexpr TunnelConstants TUNNEL{4};
/// @}

/// @brief World bounds in world units. The world can be arbitrarily large.
struct World {
    double width{};  ///< World width.
    double height{}; ///< World height.
    double ground{}; ///< y of the ground line: everything below it is solid ground (also for collision).
};

/// @brief One generator parameter: a member of `source.params`.
struct Param {
    std::string name; ///< Name as in `Rock.layout.DEFAULTS` of the reference (`capThick`, `flowAngle`, ...).
    double value{};
};

/// @brief The input the terrain was generated from.
/// @details The same input (and generator version) gives the same terrain.
struct Source {
    /// Random seed as the layout uses it: the `seed` parameter converted to an unsigned 32-bit integer.
    std::uint32_t seed{};
    /// Drawn walkable surfaces: per curve its points from left to right (written as `[x, y]` pairs,
    /// rounded to two decimals by the layout). A curve above another one creates a gallery; a curve end
    /// closer than 26 units to another curve is joined to it (a ramp).
    std::vector<std::vector<Point>> curves;
    /// Generator parameters in the order of the reference object: the layout's parameters (its
    /// defaults overlaid with the caller's) without `width`, `height` and `ground`, which are in World.
    /// Kept as name / number pairs so that the description does not depend on the layout's parameter
    /// type and any set of parameters survives reading and writing unchanged.
    std::vector<Param> params;
    /// The parameters each curve sets for the rock under it (layout::CurveParams), one list per curve of
    /// `curves`, in the order of layout::CURVE_PARAM_FIELDS. Empty when no curve sets any: the JSON
    /// member `curveParams` is then left out.
    std::vector<std::vector<Param>> curveParams;

    /// @return The value of the parameter `name`, or nothing when the description does not carry it.
    std::optional<double> param(std::string_view name) const;
};

/// @brief One terrace of a stepped hole (see Hole::rim).
struct RimStep {
    Ring ring;      ///< Outline of the step; reversed like every hole ring (the solid lies outside).
    double depth{}; ///< Depth below the part's front face of the terrace (floor) inside this outline.
};

/// @brief What a hole is.
enum class HoleKind {
    Hole,  ///< `"hole"`: a tafone, a window, a gap between ribs.
    Groove ///< `"groove"`: a shallow slit between the ribs of the eroded lattice.
};

/// @brief What a decorative opening of the body is in the OchreV1 look: see-through, or a blind cavity of
/// one of three classes of depth (the depths are in Hole::depth).
enum class CavityKind : std::uint8_t {
    Through, ///< See-through: the background shows in it. Hole::through is set, Hole::depth is empty.
    Recess,  ///< A blind cavity 2.4 to 7.2 units deep.
    Shallow, ///< A blind cavity 7.2 to 19.2 units deep.
    Deep     ///< A blind cavity 19.2 to 48 units deep.
};

/// @brief The identity and the class of an opening of the OchreV1 look.
/// @details The identity is the candidate cell the opening was grown in, named by its global lattice
/// indices, and the opening's index among the rings of that cell (sorted by centroid, x then y). It does
/// not depend on how many openings there are, on the resolution, on the piece or on a preview or a full
/// build, so a candidate can be followed while the density or the see-through share changes.
struct Cavity {
    CavityKind kind{CavityKind::Through};
    std::int32_t cellI{}, cellJ{}; ///< The candidate cell's global lattice indices.
    std::uint32_t ring{};          ///< Index of this opening among the rings of its cell.

    bool operator==(const Cavity&) const = default;
};

/// @brief A cut out of the body or the recess.
/// @details JSON members in this order: `kind, through, depth, ring, rim?, cavity?`.
struct Hole {
    HoleKind kind{HoleKind::Hole};
    /// See-through: cut through the front and the back face. Otherwise a blind recess cut `depth` deep
    /// with a flat floor.
    bool through{};
    /// Cut depth. Empty is the reference's `null`: the generator writes it for through holes of the
    /// body, which are cut through the whole part whatever its thickness.
    std::optional<double> depth;
    /// The core of the hole (its window). Reversed: the solid lies outside.
    Ring ring;
    /// The terraces of a stepped funnel, outermost first: `rim[0].ring` is the outline on the front
    /// face, every terrace is a floor at its depth around the next ring, and `ring` is the innermost
    /// one. A through gap between ribs has one too: its view tunnel, the gap moved along the projection
    /// step by step. Optional member: a hole without terraces can carry no `rim` (empty optional) or an
    /// empty one (`"rim":[]`); the two mean the same and are told apart only to write them back as read.
    std::optional<std::vector<RimStep>> rim;
    /// OchreV1 only (Description::visual.version 2): which candidate this opening grew in and what class
    /// it is. `depth` stays the physical depth of a blind cavity in units and is empty for a see-through
    /// opening, whatever an older funnel wrote. Empty in the Legacy look.
    std::optional<Cavity> cavity;
};

/// @brief A part of one thickness with holes cut out of it: the body and the recess.
/// @details JSON members in this order: `z, depth, relief, (ribAngle,) rings, holes`.
struct HoledPart {
    double z{};     ///< Depth of the front face.
    double depth{}; ///< Thickness: the back face lies at `z + depth`.
    /// Radius in world units of the rounding of the FRONT face towards its own edges: at a distance
    /// d < relief from an edge of its own polygon the face bulges towards the viewer by
    /// `H * sqrt(1 - (1 - d / relief)^2)`, H = min(relief, 12) (a quarter circle, elliptical for wide
    /// roundings). Between holes this gives rounded ribs, on plates a bevelled edge. Shading only.
    double relief{};
    /// Closed rings, even-odd fill (a ring inside a ring is a hole). The solid lies to the RIGHT of the
    /// walking direction (y down), so the outward normal of an edge is `(dy, -dx)`.
    Rings rings;
    std::vector<Hole> holes; ///< Cut out of the part; see Hole.
};

/// @brief The front rock below the cap band: the mass of the formation.
struct Body : HoledPart {
    /// Mean direction of the ribs and grooves in degrees (screen space, y down; negative = rising to the
    /// right), used by materials to orient their streaks. Written between `relief` and `rings`. The
    /// default is what the scene assumes for a description that does not say.
    double ribAngle{-50};
};

/// @brief What a bed is.
enum class BedKind {
    Shelf,  ///< `"shelf"`: the hard bed at the top of a set (a tier).
    Foreset ///< `"foreset"`: an inclined bed that stands out as a rib.
};

/// @brief A hard bed of the body (cross-bedded sandstone): a thin prism in front of it.
/// @details Visual only (not in the collision). The list is empty unless the generator is asked for
/// strata. JSON members in this order: `kind, z, depth, relief, rings`.
struct Bed {
    BedKind kind{BedKind::Shelf};
    double z{};      ///< Depth of its front face: the body's z less the protrusion.
    double depth{};  ///< Thickness: the protrusion.
    double relief{}; ///< Rounding radius of the front edges (see HoledPart::relief).
    Rings rings;     ///< Even-odd outline, cut by the body's holes.
};

/// @brief What a plate is.
enum class PlateKind {
    Cap,       ///< `"cap"`: a walkable plate; the drawn curve runs through the middle of its top face.
    CapLow,    ///< `"capLow"`: a lower cap layer (protruding or recessed).
    CapRaised, ///< `"capRaised"`: a slab on the back half of a walkable plate, behind the walk line.
    Talus,     ///< `"talus"`: a block at the base.
    /// `"bodyPlate"`: a large flake laid over the body, or the fill behind a joint of the OchreV1 cap
    /// (plates::OchreCapTable); drawn as the body.
    BodyPlate,
    Ground ///< `"ground"`: a paving slab of the ground strip; drawn as the talus, behind the body.
};

/// @brief A plate: a cap slab on a walkable surface, a talus block, a flake on the body, a ground slab.
/// @details Plates are what is drawn; the collision is the layout's outline. `capRaised`, `bodyPlate`
/// and `ground` plates are decoration that the collision does not know. JSON members in this order:
/// `kind, z, depth, relief, ring, normal, topY, surf, sortZ?, shear?, holes?`.
struct Plate {
    PlateKind kind{PlateKind::Cap};
    double z{};      ///< Depth of the front face (negative = in front of the body).
    double depth{};  ///< Thickness; the visible top face is `depth * projection.py` high.
    double relief{}; ///< Rounding radius of the front edges (see HoledPart::relief).
    Ring ring;       ///< The front polygon.
    /// Normal of the front face `[nx, ny, nz]`, nz > 0 towards the viewer; rounded to three decimals.
    std::array<double, 3> normal{0, 0, 1};
    double topY{}; ///< Smallest y of the ring.
    int surf{-1};  ///< Index of the source curve; -1 for talus, ground and body plates but the cap's fills.
    /// Depth used for the draw order instead of z (a raised plate lies on the top face of a nearer one).
    std::optional<double> sortZ;
    /// `[xa, ka, xb, kb]`: the back outline is the ring with x shifted by
    /// `k(x) = ka + (kb - ka) * clamp((x - xa) / (xb - xa), 0, 1)`, linear in depth: cracks run
    /// diagonally across the top face and broken ends recede.
    std::optional<std::array<double, 4>> shear;
    /// Rings cut out of the front polygon (body plates around the openings of the body): reversed,
    /// even-odd, with walls like the outline. Optional member: written only when not empty.
    Rings holes;
};

/// @brief A gallery its floor curve made a closed cave (layout::CurveParams::dark).
/// @details JSON members in this order: `amount, rings`.
struct Cave {
    double amount{}; ///< How far it is a cave, 0..1: the floor curve's `dark`.
    /// Its outline: the part of the gallery's back wall (Parts::recess) that belongs to it, even-odd.
    Rings rings;
};

/// @brief A patch of the OchreV1 look where the old coat of the body has peeled off (plates::body).
/// @details It lies on the body's front face and is no part of any prism: the painter shows the lighter warm
/// layer under the coat inside `ring`, without its old paint, a narrow shadow along the edge the coat still
/// stands at (the side `lip` points to) and the opposite edge blending into the coat. The identity is the
/// candidate cell it was grown in (plates::OchrePeelTable), as for the openings (Cavity). JSON members in
/// this order: `ring, lip, cell`.
struct Peel {
    Ring ring; ///< The outline on the body's front face: clockwise on screen, the peeled rock on the right.
    double lip{}; ///< Direction from the patch towards its sharp edge, degrees on screen (y down): -90 is up.
    std::int32_t cellI{}, cellJ{}; ///< The candidate cell's global lattice indices.

    bool operator==(const Peel&) const = default;
};

/// @brief The 2.5D parts of the rock.
/// @details Every part is a prism: front polygon(s) in screen space at depth z, extruded backwards
/// by its thickness. Draw order: farther parts (larger z) first. Lighting is computed from the
/// geometry (face normals, cast shadows, ambient occlusion), never baked into textures.
struct Parts {
    /// Front rock below the cap band.
    Body body{{BODY.z, BODY.depth, BODY.relief, {}, {}}, -50};
    /// Recessed gallery back walls (behind the body), seen through the gallery openings.
    HoledPart recess{RECESS.z, RECESS.depth, RECESS.relief, {}, {}};
    std::vector<Bed> beds;     ///< Hard beds of the body, in front of it.
    std::vector<Plate> plates; ///< Cap slabs, talus blocks, body plates and the ground strip.
    /// The galleries that are closed caves: the scene puts dark rock behind their back walls and lights
    /// them through their mouths and shafts only. Empty when no curve sets `dark`: the JSON member `caves`
    /// is then left out.
    std::vector<Cave> caves;
    /// OchreV1: the patches of the body where its old coat has peeled off. Empty in the Legacy look (the
    /// JSON member `peels` is then left out).
    std::vector<Peel> peels;
};

/// @brief Collision for the game.
struct Collision {
    /// Rings of the solid area, even-odd, same rules as the parts. Passable: galleries, arches,
    /// undercuts. Solid: front rock, tafoni, blocks and the ground below `world.ground`.
    Rings rings;
};

/// @brief Walkable surfaces computed from the collision outline (for AI, spawn points, level checks).
struct Walkable {
    double headroom{46};         ///< Minimum free space above an edge (character height) for it to count.
    double maxStep{14};          ///< Risers up to this height between walkable pieces are bridged.
    std::vector<Polyline> lines; ///< Polylines `[x0, y0, x1, y1, ...]` from left to right.
};

/// @brief What the visual procedure left in the description (see visual.hpp).
/// @details Version 1 (the Legacy look) leaves nothing: the member is default constructed, and it is not
/// written to JSON. For OchreV1 it ties the terrain to the level's world, so that a painter samples the
/// same noise the generator did, in whatever piece and tile it works.
struct VisualInfo {
    std::uint32_t version{legacyVisualVersion};
    /// What built it: the members that decide what is built (VisualParamsV2::forBuild).
    VisualParamsV2 params = legacyVisual();
    /// The level's metres of the world's top left corner. A piece's description has its box's corner; after
    /// the merge the level sets the corner of the whole extent.
    std::array<double, 2> originM{};
    /// The persistent identity of every curve of `source.curves`, in that order (BuildOptions::surfaceIds).
    std::vector<std::uint64_t> surfaceIds;

    bool operator==(const VisualInfo&) const = default;
};

/// @brief The complete terrain description.
/// @details JSON members in this order: `format, version, world, source, projection, parts,
/// collision, walkable`, then `visual` when the look is not Legacy; `parts` holds `body, recess, beds,
/// plates`, then `caves` and `peels` when there are any.
struct Description {
    static constexpr std::string_view format = "rockgen-terrain"; ///< Format tag.
    static constexpr int version = 3;                             ///< Incremented on incompatible changes.

    World world;
    Source source;
    Projection projection;
    Parts parts;
    Collision collision;
    Walkable walkable;
    VisualInfo visual;
};

/// @name Names of the kinds as the format writes them
/// @{
std::string_view name(HoleKind kind);
std::string_view name(CavityKind kind);
std::string_view name(BedKind kind);
std::string_view name(PlateKind kind);
/// @}

/// @brief Write a description as compact JSON.
/// @return The text `JSON.stringify(terrain)` gives in the reference for the same terrain, with its
/// `layers` and `sprites` members left out: same member order, numbers in ECMAScript's form.
std::string toJson(const Description& terrain);

/// @brief Read a description from JSON or JSONC (JSON with `//` and `/* */` comments).
/// @details Unknown members are ignored, and so are the legacy `layers` and `sprites`. Every member
/// that the generator always writes must be present; optional are `rim` of a hole, `sortZ`, `shear`
/// and `holes` of a plate, `ribAngle` of the body (default -50), `parts.beds`, `parts.caves` and
/// `parts.peels`. The `depth` of a hole may be `null`.
/// @throws std::runtime_error naming the member, when the text is not JSON, the format tag or the
/// version is not the one this reader understands, or a member is missing or of the wrong type.
Description fromJson(std::string_view json);

/// @brief Point queries against the collision of a terrain: is (x, y) inside solid rock?
/// @details Port of `Rock.terrain.collider`. An even-odd point-in-polygon test on `collision.rings`,
/// accelerated by a grid: for every grid corner the inside state is precomputed (scanline crossings),
/// and a query only counts the crossings of the short segment from its cell corner to the point with
/// the edges touching that cell. The corners are nudged off the lattice so that they never sit on a
/// vertex. Pure and immutable after construction: `solid` may be called from several threads.
///
/// The collider copies what it needs: the description may be changed or destroyed afterwards.
class Collider {
public:
    /// @param terrain Its `world` size and `collision.rings` are used.
    /// @param cell Size of a grid cell in world units (`opts.cell` of the reference; 0 means 16).
    explicit Collider(const Description& terrain, double cell = 16);

    /// @return Whether (x, y) is solid. Also true outside the world horizontally and below its bottom;
    /// false above its top.
    bool solid(double x, double y) const;

private:
    bool cross(double ax, double ay, double bx, double by, std::uint32_t e) const;

    double C{}, W{}, H{};  ///< Cell size, world width and height.
    int nx{}, ny{};        ///< Number of grid corners per row and per column; 0 without a grid.
    std::vector<double> E; ///< The edges of all rings: `x0, y0, x1, y1` each.
    /// Per cell the edges touching it: cell k owns `cellEdges[cellStart[k] .. cellStart[k + 1])`.
    std::vector<std::uint32_t> cellStart, cellEdges;
    std::vector<std::uint8_t> corner; ///< Per grid corner: 1 when it lies inside the solid.
};
} // namespace prkos::terrain
