// paintTile(): one tile of the 2.5D scene, deferred "clay" shading and the material. Follows `render()` of
// src/render/gbuffer.js step by step (see ARCHITECTURE.md of terrainGen, section 6); the Canvas2D parts
// are replaced by the scanners of raster.hpp. Deliberate deviations are marked "DEVIATION" where they
// happen and listed in README.md.
#include "painterContact.hpp"
#include "painterInternal.hpp"
#include "surfaceGeometry.hpp"

#include "prkos/procgen/terrain/core.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace prkos::terrain::paint {
namespace {
using Data = PreparedScene::Data;
using Buffers = PaintContext::Buffers;

constexpr double ZFAR = 160;
constexpr double BIAS = 1.6;         // shadow bias (world units)
constexpr double REACH = 200;        // the longest shadow (world units along the screen)
constexpr double RELIEF_HEIGHT = 12; // largest bulge of a relief (world units)

double milliseconds(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
}
std::uint8_t toByte(double v) {
    return static_cast<std::uint8_t>(v <= 0 ? 0 : v >= 255 ? 255 : v + 0.5);
}
std::uint16_t toWord(double v) {
    return static_cast<std::uint16_t>(v <= 0 ? 0 : v >= 65535 ? 65535 : v + 0.5);
}

// Relief (step 2): slope dh/dd of the rounded edge at distance d from the edge; height h(d) = H *
// sqrt(1 - (1 - d / R)^2) for d < R, H beyond.
// DEVIATION: the reference takes pixel differences of h inside the face (the anti-aliased outermost row left
// out, a forward difference next to it, central ones further in, then a 3 x 3 mean), so its slope depends
// on the zoom: at its calibration scale (0.906 px per world unit) the steep first unit of the profile never
// shows, zoomed in the edges get steeper. Here the slope is the difference quotient of h over one world unit
// taken at max(d, 1.25) (forward at the edge, central from 2.25 on): what the reference computes at its
// calibration scale, at every scale. The direction is exact (away from the nearest edge point).
double reliefSlope(double dist, double R, double H) {
    const double e = 1.25, w = 1;
    const auto height = [R, H](double x) {
        if (x >= R) {
            return H;
        }
        const double u = 1 - x / R;
        return H * std::sqrt(std::max(0.0, 1 - u * u));
    };
    const double dd = std::max(dist, e), lower = dd - std::min(w, dd - e);
    return (height(dd + w) - height(lower)) / (dd + w - lower);
}

// The plate at the rib frame point (u, v); lu, lv, lz = light direction in the frame.
// Writes out = [dh/du, dh/dv, value factor, shadow].
void shingleAt(ShingleGrid& g, const scene::Shingles& C, double u, double v, double lu, double lv, double lz,
               double out[4]) {
    const double L = C.size[0], W = C.size[1];
    out[0] = out[1] = out[3] = 0;
    out[2] = 1;
    const ShingleJoint joint = shingleJoint(g, C, u, v);
    if (!joint.plate) {
        return; // outside the prepared part of the frame (cannot happen for a pixel of the tile)
    }
    const ShingleCell &m = *joint.plate, &nb = *joint.neighbour;
    const double bw = joint.distance, gu = joint.gu, gv = joint.gv;
    const double dh = (m.tilt * (v - m.sV * W) + m.twist * (u - m.sU * L) + m.off) -
                      (nb.tilt * (v - nb.sV * W) + nb.twist * (u - nb.sU * L) + nb.off);
    double du = m.twist, dv = m.tilt, val = m.value, shd = 0;
    if (dh > 0) {
        if (bw < C.bevel) {
            const double sl = 2 * std::min(dh, C.step) * (1 - bw / C.bevel) / C.bevel;
            du -= sl * gu;
            dv -= sl * gv;
        }
    } else {
        const double st = std::min(-dh, C.step);
        if (bw < C.seam) {
            val *= 1 - C.seamDark * (1 - bw / C.seam) * st / C.step;
        }
        const double t = lu * gu + lv * gv;
        if (t > 0 && C.shade != 0) {
            const double ws = st * t / std::max(0.1, lz);
            shd = C.shade * std::max(0.0, std::min(1.0, ws - bw));
        }
    }
    out[0] = du;
    out[1] = dv;
    out[2] = val;
    out[3] = shd;
}

// bilinear sample of a field of a lattice at the world point (wx, wy)
struct Tap {
    size_t i;
    float w00, w10, w01, w11;
};
inline Tap tapOf(const Lattice& L, double wx, double wy) {
    const double vx = std::max(0.0, std::min(L.w - 1.001, (wx - L.x0) * L.scale - 0.5));
    const double vy = std::max(0.0, std::min(L.h - 1.001, (wy - L.y0) * L.scale - 0.5));
    const int ix = static_cast<int>(vx), iy = static_cast<int>(vy);
    const double tx = vx - ix, ty = vy - iy;
    return {static_cast<size_t>(iy) * static_cast<size_t>(L.w) + static_cast<size_t>(ix),
            static_cast<float>((1 - tx) * (1 - ty)), static_cast<float>(tx * (1 - ty)),
            static_cast<float>((1 - tx) * ty), static_cast<float>(tx * ty)};
}
template <class T> inline double tapValue(const std::vector<T>& a, const Tap& t, size_t stride) {
    return a[t.i] * t.w00 + a[t.i + 1] * t.w10 + a[t.i + stride] * t.w01 + a[t.i + stride + 1] * t.w11;
}
// Step 4, the shadows the scene casts: a ray from every low resolution texel of [x0l, x1l) x [y0l, y1l)
// towards the light, softened (b.sh, b.shs).
void castShadows(const Data& d, Buffers& b, const Lattice& LL, int x0l, int y0l, int x1l, int y1l, double sdx,
                 double sdy, double dzStep, double reach, double Rmax) {
    const int lw = LL.w, lh = LL.h;
    const size_t NL = LL.size(), slw = static_cast<size_t>(lw);
    const std::vector<float>& zf = b.zf;
    const double zMin = d.zMin - Rmax;
    const int maxSteps = static_cast<int>(std::ceil(reach));
    // hierarchical minimum depth (blocks of 16 and 4 pixels): a block whose nearest part is not in front of
    // the ray cannot shadow it now or later (the ray only moves towards the viewer), so the ray jumps to the
    // last sample inside that block. Gives the same result as testing every step.
    const int bw16 = (lw >> 4) + 1, bw4 = (lw >> 2) + 1;
    const float inf = std::numeric_limits<float>::infinity();
    b.mn16.assign(static_cast<size_t>(bw16) * static_cast<size_t>((lh >> 4) + 1), inf);
    b.mn4.assign(static_cast<size_t>(bw4) * static_cast<size_t>((lh >> 2) + 1), inf);
    for (int y = 0; y < lh; y++) {
        for (int x = 0; x < lw; x++) {
            const float z = zf[static_cast<size_t>(y) * slw + static_cast<size_t>(x)];
            if (z != z) {
                continue;
            }
            float& k4 =
                b.mn4[static_cast<size_t>(y >> 2) * static_cast<size_t>(bw4) + static_cast<size_t>(x >> 2)];
            float& k16 =
                b.mn16[static_cast<size_t>(y >> 4) * static_cast<size_t>(bw16) + static_cast<size_t>(x >> 4)];
            k4 = std::min(k4, z);
            k16 = std::min(k16, z);
        }
    }
    b.sh.assign(NL, 0.0f);
    {
        const double ix = sdx != 0 ? 1 / sdx : 0, iy = sdy != 0 ? 1 / sdy : 0;
        for (int y = y0l; y < y1l; y++) {
            for (int x = x0l; x < x1l; x++) {
                const size_t i = static_cast<size_t>(y) * slw + static_cast<size_t>(x);
                const float z0 = zf[i];
                if (z0 != z0) {
                    continue;
                }
                double fx = x + 0.5, fy = y + 0.5, zr = z0;
                int s = 0;
                while (s < maxSteps) {
                    fx += sdx;
                    fy += sdy;
                    zr -= dzStep;
                    s++;
                    if (zr < zMin - 1 || fx < 0 || fy < 0 || fx >= lw || fy >= lh) {
                        break;
                    }
                    const int px = static_cast<int>(fx), py = static_cast<int>(fy);
                    const double lim = zr - BIAS;
                    int size = 0;
                    if (b.mn16[static_cast<size_t>(py >> 4) * static_cast<size_t>(bw16) +
                               static_cast<size_t>(px >> 4)] >= lim) {
                        size = 16;
                    } else if (b.mn4[static_cast<size_t>(py >> 2) * static_cast<size_t>(bw4) +
                                     static_cast<size_t>(px >> 2)] >= lim) {
                        size = 4;
                    }
                    if (size) { // empty for this ray: jump to the last sample still inside the block
                        const int bx0 = px & -size, by0 = py & -size;
                        const double tx = sdx < 0 ? (bx0 - fx) * ix : sdx > 0 ? (bx0 + size - fx) * ix : 1e9;
                        const double ty = sdy < 0 ? (by0 - fy) * iy : sdy > 0 ? (by0 + size - fy) * iy : 1e9;
                        int n = static_cast<int>(std::ceil(tx < ty ? tx : ty)) - 1;
                        if (n > maxSteps - s) {
                            n = maxSteps - s;
                        }
                        if (n > 0) {
                            fx += n * sdx;
                            fy += n * sdy;
                            zr -= n * dzStep;
                            s += n;
                        }
                        continue;
                    }
                    const float zq = zf[static_cast<size_t>(py) * slw + static_cast<size_t>(px)];
                    if (zq == zq && zq < lim) {
                        b.sh[i] = 1;
                        break;
                    }
                }
            }
        }
    }
    // soften the shadow edge (box 3x3)
    b.shs.assign(NL, 0.0f);
    for (int y = y0l; y < y1l; y++) {
        for (int x = x0l; x < x1l; x++) {
            float s = 0;
            int n = 0;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    const int xx = x + dx, yy = y + dy;
                    if (xx < 0 || yy < 0 || xx >= lw || yy >= lh) {
                        continue;
                    }
                    s += b.sh[static_cast<size_t>(yy) * slw + static_cast<size_t>(xx)];
                    n++;
                }
            }
            b.shs[static_cast<size_t>(y) * slw + static_cast<size_t>(x)] = s / static_cast<float>(n);
        }
    }
}

// Mode::Mask: one mask of the OchreV1 look at the rock's point (x, y) as numbers, unlit. `erosion`: the
// strength of the visual erosion there; `traces`: the contact layer there; `peels`: whether rock can peel off
// there, and `bare` its peeled rock; `inside`: the opening the pixel lies in (Data::cavities index + 1), 0
// for none.
void paintMask(const ochre::Look& look, const Data& d, MaskView view, const ochre::Masks& m, double erosion,
               const contact::Sample& traces, bool peels, const PeelPixel& bare, std::uint32_t inside,
               double x, double y, std::uint8_t* o) {
    const auto put = [o](double r, double g, double b) {
        o[0] = toByte(r * 255);
        o[1] = toByte(g * 255);
        o[2] = toByte(b * 255);
    };
    const auto fixed = [o](const std::array<std::uint8_t, 3>& c) { std::copy_n(c.begin(), 3, o); };
    const CavityInfo* cavity = inside ? &d.cavities[inside - 1] : nullptr;
    switch (view) {
    case MaskView::Compactness: {
        const double C = look.compactness(x, y).C;
        put(C, C, C);
        return;
    }
    case MaskView::Zones:
        fixed(MASK_COLOURS[static_cast<size_t>(visual::zoneOf(look.compactness(x, y).C))]);
        return;
    case MaskView::Openings:
        fixed(cavity ? MASK_COLOURS[4 + static_cast<size_t>(cavity->kind)] : MASK_ROCK);
        return;
    case MaskView::Depth:
        if (!cavity) {
            fixed(MASK_ROCK);
        } else if (cavity->kind == CavityKind::Through) {
            fixed(MASK_COLOURS[4]);
        } else {
            const double g = std::min(1.0, cavity->depth / 48);
            put(g, g, g);
        }
        return;
    case MaskView::Pigment:
        put(m.paint, m.oxide, m.cut);
        return;
    case MaskView::Exposure:
        put(m.E, m.wet, m.groove);
        return;
    case MaskView::Erosion:
        put(erosion, 0.5 + 0.5 * m.worn, 0);
        return;
    case MaskView::Contact:
        put(std::max(traces.excavation, traces.erosion), traces.sediment, traces.minerals);
        return;
    case MaskView::PeelKind:
        fixed(!peels                   ? std::array<std::uint8_t, 3>{}
              : bare.relief.cut >= 0.5 ? MASK_COLOURS[1 + static_cast<size_t>(bare.relief.kind)]
                                       : MASK_ROCK);
        return;
    case MaskView::PeelDistance: {
        const double g = bare.relief.kind < 0 ? 0 : 0.5 + bare.distanceM / 0.2;
        put(g, g, g);
        return;
    }
    case MaskView::PeelHeight: {
        const double g = 0.5 + bare.relief.height / 0.08;
        put(g, g, g);
        return;
    }
    case MaskView::Normal: // (written where the normal and the albedo are known)
    case MaskView::Regions:
    case MaskView::Hardness:
    case MaskView::Fractures:
    case MaskView::Runoff:
    case MaskView::FinishIntensity:
    case MaskView::DepthGrid:
    case MaskView::TileLevel:
    case MaskView::Albedo:
        return;
    }
}
} // namespace

// SHINGLES (step 2c): the plates of a kind over the part of the rib frame a tile covers. The reference hashes
// 33 grid cells per pixel; the seeds and the bisectors of a cell are the same for every pixel, so they are
// computed once per tile and cell (the bisectors when a cell is first the nearest).
void shingleGrid(ShingleGrid& g, const scene::Shingles& C, int salt, double uMin, double uMax, double vMin,
                 double vMax) {
    const double L = C.size[0], W = C.size[1], J = C.jitter;
    g.i0 = static_cast<int>(std::floor(uMin / L)) - 3;
    g.j0 = static_cast<int>(std::floor(vMin / W)) - 3;
    g.w = static_cast<int>(std::floor(uMax / L)) + 4 - g.i0;
    g.h = static_cast<int>(std::floor(vMax / W)) + 4 - g.j0;
    g.cells.resize(static_cast<size_t>(g.w) * static_cast<size_t>(g.h));
    for (int j = 0; j < g.h; j++) {
        for (int i = 0; i < g.w; i++) {
            // (cells: per seed hash h bits 0-9 / 10-19 = jitter u / v, 20-25 = tilt, 26-31 = offset; a second
            // hash: value, twist)
            const int ci = g.i0 + i, cj = g.j0 + j;
            const std::uint32_t h = core::ihash(ci, cj, salt), h2 = core::ihash(ci, cj, salt + 1);
            ShingleCell& c =
                g.cells[static_cast<size_t>(j) * static_cast<size_t>(g.w) + static_cast<size_t>(i)];
            c.sU = ci + 0.5 + J * ((h & 1023u) / 1023.0 - 0.5);
            c.sV = cj + 0.5 + J * (((h >> 10) & 1023u) / 1023.0 - 0.5);
            c.tilt = C.tilt + C.tiltJitter * (((h >> 20) & 63u) / 31.5 - 1);
            c.off = C.offset * (((h >> 26) & 63u) / 31.5 - 1);
            c.twist = C.twist * (((h2 >> 10) & 1023u) / 511.5 - 1);
            c.value = 1 + C.value * ((h2 & 1023u) / 511.5 - 1);
            c.lines = false;
        }
    }
}
ShingleJoint shingleJoint(ShingleGrid& g, const scene::Shingles& C, double u, double v) {
    const double L = C.size[0], W = C.size[1], U = u / L, V = v / W;
    const int iu = static_cast<int>(std::floor(U)) - g.i0, iv = static_cast<int>(std::floor(V)) - g.j0;
    if (iu < 3 || iv < 3 || iu >= g.w - 3 || iv >= g.h - 3) {
        return {}; // outside the prepared part of the frame
    }
    const size_t gw = static_cast<size_t>(g.w);
    // pass 1: the nearest seed (in the scaled frame; seeds stay inside their cells)
    double bd = 1e9;
    int mi = 0, mj = 0;
    for (int dj = -1; dj <= 1; dj++) {
        for (int di = -1; di <= 1; di++) {
            const ShingleCell& c = g.cells[static_cast<size_t>(iv + dj) * gw + static_cast<size_t>(iu + di)];
            const double dd = (c.sU - U) * (c.sU - U) + (c.sV - V) * (c.sV - V);
            if (dd < bd) {
                bd = dd;
                mi = iu + di;
                mj = iv + dj;
            }
        }
    }
    ShingleCell& m = g.cells[static_cast<size_t>(mj) * gw + static_cast<size_t>(mi)];
    if (!m.lines) {
        int k = 0;
        for (int dj = -2; dj <= 2; dj++) {
            for (int di = -2; di <= 2; di++) {
                if (!di && !dj) {
                    continue;
                }
                const ShingleCell& c =
                    g.cells[static_cast<size_t>(mj + dj) * gw + static_cast<size_t>(mi + di)];
                const double dU = c.sU - m.sU, dV = c.sV - m.sV, dl = std::sqrt(dU * dU + dV * dV);
                if (dl < 1e-6) {
                    m.e0[k] = 1e18;
                    m.eU[k] = m.eV[k] = 0;
                } else {
                    m.eU[k] = dU / dl;
                    m.eV[k] = dV / dl;
                    m.e0[k] = ((m.sU + c.sU) / 2 * dU + (m.sV + c.sV) / 2 * dV) / dl;
                }
                k++;
            }
        }
        m.lines = true;
    }
    // pass 2: the nearest cell edge (distance to the bisector) and the neighbour behind it
    double eb = 1e9;
    int best = 0;
    for (int k = 0; k < 24; k++) {
        const double bk = m.e0[k] - m.eU[k] * U - m.eV[k] * V;
        if (bk < eb) {
            eb = bk;
            best = k;
        }
    }
    const int slot = best < 12 ? best : best + 1; // (the 5 x 5 block without its centre)
    const ShingleCell& nb =
        g.cells[static_cast<size_t>(mj + slot / 5 - 2) * gw + static_cast<size_t>(mi + slot % 5 - 2)];
    // the edge in the world frame: normal (towards the neighbour) and distance
    double gu = m.eU[best] / L, gv = m.eV[best] / W;
    const double gl0 = std::sqrt(gu * gu + gv * gv), gl = gl0 != 0 ? gl0 : 1;
    gu /= gl;
    gv /= gl;
    return {&m, &nb, eb / gl, gu, gv};
}

PaintContext::PaintContext() : owned(std::make_unique<Buffers>()) {}
PaintContext::~PaintContext() = default;

ShadowRay shadowRay(const std::array<double, 3>& light, const Projection& projection) {
    // as step 4: the screen motion per unit along the light, the ray depth decreasing by lz per unit
    const double lx = light[0], ly = light[1], lz = light[2];
    const double sdx = lx - projection.px * lz, sdy = ly + projection.py * lz;
    const double sl0 = std::sqrt(sdx * sdx + sdy * sdy), sl = sl0 != 0 ? sl0 : 1;
    return {{sdx / sl, sdy / sl, lz / sl}, BIAS, REACH};
}

// The light scattered by exposed sandstone softens the distant cast shadow.
static double bedFill(const Data& d) {
    return d.ochre && d.plan && d.finish.paintsRock() && d.finish.strata.enabled
               ? .602 * d.finish.strength * d.finish.rockStrength.value_or(1)
               : 0.;
}

Shading shading(const PreparedScene& prepared) {
    Shading s;
    const Data* data = prepared.data();
    if (!data) {
        return s;
    }
    const Data& d = *data;
    s.light = d.light;
    s.ambient = d.ambient;
    s.diffuse = d.diffuse;
    s.shadow = d.shadow;
    s.bounce = d.bounceAmount;
    s.bounceColour = d.bounceColour;
    s.sky = d.skyAmount;
    s.skyRim = d.skyRim;
    s.skyRimPower = d.skyRimPower;
    s.skyColour = d.skyColour;
    if (d.style.holeDepth && !d.holes.empty()) { // as the painter: hole light only where there are holes
        const scene::HoleDepth& h = *d.style.holeDepth;
        s.holeSky = h.sky;
        s.holeUp = h.up;
        s.holeAmbient = h.ambient;
        s.holeCool = h.cool;
        s.holeGrey = h.grey;
    }
    s.holeColour = d.holeColour;
    s.toonSteps = d.toonSteps;
    s.toonSoft = d.toonSoft;
    s.material = d.material;
    s.ochre = d.ochre.has_value();
    s.bedFill = bedFill(d);
    s.rockRim = d.ochre ? toByte(255 * d.ochre->params().highlights) / 255. : 0;
    s.shadows = shadowRay(d.light, d.proj);
    s.nearest = d.zMin - d.reliefMax;
    s.zMin = d.zMin;
    return s;
}

namespace {
// paintTile() and paintSurface(): exactly one of `picture` and `surface` is given.
void paint(const PreparedScene& prepared, const TileRequest& view, PaintContext& context, Image* picture,
           Surface* surface) {
    const Data* data = prepared.data();
    if (!data) {
        throw std::invalid_argument("paintTile: the scene is not prepared");
    }
    const Data& d = *data;
    const double S = view.pixelsPerUnit, ox = view.worldX, oy = view.worldY;
    if (!(S > 0) || !std::isfinite(S) || !(view.worldWidth > 0) || !(view.worldHeight > 0) ||
        !std::isfinite(ox) || !std::isfinite(oy) || !(view.worldWidth * S < 32768) ||
        !(view.worldHeight * S < 32768)) {
        throw std::invalid_argument(
            "paintTile: the scale and the size of a tile must be positive and finite");
    }
    Buffers& b = context.buffers();
    const Material* MAT = view.mode == Mode::Material ? d.material : nullptr;
    // the OchreV1 look: its pigment instead of a material, or one of its masks (Mode::Mask)
    const bool maskView = view.mode == Mode::Mask && (d.ochre || (d.plan && view.mask >= MaskView::Regions));
    const ochre::Look* OC = d.ochre && (view.mode == Mode::Material || maskView) ? &*d.ochre : nullptr;
    const bool lateMask = maskView && view.mask >= MaskView::Normal;
    const int cw = std::max(1, static_cast<int>(jsm::round(view.worldWidth * S)));
    const int ch = std::max(1, static_cast<int>(jsm::round(view.worldHeight * S)));
    const size_t outSize = static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4;
    if (picture) {
        picture->width = cw;
        picture->height = ch;
        picture->rgba.assign(outSize, 0);
    } else {
        surface->width = cw;
        surface->height = ch;
        surface->geometry.assign(outSize, 0);
        surface->light.assign(outSize, 0);
        surface->material.assign(outSize, 0);
        b.written.assign(outSize / 4, 0);
    }
    auto clock = std::chrono::steady_clock::now();
    const auto start = clock;
    const auto lap = [&clock](double& slot) {
        const auto now = std::chrono::steady_clock::now();
        slot = milliseconds(clock, now);
        clock = now;
    };

    // ---- step 1: full resolution G-buffer with a margin (neighbours for the contact lines)
    const double Rmax = d.reliefMax;
    // (the margin: the reach of the contact line, plus the one pixel an edge pixel may borrow its face from)
    const int inkR = static_cast<int>(std::max(1.0, std::min(4.0, jsm::round(0.9 * S)))); // ~0.9 world units
    const int mr = inkR + 1;
    const int fw = cw + 2 * mr, fh = ch + 2 * mr;
    const double fox = ox - mr / S, foy = oy - mr / S;
    const size_t NF = static_cast<size_t>(fw) * static_cast<size_t>(fh), sfw = static_cast<size_t>(fw);
    b.gb.assign(NF, Pixel{0, 0});
    b.ax.resize(NF);
    b.ay.resize(NF);
    b.cover.reset(cw, ch);
    rasterise(d, b, Target{b.gb.data(), fw, fh, b.ax.data(), b.ay.data()}, S, fox, foy, &b.cover, mr, mr);

    const ContactTile contacts(OC ? view.contact : nullptr, d, b, S, ox, oy, cw, ch);
    if (view.mode != Mode::Parts)
        sculpt(d, Target{b.gb.data(), fw, fh, b.ax.data(), b.ay.data()}, S, fox, foy, contacts);

    // shadow rays: screen motion per unit along the light; the ray depth decreases by lz per unit
    const double lx = d.light[0], ly = d.light[1], lz = d.light[2], ppx = d.proj.px, ppy = d.proj.py;
    double sdx = lx - ppx * lz, sdy = ly + ppy * lz;
    const double sl0 = std::sqrt(sdx * sdx + sdy * sdy), sl = sl0 != 0 ? sl0 : 1;
    sdx /= sl;
    sdy /= sl;

    // ---- step 3: low resolution depth for shadows and AO, with a wide margin on the side of the light
    // (occluders that cast shadows into the view) and a small one elsewhere (AO radius, relief); up to 2 px
    // per world unit: when zoomed in the tile covers less world, so the cost stays similar (and above the
    // view at least the longest drip of the material: drips start at top edges above the view)
    // DEVIATION: the small margin is at least 34 units (the reference: 12), the radius of the large AO, and
    // the target lies on a lattice fixed in the world: the reference's AO boxes are cut off by the target's
    // border, differently in every tile.
    // (without cast shadows the light's side needs no more margin than the others)
    const bool cast = picture && view.shadows;
    const double scatter = OC ? bedFill(d) : 0;
    const double Ss = std::min(S, 2.0), M = cast ? REACH : 0, m = std::max({12.0, std::ceil(Rmax) + 4, 34.0});
    const double mDrip = MAT && MAT->dripAmount != 0 ? std::ceil(1.7 * MAT->dripLen) + 2 : 0;
    const double mx0 = std::max(sdx < -0.05 ? M : m, m), mx1 = std::max(sdx > 0.05 ? M : m, m),
                 my0 = std::max({sdy < -0.05 ? M : m, m, mDrip}), my1 = std::max(sdy > 0.05 ? M : m, m);
    Lattice LL;
    LL.cover(Ss, ox - mx0, oy - my0, ox + cw / S + mx1, oy + ch / S + my1);
    const int lw = LL.w, lh = LL.h;
    const double lox = LL.x0, loy = LL.y0;
    const size_t NL = LL.size(), slw = static_cast<size_t>(lw);
    b.lo.assign(NL, Pixel{0, 0});
    rasterise(d, b, Target{b.lo.data(), lw, lh, nullptr, nullptr}, Ss, lox, loy, nullptr, 0, 0);
    if (view.mode != Mode::Parts)
        sculpt(d, Target{b.lo.data(), lw, lh, nullptr, nullptr}, Ss, lox, loy, contacts);
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    b.zf.resize(NL);
    for (size_t i = 0; i < NL; i++) {
        b.zf[i] = b.lo[i].face ? b.lo[i].z : NaN;
    }
    const std::vector<float>& zf = b.zf;
    lap(context.stats.raster);

    // ---- step 2: relief. The distance of every front-face pixel to the edges of its own face (and the
    // direction away from them), only where the face owns the pixel: a part in front does not round the face
    // behind it. Shadows and AO use the flat faces; the relief only shapes the shading.
    b.dist.assign(NF, NO_DISTANCE);
    if (Rmax > 0) {
        const double vx1 = fox + fw / S, vy1 = foy + fh / S;
        for (const PreparedPrism& p : d.prisms) {
            if (p.bbox[2] < fox || p.bbox[0] > vx1 || p.bbox[3] < foy || p.bbox[1] > vy1) {
                continue;
            }
            for (std::uint32_t r = p.reliefBegin; r < p.reliefEnd; r++) {
                const DistanceShape& shape = d.relief[r];
                const std::uint32_t face = shape.face;
                scatterDistance(d, shape, S, fox, foy, fw, fh,
                                [&](size_t i, double dist, double dirX, double dirY) {
                                    if (b.gb[i].face == face && dist < b.dist[i]) {
                                        b.dist[i] = static_cast<float>(dist);
                                        b.ax[i] = static_cast<float>(dirX);
                                        b.ay[i] = static_cast<float>(dirY);
                                    }
                                });
            }
        }
    }
    lap(context.stats.relief);
    volumeField(d, b, S, ox, oy, cw, ch);
    holeField(d, b, S, ox, oy, cw, ch);
    // OchreV1: the strength of the visual erosion of the body's front face, and the walk lines where it ends
    const bool walking = OC && !d.walk.empty();
    if (OC) {
        erosionField(d, b, S, ox, oy, cw, ch);
    }
    if (walking) {
        walkDistance(d, b, S, fox, foy, fw, fh);
    }
    const size_t ew = static_cast<size_t>(b.erosionLattice.w);
    const bool peeling = d.peels && (OC || d.plan || view.mode == Mode::Clay); // (its relief also in clay)
    if (peeling) {
        peelField(d, b, S, fox, foy, fw, fh);
    }
    lap(context.stats.fields);

    // ---- step 4: shadows. Only the part under the output (+ the blur border) needs shadow and AO values
    const int x0l = std::max(0, static_cast<int>(std::floor((ox - lox) * Ss)) - 3);
    const int y0l = std::max(0, static_cast<int>(std::floor((oy - loy) * Ss)) - 3);
    const int x1l = std::min(lw, static_cast<int>(std::ceil((ox + cw / S - lox) * Ss)) + 3);
    const int y1l = std::min(lh, static_cast<int>(std::ceil((oy + ch / S - loy) * Ss)) + 3);
    if (!cast) {
        b.shs.assign(NL, 0.0f);
    } else {
        castShadows(d, b, LL, x0l, y0l, x1l, y1l, sdx, sdy, (lz / sl) / Ss, M * Ss, Rmax);
    }
    lap(context.stats.shadow);

    // ---- step 5: AO: depth against the blurred depth around it (summed-area table, empty = far)
    // small AO (radius 9) and large AO (radius 32: value masses - recessed parts of a formation darker)
    const int ra = static_cast<int>(std::max(1.0, jsm::round(9 * Ss))),
              rb = static_cast<int>(std::max(2.0, jsm::round(32 * Ss)));
    const double aoL = d.style.aoLarge;
    b.ao.assign(NL, 1.0f);
    {
        // (the table only over the texels the boxes of the computed part reach)
        const int tx0 = std::max(0, x0l - rb), ty0 = std::max(0, y0l - rb), tx1 = std::min(lw, x1l + rb + 1),
                  ty1 = std::min(lh, y1l + rb + 1);
        const size_t SW = static_cast<size_t>(tx1 - tx0) + 1;
        b.sat.assign(SW * (static_cast<size_t>(ty1 - ty0) + 1), 0.0);
        for (int y = ty0; y < ty1; y++) {
            double row = 0;
            const double* above = b.sat.data() + static_cast<size_t>(y - ty0) * SW;
            double* line = b.sat.data() + static_cast<size_t>(y - ty0 + 1) * SW;
            const float* zl = zf.data() + static_cast<size_t>(y) * slw;
            for (int x = tx0; x < tx1; x++) {
                const float z = zl[x];
                row += z == z ? z : ZFAR;
                line[x - tx0 + 1] = above[x - tx0 + 1] + row;
            }
        }
        const auto boxMean = [&](int x, int y, int r) {
            const int xa = std::max(tx0, x - r) - tx0, xb = std::min(tx1, x + r + 1) - tx0,
                      ya = std::max(ty0, y - r) - ty0, yb = std::min(ty1, y + r + 1) - ty0;
            const double* t = b.sat.data();
            return (t[static_cast<size_t>(yb) * SW + static_cast<size_t>(xb)] -
                    t[static_cast<size_t>(ya) * SW + static_cast<size_t>(xb)] -
                    t[static_cast<size_t>(yb) * SW + static_cast<size_t>(xa)] +
                    t[static_cast<size_t>(ya) * SW + static_cast<size_t>(xa)]) /
                   (static_cast<double>(xb - xa) * (yb - ya));
        };
        for (int y = y0l; y < y1l; y++) {
            for (int x = x0l; x < x1l; x++) {
                const size_t i = static_cast<size_t>(y) * slw + static_cast<size_t>(x);
                const double z = zf[i];
                if (z != z) {
                    continue;
                }
                double a = std::max(0.3, std::min(1.0, 1 - 0.022 * (z - boxMean(x, y, ra))));
                if (aoL != 0) {
                    a *= 1 - aoL * (1 - std::max(0.4, std::min(1.0, 1 - 0.012 * (z - boxMean(x, y, rb)))));
                }
                b.ao[i] = static_cast<float>(a);
            }
        }
    }
    lap(context.stats.ao);

    // ---- step 6: shading at full resolution
    const double amb = d.ambient, dif = d.diffuse, shk = d.shadow;
    // bounce: warm light reflected from the ground, from below (n.y > 0 faces down), without shadows, scaled
    // by AO
    const double bnc = d.bounceAmount;
    const Colour bcol = d.bounceColour;
    // sky: the ambient light is partly the colour of the sky (cool), and faces turned away from the light
    // pick up a rim of it near the silhouette (normal turned sideways, away from the light)
    const double skA = d.skyAmount, skR = d.skyRim, skP = d.skyRimPower;
    const Colour skC = d.skyColour;
    const double lxy0 = std::sqrt(lx * lx + ly * ly), lxy = lxy0 != 0 ? lxy0 : 1;
    // the inner walls of the holes (step 2d): sky light through the hole, the tunnel's own shadow
    const scene::HoleDepth* HD = d.style.holeDepth && !d.holes.empty() ? &*d.style.holeDepth : nullptr;
    const double hdSky = HD ? HD->sky : 0, hdShade = HD ? HD->shade : 0, hdUp = HD ? HD->up : 0,
                 hdAmb = HD ? HD->ambient : 0;
    const double hdCool = HD ? HD->cool : 0, hdGrey = HD ? HD->grey : 0, hdHaze = HD ? HD->haze : 0;
    const Colour hdC = d.holeColour;
    // OchreV1: the weights of its details at this scale; the inner edges of the blind cavities (their walls
    // and floors near the outline, seen from inside) and, for the haze and the views of the openings, the
    // opening every pixel lies in
    const ochre::Detail detail = ochre::detailAt(S * visual::unitsPerMetre);
    const bool tagged =
        OC &&
        (hdHaze != 0 || (maskView && (view.mask == MaskView::Openings || view.mask == MaskView::Depth)));
    if (OC) {
        b.inner.assign(NF, NO_DISTANCE);
        b.innerY.assign(NF, 0.0f);
        for (const DistanceShape& shape : d.cavityEdges) {
            scatterDistance(d, shape, S, fox, foy, fw, fh, [&](size_t i, double dist, double, double dirY) {
                const std::uint32_t face = b.gb[i].face;
                if (face && dist < b.inner[i] && d.faces[face].code == 0 &&
                    d.faces[face].kind == shape.kind) {
                    b.inner[i] = static_cast<float>(dist);
                    b.innerY[i] = static_cast<float>(dirY);
                }
            });
        }
    }
    if (tagged) {
        b.cavity.assign(NF, 0);
        const double vx1 = fox + fw / S, vy1 = foy + fh / S;
        for (size_t c = 0; c < d.cavities.size(); c++) {
            const CavityInfo& k = d.cavities[c];
            if (k.bbox[2] < fox || k.bbox[0] > vx1 || k.bbox[3] < foy || k.bbox[1] > vy1) {
                continue;
            }
            const Ring& ring = d.rings[k.ring];
            b.scanner.begin();
            b.scanner.addRing(ring.data(), ring.size(), fox, foy, S);
            b.scanner.scan(0.5, 1, fh, false, [&](int row, double xa, double xb) {
                const int xs = raster::centreStart(xa, fw), xe = raster::centreStart(xb, fw);
                const auto line = b.cavity.begin() + static_cast<std::ptrdiff_t>(row) * fw;
                if (xs < xe) {
                    std::fill(line + xs, line + xe, static_cast<std::uint32_t>(c + 1));
                }
            });
        }
    }
    // toon: the direct light in `steps` levels with soft transitions of width `soft` (share of a level)
    const double tnS = d.toonSteps, tnW = d.toonSoft;
    const auto toon = [tnS, tnW](double v) {
        const double x = v * tnS, f = std::floor(x), t = (x - f - 0.5 + tnW / 2) / tnW;
        return (f + (t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t))) / tnS;
    };
    // distance below the top edge of each front face (world units, -1 = not a front face), for the material's
    // drips: a run down each low resolution column that restarts where the texel above is not the same front
    // face (empty, not a front face, another kind or a depth step)
    const bool drips = MAT && MAT->dripAmount != 0;
    if (drips) {
        b.dtop.assign(NL, -1.0f);
        for (int x = 0; x < lw; x++) {
            int prevK = -1, run = 0;
            double prevZ = 0;
            for (int y = 0; y < lh; y++) {
                const size_t i = static_cast<size_t>(y) * slw + static_cast<size_t>(x);
                const FaceInfo& f = d.faces[b.lo[i].face];
                if (!b.lo[i].face || f.code == 0) {
                    prevK = -1;
                    continue;
                }
                const double z = b.lo[i].z;
                run = f.kind == prevK && std::abs(z - prevZ) < 3 ? run + 1 : 0;
                b.dtop[i] = static_cast<float>(run / Ss);
                prevK = f.kind;
                prevZ = z;
            }
        }
    }
    const int matLevel = MAT ? mipLevel(*MAT, S) : 0;
    const double ribAng = d.ribAngle * jsm::PI / 180;
    const double inkK = d.style.ink;
    const std::ptrdiff_t inkOff[4] = {-inkR, inkR, -inkR * static_cast<std::ptrdiff_t>(fw),
                                      inkR * static_cast<std::ptrdiff_t>(fw)};
    // shingles (step 2c): the rib frame and the light in it
    bool anyVolume = false;
    for (const bool v : d.volumeKind) {
        anyVolume = anyVolume || v;
    }
    const scene::Shingles* SHG = anyVolume && d.style.shingles ? &*d.style.shingles : nullptr;
    const double shAng = ribAng * (SHG ? SHG->turn : 1), rca = jsm::cos(shAng), rsa = jsm::sin(shAng);
    // the material's streaks and facets run along the plates when there are plates, or at matTurn x the rib
    // angle when the shingles give one
    const double matAng = SHG ? (SHG->matTurn ? ribAng * *SHG->matTurn : shAng) : ribAng;
    const double slu = lx * rca + ly * rsa, slv = -lx * rsa + ly * rca;
    if (SHG) {
        double uMin = 1e300, uMax = -1e300, vMin = 1e300, vMax = -1e300;
        for (int corner = 0; corner < 4; corner++) {
            const double wx = ox + (corner & 1 ? cw / S : 0), wy = oy + (corner & 2 ? ch / S : 0);
            const double u = wx * rca + wy * rsa, v = -wx * rsa + wy * rca;
            uMin = std::min(uMin, u);
            uMax = std::max(uMax, u);
            vMin = std::min(vMin, v);
            vMax = std::max(vMax, v);
        }
        for (int kind = 0; kind < 8; kind++) {
            if (d.volumeKind[static_cast<size_t>(kind)]) {
                shingleGrid(b.shingles[kind], *SHG, shingleSalt(kind), uMin, uMax, vMin, vMax);
            }
        }
    }
    // depth-aware (bilateral) bilinear sampling of the low resolution shadow / AO: a low resolution texel
    // counts only if its depth is close to the depth of the full resolution pixel, so values do not bleed
    // across depth edges (silhouettes, rims of holes, plates over the body)
    double BW[4] = {0, 0, 0, 0};
    size_t BI[4] = {0, 0, 0, 0};
    const auto bilateral = [&](double fx, double fy, double zc) {
        fx = std::max(0.0, std::min(lw - 1.001, fx));
        fy = std::max(0.0, std::min(lh - 1.001, fy));
        const int x = static_cast<int>(fx), y = static_cast<int>(fy);
        const double tx = fx - x, ty = fy - y;
        const size_t i = static_cast<size_t>(y) * slw + static_cast<size_t>(x);
        BI[0] = i;
        BI[1] = i + 1;
        BI[2] = i + slw;
        BI[3] = i + slw + 1;
        BW[0] = (1 - tx) * (1 - ty);
        BW[1] = tx * (1 - ty);
        BW[2] = (1 - tx) * ty;
        BW[3] = tx * ty;
        double ws = 0, bd = 1e300;
        int best = 0;
        for (int k = 0; k < 4; k++) {
            const double z = zf[BI[k]];
            if (z != z) {
                BW[k] = 0;
                continue;
            }
            const double dz = z - zc;
            BW[k] *= 1 / (1 + 0.5 * dz * dz);
            ws += BW[k];
            if (std::abs(dz) < bd) {
                bd = std::abs(dz);
                best = k;
            }
        }
        if (ws < 1e-4) {
            BW[0] = BW[1] = BW[2] = BW[3] = 0;
            BW[best] = 1;
            ws = 1;
        }
        for (double& w : BW) {
            w /= ws;
        }
    };
    const auto sampled = [&](const std::vector<float>& a) {
        return a[BI[0]] * BW[0] + a[BI[1]] * BW[1] + a[BI[2]] * BW[2] + a[BI[3]] * BW[3];
    };

    MaterialState state;
    Colour col{0, 0, 0}, lcol{1, 1, 1};
    double nv[3] = {0, 0, 1}, shg[4] = {0, 0, 1, 0};
    const int full = raster::CoveragePlane::full();
    const std::ptrdiff_t around[4] = {-static_cast<std::ptrdiff_t>(fw), static_cast<std::ptrdiff_t>(fw), -1,
                                      1};
    const double reliefScale = d.style.reliefScale;
    // what the buildings set into the rock left on it (an OchreV1 scene); nothing far from them
    for (int y = 0; y < ch; y++) {
        const double wyp = oy + (y + 0.5) / S, fy = (wyp - loy) * Ss - 0.5;
        for (int x = 0; x < cw; x++) {
            int a = b.cover.samples(x, y);
            const LoosePixel* loose =
                contacts.loose()
                    ? &b.loose[static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x)]
                    : nullptr;
            if (loose && !std::isfinite(loose->z)) {
                loose = nullptr;
            }
            if (a == 0 && !loose) {
                continue;
            }
            // a pixel that the rock covers only partly and whose centre lies outside every face takes the
            // face, depth and normal of a neighbour (the reference: every anti-aliased pixel does)
            size_t j = static_cast<size_t>(y + mr) * sfw + static_cast<size_t>(x + mr);
            if (!b.gb[j].face) {
                bool found = false;
                for (const std::ptrdiff_t o : around) {
                    const size_t q = static_cast<size_t>(static_cast<std::ptrdiff_t>(j) + o);
                    if (b.gb[q].face) {
                        j = q;
                        found = true;
                        break;
                    }
                }
                if (!found && !loose) {
                    continue;
                }
            }
            // where the face has broken away, what shows are the pieces and the hollow behind it; elsewhere a
            // heap or a stone covers the pixel if it lies in front of the rock there
            const bool broken =
                contacts.loose() && a > 0 && b.gb[j].face &&
                contacts.goneAt(static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x),
                                d.faces[b.gb[j].face]);
            const bool ofRock =
                loose && (loose->kind == contact::Loose::Fragment || loose->kind == contact::Loose::Broken);
            if (loose && !broken && (ofRock || (a > 0 && b.gb[j].face && b.gb[j].z <= loose->z))) {
                loose = nullptr; // (a piece of a face is seen only where that has broken away)
                if (a == 0 || !b.gb[j].face) {
                    continue;
                }
            }
            if (loose) {
                a = raster::CoveragePlane::full();
            }
            // (pieces of rock keep the look of their face; what lies on it is no face of the scene)
            const bool lying = loose && !ofRock;
            const FaceInfo& F = d.faces[lying ? 0 : b.gb[j].face];
            // (a gap between two triangles of a break: the hollow behind them)
            const bool gap = broken && !loose;
            const double zFace = broken || !loose ? b.gb[j].z : loose->z;
            double zc = loose ? loose->z : gap ? zFace + contacts.unseenDepth() : zFace;
            const double sky = loose ? loose->open : gap ? 0.4 : 1;
            const int kind = F.kind, code = F.code;
            // (the rock behind a cave's back wall is painted in the back wall's material)
            const int matKind = kind == scene::KIND.DEEP ? scene::KIND.RECESS : kind;
            double nx = F.wall ? b.ax[j] : F.normal[0], ny = F.wall ? b.ay[j] : F.normal[1], nz = F.normal[2];
            const double ny0 = ny;
            const bool reliefSurface =
                d.plan && !broken && !loose && F.slot == 0 && view.mode != Mode::Parts && zFace > F.frontZ;
            const bool cutTop =
                d.plan && F.wall && ny0 < -.35 && (kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW) &&
                d.finish.paintsPlate() &&
                (d.finish.edge.enabled || d.finish.cracks.enabled || d.finish.fragments.enabled) && !loose &&
                !broken && view.mode != Mode::Parts && ppy > .06;
            double reliefOcclusion = 0;
            if (reliefSurface || cutTop) {
                const auto delta = [&](size_t neighbour) {
                    if (b.gb[neighbour].face != b.gb[j].face)
                        return 0.;
                    return (b.gb[neighbour].z - zFace) * S;
                };
                const double gx = .5 * (delta(j + 1) - delta(j - 1)),
                             gy = .5 * (delta(j + sfw) - delta(j - sfw));
                if (cutTop) {
                    if (gy < -.2 && b.gb[j + sfw].face == b.gb[j].face &&
                        b.gb[j - sfw].face == b.gb[j].face && b.gb[j + 1].face == b.gb[j].face &&
                        b.gb[j - 1].face == b.gb[j].face) {
                        nx = gx;
                        ny = gy;
                        nz = 1 - ppx * gx + ppy * gy;
                        const double norm = std::sqrt(nx * nx + ny * ny + nz * nz);
                        nx /= norm;
                        ny /= norm;
                        nz /= norm;
                    }
                } else {
                    // Only opposing slopes in a concave fold occlude ambient light.
                    const double curvature = -(delta(j + 1) + delta(j - 1) + delta(j + sfw) + delta(j - sfw));
                    reliefOcclusion = .47 * core::smoothstep(.06, 1.1, curvature);
                    const double den = std::max(.25, 1 - ppx * gx + ppy * gy);
                    nx += core::clamp(gx / den, -4., 4.) * nz;
                    ny += core::clamp(gy / den, -4., 4.) * nz;
                }
            }
            if (code > 0 && b.dist[j] < code && !loose) { // the relief: n ~ (-dh/dx, -dh/dy, 1)
                const double g = reliefSlope(
                    b.dist[j], code, std::min(static_cast<double>(code), RELIEF_HEIGHT) * reliefScale);
                const double gx = std::max(-5.0, std::min(5.0, g * b.ax[j])),
                             gy = std::max(-5.0, std::min(5.0, g * b.ay[j]));
                nx -= gx * nz;
                ny -= gy * nz;
            }
            const double wxp = ox + (x + 0.5) / S;
            double shV = 1, shS = 0;
            const bool volumeFace = code > 0 && d.volumeKind[static_cast<size_t>(kind)];
            if (volumeFace && !loose) { // the volume: front faces (relief code > 0) of a kind with a volume
                if (SHG) {
                    shingleAt(b.shingles[kind], *SHG, wxp * rca + wyp * rsa, -wxp * rsa + wyp * rca, slu, slv,
                              lz, shg);
                    const double gx = shg[0] * rca - shg[1] * rsa, gy = shg[0] * rsa + shg[1] * rca;
                    const bool layered =
                        d.plan && d.finish.strata.enabled && d.finish.paintsRock() &&
                        ((kind == scene::KIND.BODY && F.slot == 0) || exposedRib(d, F, wxp, wyp));
                    const double original =
                        layered ? 1 - .84 * d.finish.strength * d.finish.rockStrength.value_or(1) : 1;
                    nx -= original * gx * nz;
                    ny -= original * gy * nz;
                    shV = core::lerp(1., shg[2], original);
                    shS = shg[3] * original;
                }
                const KindField& vk = b.volume[kind];
                if (vk.used) {
                    const Tap t = tapOf(b.volumeLattice, wxp, wyp);
                    const size_t vw = static_cast<size_t>(b.volumeLattice.w);
                    nx -= tapValue(vk.gx, t, vw) * nz;
                    ny -= tapValue(vk.gy, t, vw) * nz;
                }
            }
            double hAO = 1, hSk = 0, hHz = 0;
            const KindField& hk = b.hole[kind];
            if (hk.used) { // the funnels of the holes (step 2d): faces of a kind with holes (the tilt: front
                           // faces
                // only; the light of the inner wall also on the tunnel walls the projection shows inside a
                // hole)
                const Tap t = tapOf(b.holeLattice, wxp, wyp);
                const size_t hw = static_cast<size_t>(b.holeLattice.w);
                if (code > 0 && !loose) {
                    nx -= tapValue(hk.gx, t, hw) * nz;
                    ny -= tapValue(hk.gy, t, hw) * nz;
                }
                hAO = tapValue(hk.ao, t, hw);
                if (hdSky != 0 || hdShade != 0 || hdCool != 0 || hdGrey != 0) {
                    hSk = tapValue(hk.sk, t, hw);
                }
                if (hdHaze != 0 && code == 0 &&
                    hk.depth > 0) { // the haze inside a hole: by the depth into the tunnel
                    const double ins = tapValue(hk.ins, t, hw);
                    if (ins > 0) {
                        hHz = hdHaze * ins * std::max(0.0, std::min(1.0, (zc - hk.z) / hk.depth));
                    }
                }
            }
            // the traces of the buildings on this face, its fine relief and where it has peeled; rock laid
            // open only now is bare and has neither weathered nor peeled
            contact::Sample traces;
            const double fresh = gap || (loose && loose->kind == contact::Loose::Broken) ? 0.3 : 0;
            if (loose) {
                nx = loose->nx;
                ny = loose->ny;
                nz = loose->nz;
            }
            PeelPixel bare;
            if (peeling && F.peels && !lying && fresh == 0 && b.peelPatch[j]) {
                bare = peelPixel(d, b, j, S, wxp, wyp);
            }
            if (!lying && contacts.faces() && b.contactFaces[b.gb[j].face]) {
                traces = contacts.at(F, wxp, wyp, zc);
                // (where the outer layer is gone its floor shows, not also the traces' fine relief)
                const double fineRelief = contacts.detail() * (1 - bare.relief.cut);
                const double gu = traces.slopeU * fineRelief, gv = traces.slopeV * fineRelief;
                if (F.wall) { // along its edge (to the right of the normal) and back into the depth
                    const double ax0 = nx, ay0 = ny;
                    nx += gu * ay0;
                    ny -= gu * ax0;
                    nz += gv;
                } else {
                    nx -= gu * nz;
                    ny -= gv * nz;
                }
            }
            const bool spall =
                peeling && F.peels && b.peelPatch[j] && d.peels->patches[b.peelPatch[j] - 1].spall;
            if (spall && (traces.any() || loose || broken)) {
                bare = {};
            }
            nx -= bare.slopeX * nz;
            ny -= bare.slopeY * nz;
            const double walkFade = walking ? ochre::alongWalk(b.walkDist[j] / visual::unitsPerMetre) : 1;
            const double exposure =
                F.worn && OC && fresh == 0 ? tapValue(b.erosion, tapOf(b.erosionLattice, wxp, wyp), ew) : 0;
            FinishSample finish;
            if (d.plan && !loose && !broken && !traces.any() && view.mode != Mode::Parts) {
                const double rel = F.slot == 0 ? 0 : zc - F.frontZ;
                finish =
                    finishAt(d, F, wxp - ppx * rel, wyp + ppy * rel, rel, b.dist[j] / visual::unitsPerMetre,
                             -ny0, 1 / (S * visual::unitsPerMetre), exposure, walkFade);
                if (spall) {
                    const double k = bare.relief.cut;
                    finish.tone = finish.tone * (1 - k) + k * (.12 + .36 * d.finish.spalling.tone);
                    finish.mix *= 1 - k;
                }
                if (F.wall) {
                    const double tx = nx;
                    nx -= ny * finish.dx;
                    ny += tx * finish.dx;
                    nz -= finish.dy;
                } else {
                    nx += finish.dx * nz;
                    ny += finish.dy * nz;
                }
                hAO *= 1 - std::max(reliefOcclusion, finish.occlusion);
                if (!OC) {
                    // Legacy materials store a brightness multiplier and look up colour on the GPU.
                    const double tint =
                        .2126 * finish.tint[0] + .7152 * finish.tint[1] + .0722 * finish.tint[2];
                    shV *= core::lerp(1 + finish.tone, .6 + 1.35 * tint, finish.mix);
                }
            }
            const double nl0 = std::sqrt(nx * nx + ny * ny + nz * nz), nl = nl0 != 0 ? nl0 : 1;
            nx /= nl;
            ny /= nl;
            nz /= nl;
            int mFace = 0;
            double ang = matAng;
            if (MAT) {
                // the face kind for the material: relief code > 0 = front face, a wall = top face if it faces
                // up, otherwise side, else floor
                mFace = F.wall ? (ny0 < -0.3 ? Face::Top : Face::Side) : F.material;
                ang = mFace == Face::Top ? 0 : matAng;
                nv[0] = nx;
                nv[1] = ny;
                nv[2] = nz;
                facetNormal(*MAT, state, nv, matKind, mFace, wxp, wyp, ang, matLevel);
                nx = nv[0];
                ny = nv[1];
                nz = nv[2];
            }
            bilateral((wxp - lox) * Ss - 0.5, fy, zFace);
            // (a heap in front of the sky: no rock near it closes or shades it)
            const bool open = lying && std::ranges::all_of(BI, [&](size_t i) { return zf[i] != zf[i]; });
            // in a cave (scene::CaveLight): its back wall, the rock behind it and what is seen in its open
            // space take the sky and the sun its mouths and shafts let in, not the front faces around it
            double caveSky = 1, caveSun = 1;
            if (d.caves.w) {
                const scene::CaveLight::Sample cave = d.caves.at(wxp, wyp);
                if (cave.open || kind == scene::KIND.RECESS || kind == scene::KIND.DEEP) {
                    const double deep = kind == scene::KIND.DEEP ? scene::DEEP_WALL.light : 1;
                    caveSky = cave.sky * deep;
                    caveSun = cave.sun * deep;
                    hSk *= caveSky;
                }
            }
            const bool daylightBed =
                scatter > 0 && !broken && !loose && !traces.any() && exposedRib(d, F, wxp, wyp);
            const double castScale = daylightBed ? 1 - scatter : 1;
            const double s = std::max(
                             open ? 1 - caveSun
                                  : std::max({shS, castScale * sampled(b.shs), hdShade * hSk, 1 - caveSun}),
                             1 - sky),
                         oc = (open ? 1 : static_cast<double>(sampled(b.ao))) * hAO * caveSky * sky;
            const double tn = F.tone;
            double alpha = a / static_cast<double>(full);
            const size_t pixel = static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x);
            // OchreV1: the albedo at the rock's own point (a wall or a floor moved back to where it lies), in
            // linear light, the plate's tone in it; the rock keeps `highlights` of the rim light
            Colour alb{0, 0, 0};
            std::array<std::uint8_t, 3> maskColour{};
            double rimK = 1, wornZ = 0;
            if (lying) {
                if (maskView && !lateMask) {
                    paintMask(*OC, d, view.mask, {}, 0, {.sediment = 1}, false, {}, 0, wxp, wyp,
                              maskColour.data());
                    if (picture) {
                        std::uint8_t* o = picture->rgba.data() + pixel * 4;
                        std::copy_n(maskColour.begin(), 3, o);
                        o[3] = 255;
                        continue;
                    }
                }
                // (the rock it came from: the face behind it)
                const double rel = b.gb[j].face ? zc - d.faces[b.gb[j].face].frontZ : 0;
                const ochre::Masks there =
                    OC->masks(wxp - ppx * rel, wyp + ppy * rel, 1e9, ochre::Part::Rock, detail);
                alb = ochre::looseAlbedo(loose->kind, loose->shade,
                                         OC->albedo(there.wornBy(0, 0, 0.3), ochre::Part::Rock, 0),
                                         OC->palette());
                rimK = OC->params().highlights;
            } else if (OC) {
                const double rel = zc - F.frontZ, rx = wxp - ppx * rel, ry = wyp + ppy * rel;
                const bool walk = kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW;
                const ochre::Part part = walk                ? ochre::Part::WalkPlate
                                         : F.cavityDepth > 0 ? ochre::Part::CavityFloor
                                                             : ochre::Part::Rock;
                const double edge = F.wall ? 0
                                    : code > 0 && !broken && b.dist[j] < NO_DISTANCE
                                        ? b.dist[j] / visual::unitsPerMetre
                                        : 1e9;
                // the visual erosion of the body's front face: its strength here, 0 on the walk lines
                const double erosion = exposure * walkFade;
                const bool worn = traces.any() || fresh > 0;
                ochre::Masks mk = OC->masks(rx, ry, edge, part, detail, bare.relief, erosion);
                if (worn && !walk) {
                    mk = mk.wornBy(traces.excavation, traces.erosion, fresh);
                }
                const std::uint32_t inside = tagged ? b.cavity[j] : 0;
                if (maskView && !lateMask) {
                    paintMask(*OC, d, view.mask, mk, erosion, traces, F.peels != 0, bare, inside, rx, ry,
                              maskColour.data());
                    if (picture) {
                        std::uint8_t* o = picture->rgba.data() + pixel * 4;
                        std::copy_n(maskColour.begin(), 3, o);
                        o[3] = toByte(alpha * 255);
                        continue;
                    }
                }
                // (the worn surface: its normal tilted by the slope of the wear, its depth moved by it)
                if (mk.wornX != 0 || mk.wornY != 0) {
                    nx += mk.wornX * nz;
                    ny += mk.wornY * nz;
                    const double wl = std::sqrt(nx * nx + ny * ny + nz * nz);
                    nx /= wl;
                    ny /= wl;
                    nz /= wl;
                }
                wornZ = mk.worn * ochre::EROSION.depthM * visual::unitsPerMetre;
                alb = OC->albedo(mk, part, F.cavityDepth);
                if (loose) {
                    for (double& c : alb) {
                        c = std::min(1.0, c * (1 + 0.10 * loose->shade));
                    }
                }
                if (!broken && b.inner[j] < CAVITY_EDGE_REACH) { // the inner edges of a blind cavity
                    const double dm = b.inner[j] / visual::unitsPerMetre, up = b.innerY[j];
                    const double k = up > 0 ? 1 - 0.30 * up * (1 - core::smoothstep(0, 0.12, dm))
                                            : 1 - 0.10 * up * (1 - core::smoothstep(0, 0.24, dm));
                    for (double& c : alb) {
                        c = std::min(1.0, c * k);
                    }
                }
                if (tn != 0) {
                    const double Y = 0.2126 * alb[0] + 0.7152 * alb[1] + 0.0722 * alb[2];
                    for (double& c : alb) {
                        c = std::max(0.0, std::min(1.0, c + Y * tn));
                    }
                }
                if (worn) {
                    alb =
                        ochre::settled(alb, traces.minerals, traces.sediment,
                                       walk ? ochre::Ground::WalkPlate : ochre::Ground::Rock, OC->palette());
                }
                rimK = walk ? 1 : OC->params().highlights;
                if (inside && d.cavities[inside - 1].kind != CavityKind::Through) {
                    hHz = 0; // (a blind cavity is opaque: only a see-through opening shows what is behind)
                }
            }
            if (d.plan && !broken && !loose && !traces.any()) {
                if (finish.retreat > 0) {
                    const double cap = std::max(0., std::min(.12, .2 * F.thicknessM)) * visual::unitsPerMetre;
                    wornZ = std::min(wornZ + finish.retreat * visual::unitsPerMetre, std::max(wornZ, cap));
                }
                if (OC) {
                    const auto& f = d.finish;
                    if (daylightBed) {
                        const double blend = f.strength * f.rockStrength.value_or(1);
                        const auto& palette = OC->palette();
                        for (size_t channel = 0; channel < 3; channel++) {
                            const double exposed = core::lerp(palette[PaletteRole::Body][channel],
                                                              palette[PaletteRole::Light][channel], .43);
                            alb[channel] = core::lerp(alb[channel], exposed, .67 * blend);
                        }
                        alb[0] *= 1 + .24 * blend;
                        alb[1] *= 1 - .091 * blend;
                        alb[2] *= 1 - .19 * blend;
                        const double fill = (.84 + .364 * shS) * (1 + .26 * (1 - oc));
                        shV *= core::lerp(1., fill * (1 + .43 * std::max(0., finish.tone - .38)), blend);
                    }
                    if (f.paintsPlate() && f.layers.enabled &&
                        (kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW)) {
                        const double blend = f.strength * f.plateStrength.value_or(1);
                        const bool lower = kind == scene::KIND.CAP_LOW;
                        if (lower)
                            shV *= 1 + .11 * blend;
                        else if (F.slot == 0) {
                            // Carry highlights beyond the albedo's red limit in
                            // the lighting factor to keep a warm bevel.
                            shV *= 1 + .36 * std::max(0., finish.tone);
                        }
                        alb[0] *= 1 + (lower ? .325 : .016) * blend;
                        alb[1] *= 1 - (lower ? .181 : .175) * blend;
                        alb[2] *= 1 - (lower ? .41 : .321) * blend;
                    }
                    for (size_t channel = 0; channel < 3; channel++) {
                        alb[channel] = core::clamp(
                            core::lerp(alb[channel] * (1 + finish.tone), finish.tint[channel], finish.mix),
                            0., 1.);
                    }
                }
            }
            if (lateMask) { // the views of what the light falls on
                const std::array<double, 3> n{nx, ny, nz};
                for (size_t c = 0; c < 3; c++) {
                    maskColour[c] = view.mask == MaskView::Normal ? toByte((0.5 + 0.5 * n[c]) * 255)
                                                                  : ochre::toByte(alb[c]);
                }
                if (view.mask >= MaskView::Regions) {
                    const bool plate = kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW;
                    const bool protectedFace =
                        broken || loose || traces.any() ||
                        (!plate &&
                         (F.slot != 0 || (kind != scene::KIND.BODY && !exposedRib(d, F, wxp, wyp))));
                    const double edge = b.dist[j] < 1.2 / S ? 1 : 0;
                    const auto grid = [&](double v) { return std::abs(v - 6 * jsm::round(v / 6)) < .55 / S; };
                    const double amount = std::max({std::abs(finish.tone) * 2, finish.mix, finish.retreat * 9,
                                                    std::abs(finish.dx), std::abs(finish.dy),
                                                    reliefSurface ? (zFace - F.frontZ) * .4 : 0.,
                                                    spall ? bare.relief.cut : 0.});
                    const auto rgb = [&](double r, double g, double blue) {
                        maskColour = {toByte(255 * r), toByte(255 * g), toByte(255 * blue)};
                    };
                    if (view.mask == MaskView::Regions) {
                        if (protectedFace) {
                            rgb(.62, .13, .09);
                        } else if (plate) {
                            rgb(.4 + finish.guard, F.wall ? .95 : .63, .18);
                        } else {
                            rgb(finish.guard, .48, .65);
                        }
                    } else if (view.mask == MaskView::Hardness) {
                        rgb(finish.hardness, finish.hardness, finish.hardness);
                    } else if (view.mask == MaskView::Fractures) {
                        rgb(.09 + finish.crack * 2, .065 + finish.crack * 1.6, .04 + finish.crack);
                    } else if (view.mask == MaskView::Runoff) {
                        rgb(.04, .08 + finish.flow, .11 + finish.flow * 2);
                    } else if (view.mask == MaskView::FinishIntensity) {
                        rgb(amount, amount, amount);
                    } else if (view.mask == MaskView::DepthGrid) {
                        const double lines = grid(wxp) || grid(wyp - wornZ * ppy) ? .6 : .08;
                        rgb(edge + lines * .46, edge + lines, edge + lines * .88);
                    } else {
                        const bool border = x == 0 || y == 0 || x == cw - 1 || y == ch - 1;
                        const double level = core::clamp((std::log2(S) + 3) / 6, 0., 1.);
                        if (border) {
                            rgb(.94, .88, .62);
                        } else {
                            rgb(level, .45, 1 - level);
                        }
                    }
                }
                if (picture) {
                    std::uint8_t* o = picture->rgba.data() + pixel * 4;
                    std::copy_n(maskColour.begin(), 3, o);
                    o[3] = toByte(alpha * 255);
                    continue;
                }
            }
            // contact line: a nearer part close by on screen -> this (farther) pixel is at the foot of its
            // edge (not between two front faces of the same rounded mass (a kind with a volume): a terrace of
            // a tafone and the face around it are one weathered surface, not two parts)
            double ink = 1;
            if (inkK != 0 && !broken) {
                double dzMax = 0;
                for (const std::ptrdiff_t off : inkOff) {
                    const Pixel& q = b.gb[static_cast<size_t>(static_cast<std::ptrdiff_t>(j) + off)];
                    if (!q.face) {
                        continue;
                    }
                    const FaceInfo& fq = d.faces[q.face];
                    if (volumeFace && fq.code > 0 && fq.kind == kind) {
                        continue;
                    }
                    dzMax = std::max(dzMax, zc - q.z);
                }
                if (dzMax > 5) {
                    ink = 1 - inkK * std::min(1.0, (dzMax - 5) / 12);
                }
            }
            // drips: the distance below the top edge, depth-aware from the low resolution texels of front
            // faces
            double dT = -1;
            if (drips && mFace == Face::Front) {
                double dw = 0, dsum = 0;
                for (int k = 0; k < 4; k++) {
                    const double q = b.dtop[BI[k]];
                    if (q >= 0 && BW[k] > 0) {
                        dsum += q * BW[k];
                        dw += BW[k];
                    }
                }
                if (dw > 1e-3) {
                    dT = dsum / dw;
                }
            }
            if (surface) { // what the light below does not decide
                std::uint16_t* sg = surface->geometry.data() + pixel * 4;
                std::uint8_t *sq = surface->light.data() + pixel * 4,
                             *sm = surface->material.data() + pixel * 4;
                // the normal folded onto an octahedron: even precision in every direction, also edge-on
                const double sum = std::abs(nx) + std::abs(ny) + std::abs(nz);
                double ou = nx / sum, ov = ny / sum;
                if (nz < 0) {
                    const double fu = (1 - std::abs(ov)) * (ou < 0 ? -1 : 1);
                    ov = (1 - std::abs(ou)) * (ov < 0 ? -1 : 1);
                    ou = fu;
                }
                sg[0] = toWord((ou + 1) * 32767.5);
                sg[1] = toWord((ov + 1) * 32767.5);
                sg[2] = toWord(std::round((zc + wornZ - d.zMin) * 16));
                double factor = shV * ink;
                if (maskView) {
                    std::copy_n(maskColour.begin(), 3, sm);
                    sm[3] = 255;
                } else if (OC) {
                    sm[0] = ochre::toByte(alb[0]);
                    sm[1] = ochre::toByte(alb[1]);
                    sm[2] = ochre::toByte(alb[2]);
                    const bool walk = !lying && (kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW);
                    sm[3] = scatter > 0 ? (daylightBed ? 0 : walk ? 255 : 128) : toByte(rimK * 255);
                    alpha *= 1 - hHz;
                } else if (MAT) {
                    const ColourTerms t =
                        colourTerms(*MAT, state, matKind, mFace, wxp, wyp, ang, matLevel, oc, dT);
                    factor *= t.value * t.detail;
                    sm[0] = toByte(t.warmth * 255);
                    sm[1] = toByte(t.stain * 255);
                    sm[2] = toByte(t.saturation * 128);
                    sm[3] = toByte(128 + tn * 254);
                    alpha *= 1 - hHz;
                } else {
                    factor *= 1 + tn;
                }
                sg[3] = toWord(factor * 16384);
                sq[0] = toByte(oc * 255);
                sq[1] = toByte(s * 255);
                sq[2] = toByte(hSk * 255);
                sq[3] = toByte(alpha * 255);
                b.written[pixel] = 1;
                continue;
            }
            double dl = std::max(0.0, nx * lx + ny * ly + nz * lz);
            if (tnS != 0) {
                dl = daylightBed ? core::lerp(toon(dl), dl, scatter) : toon(dl);
            }
            const double bv = bnc != 0 && ny > 0 ? bnc * ny * oc : 0;
            double rv = 0;
            if (skR != 0) {
                const double away = std::max(0.0, -(nx * lx + ny * ly) / lxy), flat = std::max(0.0, 1 - nz);
                rv = skR * oc * away * (skP == 2 ? flat * flat : jsm::pow(flat, skP));
                if (OC) {
                    rv *= rimK;
                }
            }
            // the sky seen through a hole lights its inner wall, more where the wall faces up
            const double hv =
                hdSky != 0 && hSk != 0 ? hdSky * hSk * (1 - hdUp + hdUp * std::max(0.0, -ny)) : 0;
            const double v0 = amb * oc + dif * dl * (1 - shk * s) * (0.6 + 0.4 * oc) + bv + rv + hv;
            double v = v0 * shV;
            v *= ink; // (1 away from contact lines: exactly v)
            // the plate's own value (its tone), in light and in shade: with a material the colour moves by
            // tone x its luminance in every channel (the chroma stays), without one v x (1 + tone)
            if (tn != 0 && !MAT && !OC) {
                v *= 1 + tn;
            }
            std::uint8_t* o = picture->rgba.data() + pixel * 4;
            if (MAT || OC) {
                // the colour of the light: white, tinted by the shares of the bounce, the sky part of the
                // ambient and the rim
                const double iv = v0 > 1e-4 ? 1 / v0 : 0, bs = bv * iv,
                             ss = (amb * oc * skA + rv) * (1 - hdAmb * hSk) * iv, hs = hv * iv;
                for (size_t c = 0; c < 3; c++) {
                    lcol[c] = 1 + bs * (bcol[c] - 1) + ss * (skC[c] - 1) + hs * (hdC[c] - 1);
                }
                // the inner wall reflects the sky seen through the hole: its light turns towards that colour
                if (hdCool != 0 && hSk != 0) {
                    const double k = std::min(1.0, hdCool * hSk * (1 - hdUp + hdUp * std::max(0.0, -ny)));
                    for (size_t c = 0; c < 3; c++) {
                        lcol[c] += (hdC[c] - lcol[c]) * k;
                    }
                }
            }
            if (OC) {
                // OchreV1: the light applied once, in linear light, to the albedo; sRGB on the way out
                for (size_t c = 0; c < 3; c++) {
                    o[c] = ochre::toByte(alb[c] * v * lcol[c]);
                }
                if (hHz != 0) {
                    if (view.hazeOver) {
                        for (size_t c = 0; c < 3; c++) {
                            o[c] = toByte(o[c] + ((*view.hazeOver)[c] - o[c]) * hHz);
                        }
                    } else {
                        alpha *= 1 - hHz;
                    }
                }
            } else if (MAT) {
                colour(*MAT, state, col, v, matKind, mFace, wxp, wyp, ang, matLevel, oc, dT, &lcol,
                       hdGrey * hSk);
                if (tn != 0) {
                    const double Y = 0.299 * col[0] + 0.587 * col[1] + 0.114 * col[2];
                    for (size_t c = 0; c < 3; c++) {
                        col[c] = std::max(0.0, std::min(255.0, col[c] + Y * tn));
                    }
                }
                if (view.materialValue) { // calibration: v'
                    col[0] = col[1] = col[2] = std::min(255.0, state.v * 200);
                } else if (hHz != 0) {
                    // the haze inside a hole: the wall goes transparent, whatever is behind the rock shows
                    // through
                    if (view.hazeOver) {
                        for (size_t c = 0; c < 3; c++) {
                            col[c] += ((*view.hazeOver)[c] - col[c]) * hHz;
                        }
                    } else {
                        alpha *= 1 - hHz;
                    }
                }
                o[0] = toByte(col[0]);
                o[1] = toByte(col[1]);
                o[2] = toByte(col[2]);
            } else if (view.mode == Mode::Parts) {
                const std::array<int, 3>& kc = KIND_COLOURS[static_cast<size_t>(
                    kind >= 1 && kind < int(KIND_COLOURS.size()) ? kind : 0)];
                const double k = 0.35 + 0.75 * v;
                o[0] = toByte(kc[0] * k);
                o[1] = toByte(kc[1] * k);
                o[2] = toByte(kc[2] * k);
            } else {
                o[0] = toByte(v * 238);
                o[1] = toByte(v * 230);
                o[2] = toByte(v * 218);
            }
            o[3] = toByte(alpha * 255);
        }
    }
    if (surface) { // the terms one pixel past the rock, from a neighbour the rock covers
        const auto spread = [&](size_t to, size_t from) {
            std::copy_n(surface->geometry.data() + from * 4, 4, surface->geometry.data() + to * 4);
            std::copy_n(surface->light.data() + from * 4, 3, surface->light.data() + to * 4);
            std::copy_n(surface->material.data() + from * 4, 4, surface->material.data() + to * 4);
            b.written[to] = 2;
        };
        for (int y = 0; y < ch; y++) {
            for (int x = 0; x < cw; x++) {
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x);
                if (b.written[i]) {
                    continue;
                }
                const size_t row = static_cast<size_t>(cw);
                if (x > 0 && b.written[i - 1] == 1) {
                    spread(i, i - 1);
                } else if (x + 1 < cw && b.written[i + 1] == 1) {
                    spread(i, i + 1);
                } else if (y > 0 && b.written[i - row] == 1) {
                    spread(i, i - row);
                } else if (y + 1 < ch && b.written[i + row] == 1) {
                    spread(i, i + row);
                }
            }
        }
    }
    lap(context.stats.shade);
    context.stats.total = milliseconds(start, clock);
}
} // namespace

void paintTile(const PreparedScene& scene, const TileRequest& request, PaintContext& context, Image& out) {
    paint(scene, request, context, &out, nullptr);
}
void paintSurface(const PreparedScene& scene, const TileRequest& request, PaintContext& context,
                  Surface& out) {
    paint(scene, request, context, nullptr, &out);
}

Image paintTile(const PreparedScene& scene, const TileRequest& request) {
    PaintContext context;
    Image out;
    paintTile(scene, request, context, out);
    return out;
}
Image paintTile(const scene::Scene& scene, const Material& material, const TileRequest& request) {
    return paintTile(prepare(scene, &material), request);
}
} // namespace prkos::terrain::paint
