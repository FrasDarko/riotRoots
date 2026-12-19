// OchreV1: the visual erosion of the body's front face over a tile (ochre::ErosionTable). Where the nearest
// air lies around every point of the rock, measured on screen on a lattice fixed in the world (an exact
// distance transform), how thick the rock is there, and the strength of the wear from it (ochre::erosionAt),
// evened out a little; the distance of the pixels to the walk lines. The lattice reaches as far past the view
// as the farthest measurement, so a tile does not depend on how the world is cut into tiles.
#include "painterInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::terrain::paint {
namespace {
constexpr double upm = visual::unitsPerMetre;
constexpr int NONE = 1 << 28; // a node index no lattice reaches

// the rock the air is measured from: the front faces of the body (and its plates), the cap and the talus
bool rockKind(int kind) {
    return kind == scene::KIND.BODY || kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW ||
           kind == scene::KIND.TALUS;
}
bool outside(const std::array<double, 4>& box, double x0, double y0, double x1, double y1) {
    return box[2] < x0 || box[0] > x1 || box[3] < y0 || box[1] > y1;
}
// the sum of the 2r + 1 values around each one, zero outside, along the rows or the columns (summed afresh
// for every value: a running sum would carry its rounding from where the lattice begins, which differs from
// tile to tile)
void boxSum(const std::vector<float>& in, std::vector<float>& out, int w, int h, int r, bool rows) {
    const int n = rows ? w : h, lines = rows ? h : w;
    const size_t sw = static_cast<size_t>(w), step = rows ? 1 : sw, next = rows ? sw : 1;
    out.resize(in.size());
    for (int l = 0; l < lines; l++) {
        const size_t first = static_cast<size_t>(l) * next;
        for (int k = 0; k < n; k++) {
            float s = 0;
            for (int j = std::max(0, k - r); j <= std::min(n - 1, k + r); j++) {
                s += in[first + static_cast<size_t>(j) * step];
            }
            out[first + static_cast<size_t>(k) * step] = s;
        }
    }
}
} // namespace

void erosionField(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                  int cw, int ch) {
    const ochre::ErosionTable& E = ochre::EROSION;
    // the lattice: a power of two units apart (2 = 1/12 m, more when zoomed out: at least 2 pixels a node;
    // the width of a narrow pillar is measured to about a node)
    double pitch = 2;
    while (pitch * S < 2) {
        pitch *= 2;
    }
    const int r = std::max(1, static_cast<int>(jsm::round(E.smoothM * upm / (2 * pitch))));
    // (the margins: a point of the view finds its air up to `cap` away, the air under it is measured up to
    // `far` along its row; nodes more for the smoothing, the outline between two nodes and the sample)
    const double cap = E.capM * upm, far = E.archM[1] * upm, extra = (2 * r + 3) * pitch;
    const double mx = std::max(far, cap) + extra, my = cap + extra;
    Lattice& L = b.erosionLattice;
    L.cover(1 / pitch, ox - mx, oy - my, ox + cw / S + mx, oy + ch / S + my);
    const int w = L.w, h = L.h;
    const size_t N = L.size(), sw = static_cast<size_t>(w);
    const double lx1 = L.x0 + w * pitch, ly1 = L.y0 + h * pitch;
    const auto fill = [&](std::vector<std::uint8_t>& mask, std::uint32_t ringBegin, std::uint32_t ringEnd) {
        b.scanner.begin();
        for (std::uint32_t k = ringBegin; k < ringEnd; k++) {
            b.scanner.addRing(d.rings[k].data(), d.rings[k].size(), L.x0, L.y0, L.scale);
        }
        b.scanner.scan(0.5, 1, h, false, [&](int row, double xa, double xb) {
            const int xs = raster::centreStart(xa, w), xe = raster::centreStart(xb, w);
            if (xs < xe) {
                const auto line = mask.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * sw);
                std::fill(line + xs, line + xe, std::uint8_t{1});
            }
        });
    };
    b.rock.assign(N, 0);
    for (const PreparedPrism& p : d.prisms) {
        const FlatFace& front = d.flats[p.flatBegin + p.floorCount + 1];
        if (!outside(p.bbox, L.x0, L.y0, lx1, ly1) && rockKind(d.faces[front.face].kind)) {
            fill(b.rock, front.ringBegin, front.ringEnd);
        }
    }
    b.enclosed.assign(N, 0);
    for (const AirRing& a : d.bodyHoles) {
        if (!outside(a.bbox, L.x0, L.y0, lx1, ly1)) {
            fill(b.enclosed, a.ring, a.ring + 1);
        }
    }

    // along the rows: every node's nearest air (its column, its squared distance in nodes); every air node's
    // nearest rock on either side, for the intensity of the underside above it
    const double inf = std::numeric_limits<double>::infinity();
    b.rowAir.resize(N);
    b.rowSquare.resize(N);
    b.under.resize(N);
    for (int y = 0; y < h; y++) {
        const size_t row = static_cast<size_t>(y) * sw;
        int air = -NONE, rock = -NONE;
        for (int x = 0; x < w; x++) {
            const size_t i = row + static_cast<size_t>(x);
            if (b.rock[i]) {
                rock = x;
            } else {
                air = x;
                b.under[i] = static_cast<float>(std::min(far, (x - rock - 0.5) * pitch)); // (to the left)
            }
            b.rowAir[i] = air;
        }
        air = rock = NONE;
        for (int x = w - 1; x >= 0; x--) {
            const size_t i = row + static_cast<size_t>(x);
            if (b.rock[i]) {
                rock = x;
            } else {
                air = x;
                const double farSide = std::max<double>(b.under[i], std::min(far, (rock - x - 0.5) * pitch));
                b.under[i] = static_cast<float>(ochre::undersideAt(b.enclosed[i] != 0, farSide / upm));
            }
            if (air - x < x - b.rowAir[i]) {
                b.rowAir[i] = air;
            }
            const int dx = b.rowAir[i] - x;
            b.rowAir[i] = std::abs(dx) < NONE / 2 ? b.rowAir[i] : -1;
            b.rowSquare[i] = b.rowAir[i] >= 0 ? static_cast<double>(dx) * dx : inf;
        }
    }
    // down the columns: the nearest air in all, as the lower envelope of the parabolas (y - q)^2 + rowSquare
    // of the rows q (Felzenszwalb and Huttenlocher)
    b.nearAir.assign(N, -1);
    b.envelope.resize(static_cast<size_t>(h));
    b.bounds.resize(static_cast<size_t>(h) + 1);
    for (int x = 0; x < w; x++) {
        const auto f = [&](int q) {
            return b.rowSquare[static_cast<size_t>(q) * sw + static_cast<size_t>(x)];
        };
        int k = -1;
        for (int q = 0; q < h; q++) {
            if (f(q) == inf) {
                continue;
            }
            double s = -inf;
            while (k >= 0) {
                const int v = b.envelope[static_cast<size_t>(k)];
                s = ((f(q) + static_cast<double>(q) * q) - (f(v) + static_cast<double>(v) * v)) /
                    (2.0 * (q - v));
                if (s > b.bounds[static_cast<size_t>(k)]) {
                    break;
                }
                k--;
            }
            k++;
            b.envelope[static_cast<size_t>(k)] = q;
            b.bounds[static_cast<size_t>(k)] = k == 0 ? -inf : s;
        }
        if (k < 0) {
            continue;
        }
        b.bounds[static_cast<size_t>(k) + 1] = inf;
        int at = 0;
        for (int y = 0; y < h; y++) {
            while (b.bounds[static_cast<size_t>(at) + 1] < y) {
                at++;
            }
            const int q = b.envelope[static_cast<size_t>(at)];
            const size_t from = static_cast<size_t>(q) * sw + static_cast<size_t>(x);
            b.nearAir[static_cast<size_t>(y) * sw + static_cast<size_t>(x)] =
                static_cast<int>(static_cast<size_t>(q) * sw + static_cast<size_t>(b.rowAir[from]));
        }
    }

    // the strength on the rock: distance and direction of the nearest air, the rock's width through the node
    // along that direction (as far as it matters), the underside the air below belongs to
    b.weight.assign(N, 0.0f);
    b.erosion.assign(N, 0.0f);
    const int across = static_cast<int>(std::ceil(E.thicknessM[1] * upm / pitch)) + 1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const size_t i = static_cast<size_t>(y) * sw + static_cast<size_t>(x);
            if (!b.rock[i]) {
                continue;
            }
            b.weight[i] = 1;
            const int near = b.nearAir[i];
            if (near < 0) {
                continue;
            }
            const int ax = near % w - x, ay = near / w - y;
            const double len = std::sqrt(static_cast<double>(ax) * ax + static_cast<double>(ay) * ay);
            const double distance = (len - 0.5) * pitch;
            if (distance >= cap) {
                continue;
            }
            const double ux = ax / len, uy = ay / len;
            int back = across;
            for (int s = 1; s < across; s++) {
                const int px = static_cast<int>(std::floor(x - s * ux + 0.5)),
                          py = static_cast<int>(std::floor(y - s * uy + 0.5));
                if (px < 0 || py < 0 || px >= w || py >= h) {
                    break;
                }
                if (!b.rock[static_cast<size_t>(py) * sw + static_cast<size_t>(px)]) {
                    back = s;
                    break;
                }
            }
            ochre::AirSample a;
            a.distanceM = distance / upm;
            a.toAir = {ux, uy};
            a.thicknessM = (len + back - 1) * pitch / upm;
            a.under = b.under[static_cast<size_t>(near)];
            b.erosion[i] = static_cast<float>(ochre::erosionAt(a));
        }
    }
    // evened out over the rock alone (two box filters of the strength and of the rock, divided): the seams
    // where the nearest air switches sides go soft, and a node of the air next to the rock takes the strength
    // of the rock around it, so that a sample between the two keeps the strength at the outline
    for (std::vector<float>* field : {&b.erosion, &b.weight}) {
        for (int pass = 0; pass < 2; pass++) {
            boxSum(*field, b.smoothA, w, h, r, true);
            boxSum(b.smoothA, *field, w, h, r, false);
        }
    }
    for (size_t i = 0; i < N; i++) {
        b.erosion[i] = b.weight[i] > 0 ? b.erosion[i] / b.weight[i] : 0.0f;
    }
}

void walkDistance(const PreparedScene::Data& d, PaintContext::Buffers& b, double S, double ox, double oy,
                  int w, int h) {
    const double band = ochre::EROSION.walkM * upm;
    b.walkDist.assign(static_cast<size_t>(w) * static_cast<size_t>(h), NO_DISTANCE);
    const double vx1 = ox + w / S, vy1 = oy + h / S;
    for (const std::array<double, 4>& s : d.walk) {
        const double x0 = std::min(s[0], s[2]) - band, x1 = std::max(s[0], s[2]) + band;
        const double y0 = std::min(s[1], s[3]) - band, y1 = std::max(s[1], s[3]) + band;
        if (x1 < ox || x0 > vx1 || y1 < oy || y0 > vy1) {
            continue;
        }
        const int cx0 = std::max(0, static_cast<int>(std::floor((x0 - ox) * S))),
                  cx1 = std::min(w, static_cast<int>(std::ceil((x1 - ox) * S)) + 1);
        const int cy0 = std::max(0, static_cast<int>(std::floor((y0 - oy) * S))),
                  cy1 = std::min(h, static_cast<int>(std::ceil((y1 - oy) * S)) + 1);
        const double dx = s[2] - s[0], dy = s[3] - s[1], ll = dx * dx + dy * dy;
        for (int y = cy0; y < cy1; y++) {
            const double py = oy + (y + 0.5) / S - s[1];
            for (int x = cx0; x < cx1; x++) {
                const double px = ox + (x + 0.5) / S - s[0];
                const double t = ll > 0 ? std::clamp((px * dx + py * dy) / ll, 0.0, 1.0) : 0;
                const double ex = px - t * dx, ey = py - t * dy;
                float& slot =
                    b.walkDist[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
                slot = std::min(slot, static_cast<float>(std::sqrt(ex * ex + ey * ey)));
            }
        }
    }
}
} // namespace prkos::terrain::paint
