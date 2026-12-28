/// @file
/// @brief Buildings drawn in depth: the cast section extruded back from the gameplay plane in the level's
/// oblique view, as triangles in the order they are drawn, with what a material and the light need to know.
/// @details The front and the back of a building have one shape; the back of a room lies `Style::depthM`
/// behind the front, the back of a tunnel its own depth (SectionRing::depth, Interior::depthM), drawn
/// `Perspective::rise` metres higher per metre of depth, as the rock and the rooms are. No perspective:
/// what is horizontal or vertical in the level stays so on screen. Drawn:
///
/// - the rear walls of the buildings' insides, the deepest first: behind its rooms and the passages and
///   hatches between them alike, so an opening between rooms never shows as a hole in it; an entrance
///   or the open end of a tunnel opens to what lies behind the building, and so do the openings of a
///   window (CastWindow), each in its clean frame, whose inner edge curves back into the wall, with the
///   sill under it, the ribs of a panorama across it and a shallow groove round the frame; a vent has a
///   bottom;
/// - every face running back from an edge that faces the viewer: tops of roofs, floors and decks, the
///   sills of openings and the rounded parts of the section between them; the front faces of the
///   supports under platforms, each part lower down further away; behind a doorway through a side wall,
///   the wall drawn on at the back (a jamb, Style::jambM);
/// - the front cross-section of the mass (there is no front wall: the hollows stay open), partitions,
///   decks and the edges of openings with it in one piece; where a roof has windows
///   (Building::roofs) its front and its top are drawn as they are, with the frames and the ribs of these on
///   them; in their openings shows the top of the rear wall, which runs on up through the roof there and
///   is open where they reach over the far edge;
/// - apart from the rest, for a pass that blends, the glass in those openings and in glazed windows of the
/// rear walls (Mesh::glass).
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
/// Fittings (Building::fittings) are drawn among the faces of the room they hang in: in front of its rear
/// wall and of the floors under them, behind the slabs over them and the cross-section. Of one fitting the
/// glass is drawn first, then what grows out of the wall, then its metal.
///
/// Like the rooms and the rock's walkable plates, everything is drawn `walkFrontM` below the gameplay
/// outline, so characters walk a third of a metre behind the front of a floor. Positions are drawn
/// metres: apply the camera to them as to any world point.
///
/// Every vertex keeps what a material needs to be laid on the final surface: its normal, and where it
/// lies before the projection, in the level's frame (materialPosition()): one frame for the walls, roofs,
/// floors, slabs and supports of every building, so that a pattern (prkos/procgen/buildings/material.hpp)
/// runs over a joint without a seam and stays where it is when a platform is lengthened. All of a
/// building is one material: Face says what kind of surface a vertex lies on, never where one element
/// ends and another begins. Inside a hollow a surface is lit less the deeper it lies, continuously, so
/// that no edge shows where a floor turns into its cove and its rear wall (openness()).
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
#include <memory>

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
/// @brief What a triangle is made of.
enum class Stuff : std::uint8_t {
    Cast,  ///< The building's material.
    Metal, ///< Of a fitting (Fitting): whose, MeshVertex::fitting says. Drawn in its place; casts no shadow.
    Glass, ///< Of a fitting. Drawn in its place too; casts no shadow either.
};
/// @brief One corner of a triangle.
struct MeshVertex {
    float x{}, y{};                ///< Where it is drawn, metres (the camera maps it to pixels).
    float depth{};                 ///< How far behind the front it lies, metres.
    std::array<float, 3> normal{}; ///< Unit surface normal: x right, y down, z towards the viewer.
    Face face{};
    /// How much of a hollow's shade the corner takes, 0 to 1; negative: all for `Rear` and `Inner`, none for
    /// the rest. Set where one smooth curve passes from inside to outside, so that the light does not jump.
    float hollow{-1};
    /// 1 on the clean ceramic of a window's frame, its ribs and the inside of its openings; else 0. Every
    /// triangle has one value: where the clean ceramic ends, a triangle does.
    float clean{};
    /// On the strip of wall round a window's frame that holds its groove: how far across it, from just over 0
    /// at the frame to 1; 0 everywhere else. The groove is grooveDepthM deep in the middle.
    float groove{};
    /// On a roof that has windows: solid only about a quarter of a metre behind this face, while what draws
    /// the shadows takes everything else to be solid all the way back. A triangle has one value.
    bool thin{};
    Stuff stuff{};           ///< A triangle has one value.
    std::uint16_t fitting{}; ///< Fitting::number of what is not `Stuff::Cast`.
    bool operator==(const MeshVertex&) const = default;
};
/// How deep the groove round a window's frame is, metres: -grooveDepthM sin^2(pi MeshVertex::groove).
inline constexpr double grooveDepthM = .004;
/// @brief Triangles of buildings, three vertices each, in the order they must be drawn: whatever is
/// drawn later lies in front.
struct Mesh {
    std::vector<MeshVertex> vertices;
    /// The glass of the windows that have it, back to front, drawn over all of `vertices`: what lies behind
    /// it shows through, and it casts no shadow. MeshVertex::clean is 1 on the edge of a pane, else 0.
    std::vector<MeshVertex> glass;
    Bounds bounds{}; ///< Of the drawn positions; all zero for an empty mesh.
    double rise{};   ///< The view's rise it was drawn with.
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
/// @brief Buildings in depth in the two groups a picture with rock draws: the rock lies between them.
struct MeshLayers {
    Mesh behind; ///< Those that leave the rock whole and do not stand on one that cuts it.
    Mesh front;  ///< The others (drawnInFront()).
};
/// @brief Draw each of the two groups with one extrude(). Pure; costs what they do.
MeshLayers extrudeLayers(std::span<const Building> buildings, const Style& style, const Perspective& view);
/// @brief Draws buildings in depth as extrudeLayers() does, extruding only the buildings that are not the
/// same as one it drew the last time: what an editor keeps between edits, where most buildings stay as they
/// were. The meshes are those of extrudeLayers(), bit for bit: a building's triangles depend on it alone, and
/// they are put in their order with those of the others again every time.
/// @details It keeps a copy of the buildings of the last call. One per thread.
/// @code
///   prkos::buildings::Extruder extruder;             // kept with the editor
///   auto layers = extruder.layers(session.buildings(), style, view);   // after every edit
///   // ... an edit that moves one room: only its building is extruded again
///   layers = extruder.layers(session.buildings(), style, view);
/// @endcode
class Extruder {
public:
    Extruder();
    ~Extruder();
    Extruder(Extruder&&) noexcept = default;
    Extruder& operator=(Extruder&&) noexcept = default;
    /// @return extrudeLayers(buildings, style, view).
    MeshLayers layers(std::span<const Building> buildings, const Style& style, const Perspective& view);
    /// @return How many buildings the last call extruded; the others it had kept.
    size_t extruded() const {
        return made;
    }
    struct Part; ///< What one building adds to a mesh.

private:
    struct Kept {
        Building building;
        std::shared_ptr<const Part> part;
    };
    std::vector<Kept> kept; ///< Of the last call, in its order.
    Style keptStyle{};
    double keptRise{};
    size_t made{};
};
/// The light on a building, of full light: the ambient part, and what the sun adds to a surface facing it.
inline constexpr float ambientLight = .42f, directLight = .58f;
/// @return How much of the level's light gets to where a vertex lies: 1 outside and at the front, less the
/// deeper it lies in a hollow, where the light comes in through the open front only.
float openness(const MeshVertex& vertex);
/// @return How brightly a surface is lit, 0..1: openness() of the ambient part and of the light it faces.
/// `towardsLight` need not be unit length.
float lightness(const MeshVertex& vertex, const std::array<float, 3>& towardsLight);
/// @return Where a vertex lies before the projection, metres, in the level's frame: x right, y down, z its
/// depth behind the gameplay plane. The drawn position undone: x, y + rise z less walkFrontM.
std::array<float, 3> materialPosition(const Mesh& mesh, const MeshVertex& vertex);
/// @return The colour, 0..1 per channel as displayed, under that light of a plain pale concrete, brown metal
/// or yellowish glass (MeshVertex::stuff): for drawing a building without the renderer that knows its
/// material.
std::array<float, 3> neutralColour(const MeshVertex& vertex, const std::array<float, 3>& towardsLight);
} // namespace prkos::buildings
