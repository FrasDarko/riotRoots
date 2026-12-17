// The low-resolution fields of a tile that shape the shading of the rounded masses: the VOLUME (step 2b)
// and the HOLE DEPTH (step 2d) of src/render/gbuffer.js (volumeField, holeField), and the raster of the
// scene into a target (rasterize). Each field lies on a lattice fixed in the world (see Lattice), with the
// margin its filters need, so a tile does not depend on how the world is cut into tiles.
#include "painterInternal.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using raster::centreStart;

// running mean over 2r + 1 samples along the rows, zero outside
void boxBlurRows(const float* src, float* dst, int w, int h, int r) {
    const double k = 1.0 / (2 * r + 1);
    for (int y = 0; y < h; y++) {
        const float* in = src + static_cast<size_t>(y) * static_cast<size_t>(w);
        float* out = dst + static_cast<size_t>(y) * static_cast<size_t>(w);
        double s = 0;
        for (int i = 0; i <= r && i < w; i++) {
            s += in[i];
        }
        for (int i = 0; i < w; i++) {
            out[i] = static_cast<float>(s * k);
            const int a = i + r + 1, b = i - r;
            if (a < w) {
                s += in[a];
            }
            if (b >= 0) {
                s -= in[b];
            }
        }
    }
}
// the same along the columns, row by row (one running sum per column)
void boxBlurColumns(const float* src, float* dst, int w, int h, int r, std::vector<double>& column) {
    const double k = 1.0 / (2 * r + 1);
    const size_t sw = static_cast<size_t>(w);
    column.assign(sw, 0.0);
    for (int i = 0; i <= r && i < h; i++) {
        const float* in = src + static_cast<size_t>(i) * sw;
        for (size_t x = 0; x < sw; x++) {
            column[x] += in[x];
        }
    }
    for (int y = 0; y < h; y++) {
        float* out = dst + static_cast<size_t>(y) * sw;
        const int a = y + r + 1, b = y - r;
        const float* add = a < h ? src + static_cast<size_t>(a) * sw : nullptr;
        const float* sub = b >= 0 ? src + static_cast<size_t>(b) * sw : nullptr;
        for (size_t x = 0; x < sw; x++) {
            out[x] = static_cast<float>(column[x] * k);
            if (add) {
                column[x] += add[x];
            }
            if (sub) {
                column[x] -= sub[x];
            }
        }
    }
}
// Gaussian of sigma texels as three box blurs of 2r + 1; the result is in `a` (b is scratch)
void gaussBlur(std::vector<float>& a, std::vector<float>& b, int w, int h, double sigma,
               std::vector<double>& column) {
    const int r = static_cast<int>(std::max(1.0, jsm::round((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
    b.resize(a.size());
    for (int p = 0; p < 3; p++) {
        boxBlurRows(a.data(), b.data(), w, h, r);
        boxBlurColumns(b.data(), a.data(), w, h, r, column);
    }
}
} // namespace

// Draw the prisms of the scene far -> near into a target: per prism the back face, the floors of blind
// holes (each at its own depth), the visible walls (depth interpolated across the wall, the normal along
// it), the front face. Every pixel whose centre a face covers takes that face and its depth, unblended.
void rasterise(const PreparedScene::Data& d, PaintContext::Buffers& b, const Target& t, double S, double ox,
               double oy, raster::CoveragePlane* cover, int coverX, int coverY) {
    const double vx0 = ox, vy0 = oy, vx1 = ox + t.w / S, vy1 = oy + t.h / S;
    const size_t stride = static_cast<size_t>(t.w);
    const double cy0 = coverY + raster::CoveragePlane::yFirst(), cys = raster::CoveragePlane::yStep();
    const auto flat = [&](const FlatFace& f) {
        b.scanner.begin();
        for (std::uint32_t r = f.ringBegin; r < f.ringEnd; r++) {
            b.scanner.addRing(d.rings[r].data(), d.rings[r].size(), ox, oy, S);
        }
        const Pixel value{f.face, f.z};
        b.scanner.scan(0.5, 1, t.h, false, [&](int row, double xa, double xb) {
            const int xs = centreStart(xa, t.w), xe = centreStart(xb, t.w);
            if (xs < xe) {
                Pixel* line = t.px + static_cast<size_t>(row) * stride;
                std::fill(line + xs, line + xe, value);
            }
        });
        if (cover) {
            b.scanner.scan(cy0, cys, cover->rows(), false, [&](int row, double xa, double xb) {
                cover->cover(row, xa - coverX, xb - coverX);
            });
        }
    };
    for (const PreparedPrism& p : d.prisms) {
        if (p.bbox[2] < vx0 || p.bbox[0] > vx1 || p.bbox[3] < vy0 || p.bbox[1] > vy1) {
            continue;
        }
        for (std::uint32_t f = 0; f <= p.floorCount; f++) { // back face, then the floors
            flat(d.flats[p.flatBegin + f]);
        }
        for (std::uint32_t qi = p.quadBegin; qi < p.quadEnd; qi++) {
            const WallQuad& q = d.quads[qi];
            double X[4], Y[4];
            for (int i = 0; i < 4; i++) {
                X[i] = (q.x[i] - ox) * S;
                Y[i] = (q.y[i] - oy) * S;
            }
            if (std::max({X[0], X[1], X[2], X[3]}) < 0 || std::min({X[0], X[1], X[2], X[3]}) > t.w ||
                std::max({Y[0], Y[1], Y[2], Y[3]}) < 0 || std::min({Y[0], Y[1], Y[2], Y[3]}) > t.h) {
                continue;
            }
            const std::uint32_t face = d.quadFace[qi];
            const double zA = q.zA, dz = static_cast<double>(q.zB) - zA;
            // position of a pixel centre across the wall (depth) and along its edge (normal), linear in x
            const double wx0 = ox + 0.5 / S, tStep = q.zkx / S, sStep = q.skx / S;
            const bool smooth = t.ax && (q.nx0 != q.nx1 || q.ny0 != q.ny1);
            raster::scanConvex(X, Y, 4, 0.5, 1.0, t.h, [&](int row, double xa, double xb) {
                const int xs = centreStart(xa, t.w), xe = centreStart(xb, t.w);
                const double wy = oy + (row + 0.5) / S;
                const double tRow = (wx0 - q.zx) * q.zkx + (wy - q.zy) * q.zky;
                const double sRow = (wx0 - q.sx) * q.skx + (wy - q.sy) * q.sky;
                const size_t at = static_cast<size_t>(row) * stride;
                for (int x = xs; x < xe; x++) {
                    const double tt = tRow + x * tStep, c = tt < 0 ? 0 : tt > 1 ? 1 : tt;
                    t.px[at + static_cast<size_t>(x)] = {face, static_cast<float>(zA + dz * c)};
                    if (t.ax) {
                        double nx = q.nx0, ny = q.ny0;
                        if (smooth) {
                            const double ss = sRow + x * sStep, k = ss < 0 ? 0 : ss > 1 ? 1 : ss;
                            nx += (q.nx1 - q.nx0) * k;
                            ny += (q.ny1 - q.ny0) * k;
                        }
                        t.ax[at + static_cast<size_t>(x)] = static_cast<float>(nx);
                        t.ay[at + static_cast<size_t>(x)] = static_cast<float>(ny);
                    }
                }
            });
            if (cover) {
                raster::scanConvex(X, Y, 4, cy0, cys, cover->rows(), [&](int row, double xa, double xb) {
                    cover->cover(row, xa - coverX, xb - coverX);
                });
            }
        }
        flat(d.flats[p.flatBegin + p.floorCount + 1]); // front face
    }
}

// VOLUME of the rounded masses (step 2b) over the view (cw x ch pixels at S, top-left (ox, oy)): per volume
// of the scene its mask (nonzero fill) at Sv <= 0.75 px per world unit, blurred by a Gaussian per scale
// (three box blurs), summed with the amplitudes = height; its gradient by central differences.
void volumeField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                 int cw, int ch) {
    for (KindField& f : b.volume) {
        f.used = false;
    }
    if (d.volumes.empty() || d.style.volume.empty()) {
        return;
    }
    double sigmaMax = 0;
    for (const scene::VolumeScale& v : d.style.volume) {
        sigmaMax = std::max(sigmaMax, v.sigma);
    }
    // (the margin: the reach of the three box blurs, 3 sigma, and a few texels for their rounding and the
    // differences, so the field inside the view does not depend on where the lattice ends)
    const double Sv = std::min(S, 0.75), M = 3 * sigmaMax + 4 / Sv;
    Lattice& L = b.volumeLattice;
    L.cover(Sv, ox - M, oy - M, ox + cw / S + M, oy + ch / S + M);
    const size_t N = L.size(), sw = static_cast<size_t>(L.w);
    const double lx1 = L.x0 + L.w / Sv, ly1 = L.y0 + L.h / Sv;
    for (const PreparedVolume& vol : d.volumes) {
        if (vol.kind < 0 || vol.kind >= 8 || vol.bbox[2] < L.x0 || vol.bbox[0] > lx1 || vol.bbox[3] < L.y0 ||
            vol.bbox[1] > ly1) {
            continue;
        }
        // (the mask by pixel centres, not anti-aliased as in the reference: it is blurred by 6 texels and
        // more)
        b.mask.assign(N, 0.0f);
        b.scanner.begin();
        for (std::uint32_t r = vol.ringBegin; r < vol.ringEnd; r++) {
            b.scanner.addRing(d.rings[r].data(), d.rings[r].size(), L.x0, L.y0, Sv);
        }
        b.scanner.scan(0.5, 1, L.h, true, [&](int row, double xa, double xb) {
            const int xs = centreStart(xa, L.w), xe = centreStart(xb, L.w);
            if (xs < xe) {
                std::fill(b.mask.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * sw +
                                                                       static_cast<size_t>(xs)),
                          b.mask.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * sw +
                                                                       static_cast<size_t>(xe)),
                          1.0f);
            }
        });
        b.hgt.assign(N, 0.0f);
        for (const scene::VolumeScale& v : d.style.volume) {
            b.blurA = b.mask;
            gaussBlur(b.blurA, b.blurB, L.w, L.h, v.sigma * Sv, b.column);
            const float amp = static_cast<float>(v.amplitude);
            for (size_t i = 0; i < N; i++) {
                b.hgt[i] += amp * b.blurA[i];
            }
        }
        KindField& f = b.volume[vol.kind];
        f.used = true;
        f.gx.assign(N, 0.0f);
        f.gy.assign(N, 0.0f);
        const float half = static_cast<float>(Sv / 2);
        for (int y = 1; y < L.h - 1; y++) {
            for (int x = 1; x < L.w - 1; x++) {
                const size_t i = static_cast<size_t>(y) * sw + static_cast<size_t>(x);
                f.gx[i] = (b.hgt[i + 1] - b.hgt[i - 1]) * half;
                f.gy[i] = (b.hgt[i + sw] - b.hgt[i - sw]) * half;
            }
        }
    }
}

// HOLE DEPTH (step 2d) over the view: per kind with holes the normalised distance t to the nearest hole
// outline (0 at the outline and inside the hole, 1 beyond the funnel) at Sh <= 1.5 px per world unit, with
// each hole's own funnel width; from it the tilt of the normal (slope x u along the direction away from the
// hole) and the AO factor (1 - dark x u^2).
void holeField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy, int cw,
               int ch) {
    for (KindField& f : b.hole) {
        f.used = false;
    }
    if (!d.style.holeDepth || d.holes.empty()) {
        return;
    }
    const scene::HoleDepth& HD = *d.style.holeDepth;
    // (the margin: the widest funnel, and a few texels for the blur, the differences and the two fill passes)
    const double Sh = std::min(S, 1.5), M = HD.max + 2 + 8 / Sh, lip = HD.lip;
    Lattice& L = b.holeLattice;
    L.cover(Sh, ox - M, oy - M, ox + cw / S + M, oy + ch / S + M);
    const size_t N = L.size(), sw = static_cast<size_t>(L.w);
    const int hw = L.w, hh = L.h;
    const double vx1 = L.x0 + hw / Sh, vy1 = L.y0 + hh / Sh;
    const auto inView = [&](const DistanceShape& e) {
        return e.bbox[2] + e.radius >= L.x0 && e.bbox[0] - e.radius <= vx1 && e.bbox[3] + e.radius >= L.y0 &&
               e.bbox[1] - e.radius <= vy1;
    };
    for (int kind = 0; kind < 8; kind++) {
        const DistanceShape* first = nullptr;
        for (const DistanceShape& e : d.holes) {
            if (e.kind == kind && inView(e)) {
                first = &e;
                break;
            }
        }
        if (!first) {
            continue;
        }
        // the distance bands outside the holes, then the holes themselves at distance 0
        std::vector<float>& t0 = b.t0;
        t0.assign(N, 1.0f);
        for (const DistanceShape& e : d.holes) {
            if (e.kind != kind || !inView(e)) {
                continue;
            }
            const double inv = 1 / e.radius;
            scatterDistance(d, e, Sh, L.x0, L.y0, hw, hh, [&](size_t i, double dist, double, double) {
                const float v = static_cast<float>(dist * inv);
                if (v < t0[i]) {
                    t0[i] = v;
                }
            });
        }
        for (const DistanceShape& e : d.holes) {
            if (e.kind != kind || !inView(e)) {
                continue;
            }
            b.scanner.begin();
            b.scanner.addRing(d.rings[e.ring].data(), d.rings[e.ring].size(), L.x0, L.y0, Sh);
            b.scanner.scan(0.5, 1, hh, true, [&](int row, double xa, double xb) {
                const int xs = centreStart(xa, hw), xe = centreStart(xb, hw);
                for (int x = xs; x < xe; x++) {
                    t0[static_cast<size_t>(row) * sw + static_cast<size_t>(x)] = 0.0f;
                }
            });
        }
        KindField& f = b.hole[kind];
        f.used = true;
        f.z = first->z;
        f.depth = first->depth;
        f.ins.resize(N);
        for (size_t i = 0; i < N; i++) {
            f.ins[i] = t0[i] == 0 ? 1 : 0;
        }
        // smoothed a little: at the outline the tilt is steepest, and the differences of the raw distance
        // there showed as a dotted line along every hole
        std::vector<float>& t = b.tt;
        t = t0;
        gaussBlur(t, b.blurB, hw, hh, std::max(1.0, 0.8 * Sh), b.column);
        // the direction away from the hole (gradient of t, normalised), the tilt and the AO
        f.gx.assign(N, 0.0f);
        f.gy.assign(N, 0.0f);
        f.ao.assign(N, 1.0f);
        f.sk.assign(N, 0.0f);
        for (int y = 1; y < hh - 1; y++) {
            for (int x = 1; x < hw - 1; x++) {
                // u = 1 - t (a parabolic funnel), or with a lip: 1 over the inner wall, turning into the face
                // over the outer `lip` share of the width (a crisp edge between the face and the wall)
                const size_t i = static_cast<size_t>(y) * sw + static_cast<size_t>(x);
                const double ti = t[i];
                double u = 1 - ti;
                if (lip != 0) {
                    const double q = (ti - 1 + lip) / lip;
                    u = ti <= 1 - lip ? 1 : ti >= 1 ? 0 : 1 - q * q * (3 - 2 * q);
                }
                if (u <= 0) {
                    continue;
                }
                f.ao[i] = static_cast<float>(1 - HD.dark * u * u);
                f.sk[i] = static_cast<float>(u * u);
                const double dx = static_cast<double>(t[i + 1]) - t[i - 1],
                             dy = static_cast<double>(t[i + sw]) - t[i - sw];
                const double l = std::sqrt(dx * dx + dy * dy);
                if (l < 1e-4) {
                    continue;
                }
                const double m = HD.slope * u / l;
                f.gx[i] = static_cast<float>(dx * m);
                f.gy[i] = static_cast<float>(dy * m);
            }
        }
        // the texels inside a hole (t = 0, no direction) take the tilt of their neighbours outside: the
        // bilinear sample at the outline would otherwise blend in a flat normal (a dotted line along every
        // hole)
        const std::ptrdiff_t around[8] = {-1, 1, -hw, hw, -hw - 1, -hw + 1, hw - 1, hw + 1};
        for (int pass = 0; pass < 2; pass++) {
            b.blurA = f.gx;
            b.blurB = f.gy;
            const std::vector<float>& fx = b.blurA;
            const std::vector<float>& fy = b.blurB;
            for (int y = 1; y < hh - 1; y++) {
                for (int x = 1; x < hw - 1; x++) {
                    const size_t i = static_cast<size_t>(y) * sw + static_cast<size_t>(x);
                    if (t[i] > 0 || fx[i] != 0 || fy[i] != 0) {
                        continue;
                    }
                    double sx = 0, sy = 0;
                    int n = 0;
                    for (const std::ptrdiff_t o : around) {
                        const size_t j = static_cast<size_t>(static_cast<std::ptrdiff_t>(i) + o);
                        if (fx[j] != 0 || fy[j] != 0) {
                            sx += fx[j];
                            sy += fy[j];
                            n++;
                        }
                    }
                    if (n) {
                        f.gx[i] = static_cast<float>(sx / n);
                        f.gy[i] = static_cast<float>(sy / n);
                    }
                }
            }
        }
    }
}
} // namespace prkos::terrain::paint
