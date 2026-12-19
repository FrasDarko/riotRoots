/// @file
/// @brief Supports under platforms, as pure geometry: the layout of a bridge, a cantilever and a branching
/// column as a planar graph of ribs, the one outline that graph casts, and the rounded front face of that
/// outline in depth (profile E). The generator (generate()) chooses and places them; these functions are
/// what it uses, open to tests and tools.
/// @details Metres, +X right, +Y down; depths are metres behind the gameplay plane.
///
/// A support is a graph: nodes (anchors on rock or walls, forks, bends, contacts with a slab) and ribs
/// between them, each rib as wide as it is drawn. Three layouts share it:
///
/// - **bridgeGraph**: one free span between two cliffs. On each side two short ribs leave the cliff above
///   the root of the main arch, which runs from the lower anchor and merges into the slab tangentially;
///   the two sides are joined along the underside of the slab. Each side keeps two closed openings.
/// - **cantileverGraph**: a slab reaching out from a cliff or a wall, the same ribs on one side, its end
///   left free.
/// - **treeGraph**: a column whose crown forks, group by group, towards the stretches of slab it carries,
///   and opens one rounded window under each. On the ground its foot spreads in two ribs that the ground
///   buries; on the top of a slab, a deck or a roof (StandingSurface) it has no such ribs: the trunk widens
///   into the surface and ends there (SupportFoot).
///
/// Every layout is drawn in a local frame: x along the slab from the anchor (the cliff's edge at the
/// underside of the slab), y square to it, downwards. A caller maps the nodes into the level.
///
/// supportOutline casts any such graph into rings: at every node the space between two neighbouring ribs is
/// closed by one cubic curve (sharp sectors with a long, soft curve, the outer side of a bend with a short
/// one), a free end by a round cap, a foot by its two flanks running out into the surface it stands on, and
/// the straight stretches between. supportSurface gives the outline
/// its depth: the half thickness grows from nothing at the rim with the distance field of the whole outline
/// (one field for the whole tree, so a fork swells without a ridge), and near the slab the support bends
/// towards the viewer (the C bend), so that it seems to grow out of the slab. Where it is joined to its slab
/// or to the building it is seated in, what that hides is left out, and round each joint the two are
/// blended in depth as one cast (a local smooth union), so that light runs over the joint without a seam.
///
/// @code
///   using namespace prkos::buildings;
///   const Cliff straight{15, [](double) { return 0.; }};          // a vertical cliff, anchor 15 m down
///   SupportGraph bridge = bridgeGraph(96, straight, {10, straight.face}, .36);
///   std::vector<prkos::Ring> outline = supportOutline(bridge);     // the outer ring, then 4 openings
///
///   // A column under a slab from x = 0 to 20, standing 0.3 m from the right end of a deck 6 m below it:
///   const SupportArea carried{0, 20, .32};
///   const StandingSurface deck{{{2, 6}, {10.3, 6}}};               // free as far as its end at x = 10.3
///   auto column = treeGraph({10, 6}, deck, {&carried, 1}, .36);    // the foot moved in from the end
///   if (column) {
///       outline = supportOutline(*column);                         // nothing of it beyond x = 10.3
///   }
///
///   SurfaceSettings depth;                                         // for a slab 3.8 m deep
///   depth.cellM = .06;
///   auto triangles = supportSurface(outline, depth, {});           // three vertices per triangle
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <array>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace prkos::buildings {
/// @brief One rib of a support: a straight piece of its centre line, as wide as `widthM`.
struct SupportEdge {
    size_t from{}, to{}; ///< Into SupportGraph::nodes.
    double widthM{};     ///< The full width across it, in the level's plane.
    bool operator==(const SupportEdge&) const = default;
};
/// @brief The end of a rib that stands on the top of what holds it (a slab, a deck, a roof): a contact, not
/// a free end. It gets no cap: the rib widens into the surface, and its outline closes inside what it
/// stands on, where that hides it.
struct SupportFoot {
    size_t node{}; ///< Into SupportGraph::nodes: on the surface, the end of one rib.
    /// The stretch of the surface the foot covers, left to right through the node: from where its left
    /// flank lands on the surface to where its right flank does. A flank has the length the stretch leaves
    /// beyond the rib's own footprint; none where the stretch ends at the footprint.
    std::vector<WorldPoint> surface;
    double sinkM{}; ///< How far below the surface the outline closes: less than what it stands on is thick.
    bool operator==(const SupportFoot&) const = default;
};
/// @brief The centre lines of a support.
struct SupportGraph {
    std::vector<WorldPoint> nodes;
    std::vector<SupportEdge> edges;
    /// The nodes that lie on the slab (the contacts), in the order of `nodes`: what is drawn on the slab's
    /// real underside once the graph is placed, and where a rib that comes up to the slab bends (the C bend).
    std::vector<size_t> contacts;
    std::vector<SupportFoot> feet{}; ///< The rib ends that stand on a surface, in the order of `nodes`.
    bool operator==(const SupportGraph&) const = default;
};

/// @brief The side of a span a support is anchored to: a cliff, or the outer face of a wall.
struct Cliff {
    double heightM{}; ///< How deep below the slab the lower anchor lies (H).
    /// Where the face lies at a depth below the slab: its local x, from the edge where the slab leaves it
    /// (0 at depth 0), positive towards the span. A vertical cliff gives 0 everywhere.
    std::function<double(double)> face;
};
/// @brief The graph of a bridge over a free span between two cliffs, in the frame of the left one.
/// @details On each side, x measured from its cliff towards the middle (the right side mirrored), y below
/// the slab, H its Cliff::heightM: the lower anchor A on the face at H, the upper anchor B on the face at
/// 0.55 H, the span's end C at the cliff's edge, a short rib's contact D at 13/96 of the span, the main
/// rib's contact E at 0.37 of the span (further on the deeper side: × (H / mean H)^0.35), the bend F of
/// the main arch at (15/96 of the span, 0.4 H) and the end G in the rock at 1.2 H, one rib width behind
/// the face. Ribs G–A–B–C, C–D–E, B–D and A–F–E on each side, and E–E along the slab. Their widths are
/// those of a span of 96 m with anchors 15 and 10 m down, by how deep each side is for its span, scaled
/// by `ribM / 0.36`; the width of no rib depends on the length of the bridge.
/// @return Nodes A, B, C, D, E, F, G of the left side, then of the right side; contacts C, D, E.
SupportGraph bridgeGraph(double spanM, const Cliff& left, const Cliff& right, double ribM);
/// @brief The graph of a cantilever reaching `reachM` out from a cliff or a wall, in its frame.
/// @details A, B and C on the face at H, 0.5 H and 0; contacts D, E and T at 0.35, 0.83 and 0.92 of the
/// reach (the end of the slab stays free); F at (0.38 of the reach, 0.36 H); G at 1.2 H, a rib width into
/// the rock. Ribs G–A–B–C (1.5, 2.1 and 1.65 rib widths), C–D–E–T (0.8, 0.8, 0.75), B–D (0.95) and
/// A–F–E (1.25, 1.12). Mirror it for a slab reaching to the left.
/// @return Nodes A, B, C, D, E, T, F, G; contacts C, D, E, T.
SupportGraph cantileverGraph(double reachM, const Cliff& anchor, double ribM);

/// @brief A stretch of slab a column carries: one window of the crown opens under it.
struct SupportArea {
    double left{}, right{}; ///< Along x.
    double contactY{};      ///< Where the column's ribs meet the slab: a little inside its underside.
    /// How far its outer ribs may reach: the free ends of the slab over it. They stop a rib width inside.
    double slabLeft = -1e300, slabRight = 1e300;
};
/// @brief Where a column stands on the ground.
struct ColumnBase {
    WorldPoint at;          ///< On the ground.
    WorldPoint along{1, 0}; ///< The ground's direction there, to the right.
    /// How far its foot spreads along the ground either way: two ribs that only solid ground hides. A side
    /// shorter than 0.3 m gets none.
    double leftM = 5, rightM = 5;
    bool operator==(const ColumnBase&) const = default;
};
/// @brief The graph of a column carrying `areas` from one base on the ground, in the level's frame.
/// @details The areas, sorted by x, form one group: from the node P before (first the base), the next
/// fork J lies at Jx = Px + α (X − Px), Jy = Y + β (Py − Y), where X is the mean of the group's middles
/// and Y its lowest contact (the largest y); α is 0.15 out of the base and 0.85 after, β 0.58 for a group
/// of several areas and 0.40 for one. The rib P–J is 1.55 √N rib widths wide for N areas. A group of
/// several splits after its first floor(N/2) areas and each half goes on from J. An area of width W and
/// middle X is reached by two ribs of one width from J to the slab at X ± 0.31 W, joined along the slab
/// and run on outwards to X ± 0.45 W at 0.8 widths, so that one rounded window opens under it. The foot
/// spreads from the base along the ground to `leftM` and `rightM`, 1.5 widths wide, and 0.6 m into it
/// (0.75 widths + 0.3 m where that is more, so that the ground buries a wide rib's end too).
/// @return The base, then forks and contacts in the order made; contacts as listed.
SupportGraph treeGraph(const ColumnBase& base, std::span<const SupportArea> areas, double ribM);

/// @brief The top of what a column stands on when that is no ground: a slab, a deck or a roof.
struct StandingSurface {
    /// The top, left to right, as far as a foot may stand on it either way: it ends where the top does (a
    /// free end, less the room its rounding takes; an opening; a wall; a sharp bend), not where the
    /// structure's outline goes on round a corner.
    std::vector<WorldPoint> line;
    /// How far each flank of the foot runs out along the top beyond the trunk's own footprint, where the
    /// top has that much room: the radius of a joint (Platform::jointRadiusM).
    double flareM = .8;
    /// How far below the top the foot's outline closes (SupportFoot::sinkM).
    double sinkM = .15;
    bool operator==(const StandingSurface&) const = default;
};
/// @brief The graph of a column carrying `areas`, standing on the top of a slab, a deck or a roof.
/// @details Its crown is treeGraph()'s from a base at `axis`; it has no ribs along what it stands on. The
/// trunk of half width r, running up along the unit vector v, covers r / |v · n| of the top either side of
/// its centre line, n the top's normal there (its footprint: wider on a slope). The foot stands where the
/// column's axis meets the top if the footprint has room there with min(flareM, r / 2) either side for a
/// joint; else it alone moves along the top, by the least that gives it that room, and the trunk leans
/// from it to the first fork: the crown and its contacts stay. A trunk that would meet the top at less
/// than 30 degrees moves likewise to where it meets it more squarely. Each flank then runs out
/// min(flareM, the room on its side) beyond the footprint, the two independently.
/// @param axis Where the column's axis meets the top: on `on.line`.
/// @return The graph, its base the foot (SupportGraph::feet); none where the top has no room for the
/// footprint, or no areas are given.
std::optional<SupportGraph> treeGraph(WorldPoint axis, const StandingSurface& on,
                                      std::span<const SupportArea> areas, double ribM);

/// @brief Cast the outline of a graph.
/// @details At each node the directions of its ribs are taken in the order of atan2(y, x). Between two
/// neighbours a and b (half widths ra and rb, lengths La and Lb) the offset edges start at A = O + ra n(a)
/// and B = O − rb n(b), n(v) = (−vy, vx); with c = a × b and q = a · b they meet u = (rb + ra q) / c along
/// a and v = (ra + rb q) / c along b. One cubic curve closes the space: P0 = A + s a, P1 = A + (s − k (s −
/// u)) a, P2 = B + (t − k (t − v)) b, P3 = B + t b, with s = 0.48 La and t = 0.48 Lb (on the outer side of
/// a bend, c < 0 and q > −0.8, no more than 1.3 ra and 1.3 rb) and k = 0.82 in an acute sector (c > 0, q >
/// 0), 0.6 otherwise; opposite directions take u = v = 0. A free end is closed by the curve A, A − 4 ra a /
/// 3, B − 4 ra a / 3, B. Where a sector has no room for its curve (u ≥ s or v ≥ t), the shorter of its
/// two ribs is left out if the graph stays connected without it. Ribs in one direction from a node are
/// one, the widest. Every sector is walked once; of each connected part, the loop of the largest area is
/// its outline and the others its openings.
///
/// A foot (SupportGraph::feet) is no free end. Each side of its rib meets the surface at F; its flank
/// lands at the end Q of the foot's stretch on that side, L along the surface from F, and leaves the rib
/// h = min(L, 0.48 La) up from F: one cubic curve F + h a, F + 0.4 h a, Q − 0.6 L τ, Q, τ the surface's
/// direction at Q away from the rib, so the flank is tangent to the rib and to the surface. From Q the
/// outline drops SupportFoot::sinkM into what the foot stands on and runs under the surface to the other
/// flank. With no room on a side (L = 0) the rib's side runs straight into the surface.
/// @return Rings, solid on the right: the outline of each part, then its openings; overlaps joined.
std::vector<Ring> supportOutline(const SupportGraph& graph);

/// @brief Where a rib coming up to a slab bends towards the viewer (the C bend).
struct SlabBend {
    WorldPoint at;          ///< The contact, on the slab's underside.
    WorldPoint along{1, 0}; ///< The slab's direction there; its normal, downwards, is square to it.
    double reachM = 4;      ///< How far along the slab the bend reaches either way (W).
    double heightM = 2.4;   ///< How far below the slab it reaches (H).
    double shiftM = 1.04;   ///< How far forward the support stands at the contact (R).
    bool operator==(const SlabBend&) const = default;
};
/// @brief Where a support is joined to what it touches in depth as well as in the plane (its slab, a wall,
/// a roof): round it the two are blended as one cast.
struct SupportJoint {
    WorldPoint at;    ///< Where the rib enters it.
    double blendM{};  ///< k of the smooth union: how far the blend reaches along either face, metres.
    double aroundM{}; ///< The blend is whole this far from `at`, and dies away over `fadeM` beyond.
    double fadeM = 1;
    bool operator==(const SupportJoint&) const = default;
};
/// @brief The depth of a support: its middle plane and how far it may swell.
struct SurfaceSettings {
    double middleM =
        3.14; ///< Its middle plane behind the gameplay plane (Z0): 3.14 / 3.80 of the slab's depth.
    double limitM = .66; ///< Its half thickness levels off softly below this (m): the slab's depth less Z0.
    double cellM = .06;  ///< The grid the depth is solved on.
    std::vector<SlabBend> bends{};
    /// What the support is joined to, in the level's plane, solid on the right (non-zero winding): its slab
    /// and the buildings it is seated in, as deep as the support or deeper. It hides what lies in it.
    std::vector<Ring> joined{};
    std::vector<SupportJoint> joints{}; ///< Where it is blended into `joined`.
    bool operator==(const SurfaceSettings&) const = default;
};
/// @brief One corner of a triangle of a support's front face.
struct SurfaceVertex {
    float x{}, y{};                ///< In the level's plane, metres.
    float depth{};                 ///< Behind the gameplay plane, metres.
    std::array<float, 3> normal{}; ///< Unit: x right, y down, z towards the viewer.
    bool operator==(const SurfaceVertex&) const = default;
};
/// @brief The front face of an outline in depth (profile E).
/// @details Inside the outline, holes left out, −Δu = 1 with u = 0 on every ring (a long strip of half
/// width a gives 2u = a² − s² at s from its middle). With r = √(2u), the half thickness is d₀ = 0.24 (r /
/// 0.35)^(2 / 2.8), levelled off as d = d₀ / (1 + (d₀ / m)⁶)^(1/6). The front lies at Z₀ − S − d and the
/// back at Z₀ − S + d, meeting at the rim, where the normal lies in the plane. S, the C bend, is the
/// largest of the bends' shifts: with t = |along| / W clamped to 1, f = 1 − 3t² + 2t³ and a = h / (H f)
/// clamped to 1 for h below the slab, S = R f (1 − √(a (2 − a))): R at the contact, nothing at the foot
/// of the bend.
///
/// Round its joints the front comes forward further, by supportBlend(w, k): w is how far the point lies
/// from `joined` in the plane, k a joint's blendM, whole within its aroundM and dying away smoothly
/// (1 − 3t² + 2t³) over its fadeM, so that the blend never bridges a gap far from a joint; of several
/// joints the largest, never their sum. Only the front moves: the rim stays where the outline is.
/// What lies in `joined` or in the rock is left out, so that the face ends where the structure or the rock
/// hides it.
/// @param rock Whether a point lies in the rock; what does is left out (the rock hides it). None: no rock.
/// @return Triangles, three vertices each, in no particular order; none for an empty outline.
std::vector<SurfaceVertex> supportSurface(std::span<const Ring> outline, const SurfaceSettings& settings,
                                          const std::function<bool(WorldPoint)>& rock);
/// @return The half thickness of a support (d) where the distance field gives r = √(2u), as supportSurface
/// shapes it.
double supportHalfThickness(double r, double limitM);
/// @return The forward shift (S) of the C bend at `point`: the largest of the bends'.
double supportShift(WorldPoint point, std::span<const SlabBend> bends);
/// @return How far a face meeting a solid square to it comes forward where the two are blended as one, at
/// `distanceM` from the solid: (√k − √w)² for w below k, else nothing. It is the polynomial smooth union
/// U(a, b) = min(a, b) − h² / 4k, h = max(k − |a − b|, 0), of the two faces' signed distances: tangent to
/// the face at w = k and to the solid at w = 0, k / 4 forward where both lie k / 4 off.
double supportBlend(double distanceM, double blendM);
} // namespace prkos::buildings
