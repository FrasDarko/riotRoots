/// @file
/// @brief Buildings drawn in depth: the cast section extruded back from the gameplay plane in the level's
/// oblique view, as triangles in the order they are drawn, with a neutral material and plain shading.
/// @details The front and the back of a building have one shape; the back of a room lies `Style::depthM`
/// behind the front, the back of a tunnel its own depth (SectionRing::depth, Interior::depthM), drawn
/// `Perspective::rise` metres higher per metre of depth, as the rock and the rooms are. No perspective:
/// what is horizontal or vertical in the level stays so on screen. Drawn:
///
/// - the rear walls of the buildings' insides, the deepest first: behind its rooms and the passages and
///   hatches between them alike, so an opening between rooms never shows as a hole in it; an entrance
///   or the open end of a tunnel opens to what lies behind the building, and so does a room's window,
///   its edge curving softly back into it (Style::windowEdgeM);
/// - every face running back from an edge that faces the viewer: tops of roofs, floors and decks, the
///   sills of openings and the rounded parts of the section between them; the front faces of the
///   supports under platforms, each part lower down further away; behind a doorway through a side wall,
///   the wall drawn on at the back (a jamb, Style::jambM);
/// - the front cross-section of the mass (there is no front wall: the hollows stay open), partitions,
///   decks and the edges of openings with it in one piece.
///
/// There is no depth buffer: the order is the depth. The faces running back and the supports are drawn
/// lower first, a sloping face in pieces that each rise 3 cm at most and take their place by their lower
/// end, so that the top of a long ramp covers a support hanging under its upper part and is covered by a
/// column standing on its lower part. A face is shaded with its own normal up to a corner where the
/// outline turns more than 30 degrees, and with the curve's normal where it turns less.
///
/// With Style::rounded (profile E) every edge of the cross-section curves back into the face running
/// back from it, over 0.436 of the structure's local thickness (a superellipse of power 2.8 in depth; the
/// thickness is that of the largest disc that fits into the section there), and inside, where a rear wall
/// stands behind, the faces meet it in a cove (Style::rearCoveM), which runs out where a smooth curve leads
/// out of the building.
/// Otherwise the faces run straight back and a bevel runs along the cross-section's edges. Supports are
/// always rounded: their surface comes with them (Support::surface), drawn as far as it is turned towards
/// the eye and ending there in a smooth line (taken on the curve of the surface between its points, not
/// on the edges of its triangles); in a draft their outline is drawn flat at their middle plane.
///
/// Like the rooms and the rock's walkable plates, everything is drawn `walkFrontM` below the gameplay
/// outline, so characters walk a third of a metre behind the front of a floor. Positions are drawn
/// metres: apply the camera to them as to any world point.
///
/// Every vertex keeps what a material needs to be laid on the final surface: its normal, and where it
/// lies before the projection, in the frame of the building it belongs to (materialPosition(), from
/// Building::origin): one frame for walls, roofs, floors, slabs and supports alike, so that a pattern
/// runs over a joint without a seam and stays where it is when a platform is lengthened. All of a
/// building is one material: Face says what kind of surface a vertex lies on, never where one element
/// ends and another begins. Inside a hollow a surface is lit less the deeper it lies, continuously, so
/// that no edge shows where a floor turns into its cove and its rear wall.
///
/// @code
///   auto built = prkos::buildings::generate(rooms, style);
///   auto mesh = prkos::buildings::extrude(built, style, document.perspective);
///   const auto sun = prkos::paint::sunlight(document.perspective);  // or any direction towards the light
///   for (const auto& v : mesh.vertices) {
///       auto rgb = prkos::buildings::neutralColour(v, sun);   // 0..1, as SDL_FColor takes it
///       // ... three vertices per triangle, draw in order
///   }
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <array>
#include <cstdint>

namespace prkos::buildings {
/// @brief The kind of surface a triangle lies on.
enum class Face : std::uint8_t {
    Rear,    ///< The rear wall of the building's inside, at its depth.
    Side,    ///< A face running back from the outside of the section: a roof, a cast corner.
    Inner,   ///< A face running back inside the building: a floor, a cove, the sill of an opening.
    Front,   ///< The cross-section of the mass in the gameplay plane.
    Bevel,   ///< The rounding (profile E) or the bevel along an edge of the cross-section.
    Support, ///< The front face of a support under a platform.
};
/// @brief One corner of a triangle.
struct MeshVertex {
    float x{}, y{};                ///< Where it is drawn, metres (the camera maps it to pixels).
    float depth{};                 ///< How far behind the front it lies, metres.
    std::array<float, 3> normal{}; ///< Unit surface normal: x right, y down, z towards the viewer.
    Face face{};
    std::uint16_t building{}; ///< Which of the buildings drawn it belongs to: into Mesh::origins.
    /// How much of a hollow's shade the corner takes, 0 to 1; negative: all for `Rear` and `Inner`, none for
    /// the rest. Set where one smooth curve passes from inside to outside, so that the light does not jump.
    float hollow{-1};
    bool operator==(const MeshVertex&) const = default;
};
/// @brief Triangles of buildings, three vertices each, in the order they must be drawn: whatever is
/// drawn later lies in front.
struct Mesh {
    std::vector<MeshVertex> vertices;
    Bounds bounds{}; ///< Of the drawn positions; all zero for an empty mesh.
    /// Building::origin of each building drawn, in the order given.
    std::vector<WorldPoint> origins;
    double rise{}; ///< The view's rise it was drawn with.
    bool operator==(const Mesh&) const = default;
};
/// @brief Draw buildings in depth. Pure; its cost grows with the square of the points of one building's
/// rings (the cross-section is cut into columns at every point) and with the triangles of its supports.
/// @param view The level's view: only its rise is used.
Mesh extrude(std::span<const Building> buildings, const Style& style, const Perspective& view);
/// @brief Which buildings are drawn in front of the rock, for a caller that draws the others behind it.
/// @details A building that cuts the terrain is (Building::masksTerrain); so is one with a column that
/// stands on such a building (Support::standsOn), and one standing on that in turn: a column is drawn
/// with what it stands on, or the top it stands on would be drawn over its foot. Draw each of the two
/// groups with one extrude() call, so that their faces are ordered among themselves.
/// @return One flag per building, in their order.
std::vector<bool> drawnInFront(std::span<const Building> buildings);
/// @return How brightly a surface of the neutral material is lit, 0..1: an ambient part and the light
/// it faces. `towardsLight` need not be unit length; inside a hollow a surface gets less of both.
float lightness(const MeshVertex& vertex, const std::array<float, 3>& towardsLight);
/// @return How much of lightness() is the light the surface faces, 0 (turned away from it) to 1: what a
/// shadow takes from. The rest is the ambient part, which a shadow leaves.
float directShare(const MeshVertex& vertex, const std::array<float, 3>& towardsLight);
/// @return Where a vertex lies before the projection, metres, in its building's frame (Building::origin):
/// x right, y down, z its depth behind the gameplay plane. The drawn position undone: x, y + rise z less
/// walkFrontM.
std::array<float, 3> materialPosition(const Mesh& mesh, const MeshVertex& vertex);
/// @return How much each axis's projection of a material (the planes square to x, y and z) counts at a
/// vertex, by its normal: |n|^4 of each, summing to 1.
std::array<float, 3> axisWeights(const MeshVertex& vertex);
/// @return The colour, 0..1 per channel as displayed, of the neutral material (a pale cast concrete) under
/// that light.
std::array<float, 3> neutralColour(const MeshVertex& vertex, const std::array<float, 3>& towardsLight);
} // namespace prkos::buildings
