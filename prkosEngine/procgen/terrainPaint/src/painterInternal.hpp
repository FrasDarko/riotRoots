// Shared between the source files of the terrain painter (private).
#pragma once
#include "painterBuffers.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"

namespace prkos::terrain::paint {
/// A raster target: w x h pixels; ax / ay (wall normals) may be null.
struct Target {
    Pixel* px;
    int w, h;
    float* ax;
    float* ay;
};
/// Draw the scene into a target at S pixels per world unit, (ox, oy) = world point at its top-left. With a
/// coverage plane, also cover its samples; the plane's pixel (0, 0) is the target's pixel (coverX, coverY).
void rasterise(const PreparedScene::Data& d, PaintContext::Buffers& b, const Target& t, double S, double ox,
               double oy, raster::CoveragePlane* cover, int coverX, int coverY);
void volumeField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                 int cw, int ch);
void holeField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy, int cw,
               int ch);
/// The plates of a kind (step 2c) over a part of the rib frame: their seeds and constants.
void shingleGrid(ShingleGrid& g, const scene::Shingles& C, int salt, double uMin, double uMax, double vMin,
                 double vMax);
/// The salt of the plates of a kind.
inline int shingleSalt(int kind) {
    return 0x5a17 + kind * 7919;
}
/// The joint of a plate nearest to the rib frame point (u, v): the two plates, the distance to it and its
/// normal towards the neighbour. Null plates: outside the prepared part of the frame.
struct ShingleJoint {
    const ShingleCell *plate{}, *neighbour{};
    double distance{}, gu{}, gv{};
};
ShingleJoint shingleJoint(ShingleGrid& g, const scene::Shingles& C, double u, double v);

/// OchreV1: the peeled rock of a scene, taken from `previous` when nothing it depends on has changed.
void preparePeels(PreparedScene::Data& d, const scene::Scene& scene, const PreparedScene::Data* previous);
/// OchreV1: which patch of peeled rock every pixel of a w x h target lies in or beside (b.peelPatch ...).
void peelField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy, int w,
               int h);
/// The peeled rock at a pixel: its relief, the signed distance to the outline (metres, positive inside; only
/// near it) and the slopes of the height along x and y.
struct PeelPixel {
    peel::Relief relief;
    double distanceM{}, slopeX{}, slopeY{};
};
/// @param j The pixel of b.peelPatch; (wx, wy) its world point.
PeelPixel peelPixel(const PreparedScene::Data& d, const PaintContext::Buffers& b, size_t j, double S,
                    double wx, double wy);
/// A distance no field reaches (world units).
inline constexpr float NO_DISTANCE = 1e30f;
/// OchreV1: the strength of the visual erosion of the body's front face over the view (cw x ch pixels at S,
/// top-left (ox, oy)) on the lattice b.erosionLattice (b.erosion), from where the air lies around the rock.
void erosionField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                  int cw, int ch);
/// OchreV1: the distance of every pixel of a w x h target to the nearest walk line, as far as the erosion's
/// band along them reaches (b.walkDist; NO_DISTANCE farther).
void walkDistance(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                  int w, int h);

/// @brief Distance of the pixels of a w x h target to the edges of a shape, from the side of the solid.
/// @details Step 2 of the reference draws this with Canvas2D: a band of width R with a linear gradient along
/// every edge and a disc with a radial gradient at every reflex vertex, combined by the per-pixel minimum.
/// Here the same regions are scanned and the distance is computed per pixel centre, exactly (no 8-bit steps,
/// no dithering, no anti-aliased seams between the bands): `update(index, distance, dirX, dirY)` is called
/// for every pixel of a band or a vertex sector; (dirX, dirY) = unit vector from the nearest point of the
/// edge to the pixel. The caller keeps the minimum.
template <class Update>
void scatterDistance(const PreparedScene::Data& d, const DistanceShape& shape, double S, double ox, double oy,
                     int w, int h, Update&& update) {
    const double R = shape.radius, vx0 = ox, vy0 = oy, vx1 = ox + w / S, vy1 = oy + h / S;
    if (shape.bbox[2] + R < vx0 || shape.bbox[0] - R > vx1 || shape.bbox[3] + R < vy0 ||
        shape.bbox[1] - R > vy1) {
        return;
    }
    const size_t stride = static_cast<size_t>(w);
    const double wx0 = ox + 0.5 / S;
    for (std::uint32_t ei = shape.edgeBegin; ei < shape.edgeEnd; ei++) {
        const DistanceEdge& e = d.edges[ei];
        if (std::max(e.x0, e.x1) + R < vx0 || std::min(e.x0, e.x1) - R > vx1 ||
            std::max(e.y0, e.y1) + R < vy0 || std::min(e.y0, e.y1) - R > vy1) {
            continue;
        }
        // the band on the inner side of the edge: the distance to the edge's line
        {
            const double X[4] = {(e.x0 - ox) * S, (e.x1 - ox) * S, (e.x1 + e.ix * R - ox) * S,
                                 (e.x0 + e.ix * R - ox) * S};
            const double Y[4] = {(e.y0 - oy) * S, (e.y1 - oy) * S, (e.y1 + e.iy * R - oy) * S,
                                 (e.y0 + e.iy * R - oy) * S};
            const double step = e.ix / S;
            raster::scanConvex(X, Y, 4, 0.5, 1.0, h, [&](int row, double xa, double xb) {
                const int xs = raster::centreStart(xa, w), xe = raster::centreStart(xb, w);
                const double sRow = (wx0 - e.x0) * e.ix + (oy + (row + 0.5) / S - e.y0) * e.iy;
                const size_t at = static_cast<size_t>(row) * stride;
                for (int x = xs; x < xe; x++) {
                    const double s = sRow + x * step;
                    update(at + static_cast<size_t>(x), s < 0 ? 0 : s, e.ix, e.iy);
                }
            });
        }
        if (!e.reflex1) {
            continue;
        }
        // the sector around a reflex vertex, between the inner normals of its two edges: the distance to the
        // vertex. Scanned as the kite (vertex, R n0, where the tangents meet, R n1), or the whole square
        // around the vertex when the corner is sharp (a distance to the vertex is never too small, and the
        // caller keeps the minimum).
        double bx = e.ix + e.wx, by = e.iy + e.wy;
        const double bl = std::sqrt(bx * bx + by * by);
        double X[4], Y[4];
        const double cosHalf = bl > 1e-9 ? (bx * e.ix + by * e.iy) / bl : 0;
        if (cosHalf > 0.5) {
            bx /= bl;
            by /= bl;
            const double far = R / cosHalf;
            const double qx[4] = {e.x1, e.x1 + e.ix * R, e.x1 + bx * far, e.x1 + e.wx * R};
            const double qy[4] = {e.y1, e.y1 + e.iy * R, e.y1 + by * far, e.y1 + e.wy * R};
            for (int i = 0; i < 4; i++) {
                X[i] = (qx[i] - ox) * S;
                Y[i] = (qy[i] - oy) * S;
            }
        } else {
            const double qx[4] = {e.x1 - R, e.x1 + R, e.x1 + R, e.x1 - R},
                         qy[4] = {e.y1 - R, e.y1 - R, e.y1 + R, e.y1 + R};
            for (int i = 0; i < 4; i++) {
                X[i] = (qx[i] - ox) * S;
                Y[i] = (qy[i] - oy) * S;
            }
        }
        raster::scanConvex(X, Y, 4, 0.5, 1.0, h, [&](int row, double xa, double xb) {
            const int xs = raster::centreStart(xa, w), xe = raster::centreStart(xb, w);
            const double dy = oy + (row + 0.5) / S - e.y1;
            const size_t at = static_cast<size_t>(row) * stride;
            for (int x = xs; x < xe; x++) {
                const double dx = wx0 + x / S - e.x1, dd = std::sqrt(dx * dx + dy * dy);
                if (dd >= R || dd < 1e-9) {
                    continue;
                }
                update(at + static_cast<size_t>(x), dd, dx / dd, dy / dd);
            }
        });
    }
}
} // namespace prkos::terrain::paint
