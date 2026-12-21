/// @file
/// @brief The shapes of a preview scene's obstacles and their one geometry: outline, fill and masks alike.
/// @details An obstacle is a `Shape` (in its own local frame, metres, x right, y down) placed by a
/// `ScenePose` (position of its anchor in the plane, rotation in degrees, positive turns x towards y:
/// clockwise on screen, as everywhere in the engine). `solidParts` turns both into world-space primitives
/// (convex quads, discs, capsules, simple polygons); the UI's outline and fill, the hit test, the handles
/// and the three masks Aether receives (`masks.hpp`) all read those parts, so what is drawn is what blocks.
///
/// Shapes (work order 05.2):
/// - Block: width, height, anchor (share of the box the position holds), rotation.
/// - Disc / column: radius, centred on the position.
/// - Segment: two ends and a thickness, with round ends (a capsule, like Aether's own segment).
/// - Polygon: at least three finite vertices, non-zero area, no self-intersection.
/// - Grating: bars of a thickness at a spacing (the open gap between bars), along a direction, with an
///   optional frame of `frameM` around them; the openings stay open in every mask.
/// - Slit Wall: width W, height H, n slits of gap g. Along the stacking axis of length L (H for horizontal
///   slits, W for vertical ones) there are n + 1 solid parts of `h = (L - n g) / (n + 1)`; part i spans
///   `i (h + g)` to `i (h + g) + h` measured from the wall's bottom (horizontal slits) or left side
///   (vertical slits). n = 0 is a full wall; n > 0 needs g > 0 and n g < L. The whole assembly turns about
///   its one anchor. The slits run through the whole thickness: the parts are separate quads, and nothing
///   is put over the openings.
///
/// Invalid shapes are refused with local messages (`checkShape`, one per field) and give no parts; the
/// geometry is never altered to make a picture nicer. `gapCells` says how many cells of the grid actually
/// used an opening spans, for the Inspector's warning when it falls under one cell.
///
/// @code
///   using namespace michelsonMorley;
///   Shape wall{.kind = ShapeKind::SlitWall, .widthM = .3, .heightM = 3, .slits = 3, .gapM = .15};
///   std::vector<ShapeIssue> issues = checkShape(wall);               // empty: valid
///   std::vector<SolidPart> parts = solidParts(wall, {.position = {2, 0}, .rotationDeg = 15});  // 4 quads
///   bool hit = hitParts(parts, cursorWorld, .05);                    // within 5 cm of the outline
///   double cells = gapCells(wall.gapM, masks.map.cellWidth());       // < 1: warn in the Inspector
///   for (const ShapeHandle& h : shapeHandles(wall, pose)) { drawHandle(h.at); }
///   dragHandle(wall, pose, handle, cursorWorld);                     // resize, rotate, move a vertex
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"
#include "prkos/geometry/worldScale.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace michelsonMorley {
using prkos::WorldPoint;

/// @brief Where an object of a scene sits: its anchor's position and its rotation.
struct ScenePose {
    WorldPoint position{};  ///< Plane metres (relative to its parent, when it has one).
    double rotationDeg = 0; ///< Positive turns x towards y (clockwise on screen).
    bool operator==(const ScenePose&) const = default;
};

/// @return `local` turned by `rotationDeg` and moved by the pose's position.
WorldPoint placePoint(const ScenePose& pose, WorldPoint local);
/// @return `child` (relative to `parent`) as a pose in the parent's frame's frame.
ScenePose composePose(const ScenePose& parent, const ScenePose& child);

enum class ShapeKind { Block, Disc, Segment, Polygon, Grating, SlitWall };
/// @brief Which way the slits of a Slit Wall run. Horizontal slits stack the parts along y (an upright wall).
enum class SlitOrientation { Horizontal, Vertical };
/// @brief Which way the bars of a grating run. Vertical bars stand side by side along x.
enum class BarDirection { Vertical, Horizontal };

/// @brief The shape of an obstacle in its local frame. Only the fields of its kind are used.
struct Shape {
    ShapeKind kind = ShapeKind::Block;
    // Block and Slit Wall: the box, and which point of it the pose's position holds (0..1 of each side).
    double widthM = .4, heightM = 2;
    WorldPoint anchor{.5, .5};
    // Disc.
    double radiusM = .5;
    // Segment (local ends) and its thickness.
    WorldPoint from{-1, 0}, to{1, 0};
    double thicknessM = .1;
    // Polygon: local vertices, either winding.
    std::vector<WorldPoint> vertices{};
    // Grating: the box is derived from the bars (anchor as for a block).
    int bars = 5;
    double barThicknessM = .05;
    double spacingM = .15; ///< Open gap between neighbouring bars.
    double lengthM = 2;    ///< Length of each bar.
    double frameM = 0;     ///< Width of a frame around the bars; 0: none.
    BarDirection barDirection = BarDirection::Vertical;
    // Slit Wall.
    int slits = 3;
    double gapM = .1;
    SlitOrientation slitOrientation = SlitOrientation::Horizontal;

    bool operator==(const Shape&) const = default;
};
/// @return "block", "disc", "segment", "polygon", "grating", "slitWall" (the scene file's names).
const char* shapeKindName(ShapeKind kind);

/// @brief A problem or a warning about one field of a shape, for the Inspector next to that field.
struct ShapeIssue {
    std::string field{};   ///< The scene file's field name, e.g. "gapM", "vertices/3".
    std::string message{}; ///< Plain English, with the numbers.
    bool error = true;     ///< False: a warning (the shape is still valid).
};
/// @return Every problem of the shape; a shape with an error gives no solid parts.
std::vector<ShapeIssue> checkShape(const Shape& shape);
/// @return Whether `checkShape` has no error.
bool validShape(const Shape& shape);

/// @brief The parts and openings of a Slit Wall along its stacking axis, from its bottom (or left) side.
struct SlitLayout {
    double partM = 0;                                  ///< h: the height of every solid part.
    std::vector<std::pair<double, double>> parts{};    ///< n + 1 intervals [begin, end), metres.
    std::vector<std::pair<double, double>> openings{}; ///< n intervals between them.
};
/// @brief The exact layout of work order 05.2. @param lengthM L (the wall's height for horizontal slits).
/// @param alongWidth Whether L is the wall's width (vertical slits): only the messages' field names change.
/// @return Nothing when invalid; `issues` (optional) then says why, by field.
std::optional<SlitLayout> slitLayout(double lengthM, int slits, double gapM,
                                     std::vector<ShapeIssue>* issues = nullptr, bool alongWidth = false);

/// @brief One primitive of an obstacle in the plane.
enum class PartKind { Quad, Disc, Capsule, Polygon };
struct SolidPart {
    PartKind kind = PartKind::Quad;
    /// Quad: four corners in order around it; Polygon: its ring; Disc: the centre; Capsule: its two ends.
    std::vector<WorldPoint> points{};
    double radiusM = 0; ///< Disc and Capsule.
};
/// @return The solid parts in the plane; empty for an invalid shape.
std::vector<SolidPart> solidParts(const Shape& shape, const ScenePose& world);
/// @return The parts in the shape's own frame (the pose at the origin, unturned).
std::vector<SolidPart> localParts(const Shape& shape);

/// @return Whether a plane point lies in the part (edges count as inside).
bool partContains(const SolidPart& part, WorldPoint p);
/// @return Distance from a point to the part, 0 inside.
double partDistance(const SolidPart& part, WorldPoint p);
/// @return The smallest axis-aligned rectangle around the part.
prkos::aether::PlaneRect partBounds(const SolidPart& part);
/// @return The rectangle around all parts; empty (all zero) for none.
prkos::aether::PlaneRect partsBounds(const std::vector<SolidPart>& parts);
/// @return Whether `p` is inside any part or within `toleranceM` of one (picking in the viewport).
bool hitParts(const std::vector<SolidPart>& parts, WorldPoint p, double toleranceM);

/// @return How many cells of a grid of `cellM` an opening of `gapM` spans (below 1: the grid cannot
/// resolve it; the Inspector warns and the geometry stays as it is).
double gapCells(double gapM, double cellM);
/// @return The narrowest opening of a shape (a slit, the space between bars), or nothing for shapes
/// without openings.
std::optional<double> narrowestOpening(const Shape& shape);

/// @brief A handle the UI draws on a selected obstacle and the user drags.
enum class HandleKind {
    Move,     ///< The anchor: drag moves the whole obstacle.
    Rotate,   ///< Beside it: drag turns about the anchor.
    Width,    ///< Side of a box: drag changes the width (block, slit wall).
    Height,   ///< Top or bottom of a box: drag changes the height (block, slit wall) or bar length.
    Radius,   ///< Disc edge.
    Vertex,   ///< A polygon vertex (`index`).
    End,      ///< A segment end (`index` 0: from, 1: to).
    Thickness ///< A segment's side.
};
struct ShapeHandle {
    HandleKind kind = HandleKind::Move;
    int index = -1;
    WorldPoint at{}; ///< Plane metres.
};
/// @return The handles of an obstacle at its pose. The rotation handle sits `rotateReachM` beyond the
/// shape's local top, so it does not cover the outline.
std::vector<ShapeHandle> shapeHandles(const Shape& shape, const ScenePose& pose, double rotateReachM = .4);
/// @brief Move a handle to a plane point: the shape and pose change as the handle says (positive sizes
/// only; a polygon vertex move that would make the polygon invalid is refused).
/// @param snapM When positive, sizes and positions snap to this grid. @return Whether anything changed.
bool dragHandle(Shape& shape, ScenePose& pose, const ShapeHandle& handle, WorldPoint to, double snapM = 0);

/// @return Twice the signed area of a ring (positive for counter-clockwise in y-up terms).
double ringArea2(const std::vector<WorldPoint>& ring);
/// @return Whether two non-adjacent edges of the ring cross.
bool ringSelfIntersects(const std::vector<WorldPoint>& ring);
} // namespace michelsonMorley
