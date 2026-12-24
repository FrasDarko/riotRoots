// The prepared scene of the terrain painter (private): everything about a scene and a material that does
// not depend on the view, laid out for drawing. Built once by prepare() (painterPrepare.cpp), read by
// paintTile() (painter.cpp) from any number of threads.
#pragma once
#include "moisture.hpp"
#include "plateDetail.hpp"

#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace prkos::terrain::paint {
/// OchreV1: the inner edges of a blind cavity are shaded this far from its outline, world units (0.24 m).
inline constexpr double CAVITY_EDGE_REACH = 0.24 * visual::unitsPerMetre;

/// What a pixel of the G-buffer is: the face that owns it. The reference packs this into the bytes of its
/// Z target (kind * 40 + 4 + relief code ...); here a pixel stores the index of its face.
struct FaceInfo {
    std::uint8_t kind{}; ///< scene KIND.
    std::uint8_t code{}; ///< Relief code: 0 = wall, floor or back face, > 0 = front face (or terrace), its
                         ///< rounding radius in whole world units (1..33).
    bool wall{};         ///< The normal is stored per pixel (ax, ay, 0); otherwise it is `normal`.
    float tone{};        ///< Tone of the prism (0 = none).
    std::array<double, 3> normal{0, 0, 1};
    int material{}; ///< Face kind for the material when it is not a wall: Face::Front or Face::Floor.
    /// Depth of the front face of its prism: a point of the face at depth z lies at the screen point moved
    /// back by the projection of `z - frontZ` (OchreV1 samples its pigment there, on the rock itself).
    float frontZ{};
    float cavityDepth{}; ///< OchreV1: > 0 for the floor of a blind cavity, its depth (scene::Floor::cavity).
    /// OchreV1: the surface of the peeled rock this front face belongs to (peel::Site::key), 0 for none: the
    /// body and the plates on it are one, the back wall of the galleries another.
    std::uint8_t peels{};
    static constexpr std::uint8_t bodyPeels = 1, galleryPeels = 2;
    /// OchreV1: the front face of a prism of kind BODY (the body or a plate on it), which the visual erosion
    /// wears (ochre::ErosionTable).
    bool worn{};
    /// Which maps of a contact layer are this face's (contact::FaceMap, StripMap): the prism's identity and
    /// the slot of a flat face; a wall's slot is wallSlot, the back's backSlot (no maps).
    int prism{-1}, slot{};
    int plate{-1};         ///< Index into Data::plates for the top and front of a walk plate.
    std::uint32_t stone{}; ///< Bedding seed of a detached block and its sides, zero on intact rock.
    static constexpr int wallSlot = -1, backSlot = -2;
};
/// OchreV1: a ring that is air for the visual erosion although the body lies around it: an inner ring of the
/// body's front face (an opening or a gallery).
struct AirRing {
    std::uint32_t ring{}; ///< Index into Data::rings.
    std::array<double, 4> bbox{};
};
/// An opening of the OchreV1 look (scene::Hole::cavity), for the mask views and the inner edges of the blind
/// cavities.
struct CavityInfo {
    std::uint32_t ring{}; ///< Index into Data::rings: its outline.
    CavityKind kind{};
    double depth{}; ///< Units; 0 for a see-through opening.
    std::array<double, 4> bbox{};
};
/// A flat face parallel to the picture plane: back face, floor or front face. Rings in world units, already
/// moved by the projection of their depth; even-odd.
struct FlatFace {
    std::uint32_t face{}; ///< Index into Data::faces.
    float z{};
    std::uint32_t ringBegin{}, ringEnd{}; ///< Range in Data::rings.
};
/// One visible wall quad (a wall edge extruded along the projection), world units.
struct WallQuad {
    double x[4], y[4];
    float zA, zB;              ///< Depth at the edge and at its far side.
    double zx, zy, zkx, zky;   ///< Depth: zA + (zB - zA) * clamp((X - zx) * zkx + (Y - zy) * zky, 0, 1).
    double nx0, ny0, nx1, ny1; ///< Normals at the two ends of the edge (equal: flat).
    double sx, sy, skx, sky;   ///< Normal: n0 + (n1 - n0) * clamp((X - sx) * skx + (Y - sy) * sky, 0, 1).
};
/// One edge of a face for its edge distance (the relief) or of a hole for its funnel; the solid on the right.
struct DistanceEdge {
    double x0, y0, x1, y1;
    double ix, iy; ///< Unit normal into the solid.
    double len;
    bool reflex1;  ///< The solid turns away at (x1, y1): the region around the vertex is nearest to it.
    double wx, wy; ///< Unit normal into the solid of the next edge (the other side of that region).
};
struct DistanceShape {
    std::uint32_t face{};                 ///< Owner face (relief) or 0 (holes).
    double radius{};                      ///< Rounding radius R, or the width of the funnel.
    std::uint32_t edgeBegin{}, edgeEnd{}; ///< Range in Data::edges.
    std::array<double, 4> bbox{};         ///< Of the edges, without the radius.
    // holes only
    int kind{};
    std::uint32_t ring{}; ///< Index into Data::rings: the outline, to fill the inside.
    double z{}, depth{};  ///< Front depth and thickness of the part (the tunnel, for its haze).
};
struct PreparedPrism {
    std::array<double, 4> bbox{};
    std::uint32_t flatBegin{}, floorCount{};  ///< Data::flats: back, floors (deepest first), front.
    std::uint32_t quadBegin{}, quadEnd{};     ///< Data::quads.
    std::uint32_t reliefBegin{}, reliefEnd{}; ///< Data::relief.
};
struct PreparedVolume {
    int kind{};
    std::uint32_t ringBegin{}, ringEnd{}; ///< Data::rings, nonzero fill.
    std::array<double, 4> bbox{};
};

struct PreparedScene::Data {
    const Material* material{};
    // the light and the style of the scene (see prkos::terrain::scene::Scene)
    Projection proj;
    std::array<double, 3> light{};
    double ambient{}, diffuse{}, shadow{};
    double bounceAmount{};
    Colour bounceColour{1, 1, 1};
    double skyAmount{}, skyRim{}, skyRimPower{2};
    Colour skyColour{1, 1, 1};
    double toonSteps{}, toonSoft{1};
    scene::Style style;
    Colour holeColour{1, 1, 1};
    double zMin{}, reliefMax{}, ribAngle{};
    bool toned{};
    std::array<bool, 8> volumeKind{}; ///< Kinds with a volume.
    scene::CaveLight caves;           ///< The light inside the caves (scene::Scene::caves).
    // geometry
    std::vector<FaceInfo> faces; ///< Index 0 = no face.
    std::vector<sediment::Plate> plates;
    std::vector<Ring> rings;
    std::vector<FlatFace> flats;
    std::vector<WallQuad> quads;
    std::vector<std::uint32_t> quadFace; ///< Face of each quad (parallel to quads).
    std::vector<DistanceEdge> edges;
    std::vector<DistanceShape> relief;
    std::vector<DistanceShape> holes;
    std::vector<PreparedPrism> prisms; ///< Far -> near.
    std::vector<PreparedVolume> volumes;
    // the OchreV1 look (scene::Scene::visual version 2): the layers of the rock, the rule of the pigment
    // (it references `bedding`), the openings and the outlines of the blind ones seen from inside
    visual::Bedding bedding;
    moisture::Field water;
    std::optional<ochre::Look> ochre;
    std::vector<CavityInfo> cavities;
    std::vector<DistanceShape> cavityEdges;
    /// The peeled rock (peel.hpp), shared with the scenes prepared from this one; null: none.
    std::shared_ptr<const peel::Field> peels;
    std::uint64_t peelsKey{}; ///< peel::key of it.
    PeelStats peelStats;
    // the visual erosion of the body's front face: the openings and galleries of the body, and the walk lines
    // as segments [x0, y0, x1, y1]
    std::vector<AirRing> bodyHoles;
    std::vector<std::array<double, 4>> walk;
};
} // namespace prkos::terrain::paint
