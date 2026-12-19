// Scratch memory of the terrain painter (private): the targets and fields of one tile. One per thread
// (PaintContext); the vectors keep their capacity from tile to tile.
#pragma once
#include "painterScene.hpp"
#include "raster.hpp"

namespace prkos::terrain::paint {
/// One pixel of a raster target: the face that owns it (0 = empty) and its depth.
struct Pixel {
    std::uint32_t face;
    float z;
};
/// A low-resolution field on a lattice fixed in the world: texel (i, j) has its centre at the world point
/// (x0 + (i + 0.5) / scale, y0 + (j + 0.5) / scale).
struct Lattice {
    double scale{}, x0{}, y0{};
    int w{}, h{};
    /// The lattice of pitch 1 / scale anchored at the world origin, covering [ax, bx] x [ay, by].
    void cover(double s, double ax, double ay, double bx, double by) {
        scale = s;
        const double ix = std::floor(ax * s), iy = std::floor(ay * s);
        x0 = ix / s;
        y0 = iy / s;
        w = static_cast<int>(std::ceil(bx * s) - ix) + 1;
        h = static_cast<int>(std::ceil(by * s) - iy) + 1;
    }
    size_t size() const {
        return static_cast<size_t>(w) * static_cast<size_t>(h);
    }
};
/// Per kind: the gradient of the volume (step 2b) or the funnels of the holes (step 2d).
struct KindField {
    bool used{};
    std::vector<float> gx, gy, ao, sk;
    std::vector<std::uint8_t> ins;
    double z{}, depth{};
};
/// One plate of the shingles (step 2c): its seed and its constants, and the bisectors to its 24 neighbours.
struct ShingleCell {
    double sU, sV, tilt, off, twist, value;
    bool lines;
    double e0[24], eU[24], eV[24]; ///< Distance to the bisector k: e0 - eU * U - eV * V.
};
struct ShingleGrid {
    int i0{}, j0{}, w{}, h{};
    std::vector<ShingleCell> cells;
};

/// A pixel of the loose triangles of a contact layer (TileRequest::contact), `z` far away where there is
/// none.
struct LoosePixel {
    float z, nx, ny, nz, shade, open;
    contact::Loose kind;
};
/// The flat face that is gone at a pixel (contact::Gone), `prism` -1 where none is.
struct GonePixel {
    int prism, slot;
    float depthM;
};

struct PaintContext::Buffers {
    raster::PolygonScanner scanner;
    raster::CoveragePlane cover;
    std::vector<Pixel> gb, lo;       ///< Full-resolution and low-resolution targets.
    std::vector<float> ax, ay, dist; ///< Full resolution: wall normal or direction away from the nearest
                                     ///< edge; distance to the nearest edge of the face.
    std::vector<float> zf, sh, shs, ao, dtop, mn4, mn16;
    std::vector<double> sat;
    std::vector<float> mask, hgt, blurA, blurB, t0, tt;
    std::vector<double> column;
    std::vector<std::uint8_t> written; ///< Surface pixels the rock covers (1); 2 = taken from a neighbour.
    /// OchreV1, full resolution: the distance to the outline of a blind cavity from inside and the y of the
    /// direction away from it; the opening (Data::cavities index + 1, 0 = none) a pixel lies in.
    std::vector<float> inner, innerY;
    std::vector<std::uint32_t> cavity;
    /// OchreV1, full resolution: the peeled patch a pixel lies in or beside (Field::patches index + 1, 0 =
    /// none), whether it lies inside, the nearest edge of its outline (Field::edges index + 1, 0 = out of
    /// reach) and the distance to it, units.
    std::vector<std::uint32_t> peelPatch, peelEdge;
    std::vector<std::uint8_t> peelInside;
    std::vector<float> peelDist;
    /// OchreV1, the visual erosion of the body's front face (painterErosion.cpp): on its lattice the rock (1)
    /// and the air (0), the air the body encloses (1), the nearest air node along the row and in all (index,
    /// -1 none), the intensity of the underside above an air node and the strength (ochre::erosionAt), with
    /// the scratch of the distance transform and the smoothing; at full resolution the distance to the
    /// nearest walk line (units).
    Lattice erosionLattice;
    std::vector<std::uint8_t> rock, enclosed;
    std::vector<int> rowAir, nearAir, envelope;
    std::vector<double> rowSquare, bounds;
    std::vector<float> under, erosion, weight, smoothA, smoothB, walkDist;
    std::vector<LoosePixel> loose;          ///< The tile's pixels, when a contact layer has any there.
    std::vector<GonePixel> gone;            ///< Likewise.
    std::vector<std::uint8_t> contactFaces; ///< Per face: whether the contact layer has maps of it here.
    Lattice volumeLattice, holeLattice;
    KindField volume[8], hole[8];
    ShingleGrid shingles[8];
};
} // namespace prkos::terrain::paint
