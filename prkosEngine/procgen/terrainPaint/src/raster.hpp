// Scan conversion for the terrain painter (private): what the reference leaves to Canvas2D fills.
//
// Two scanners share one convention. A scanner is asked for `rows` horizontal sample lines at
// y = yFirst + row * yStep (pixel coordinates) and reports, per line, the spans [xa, xb) inside the shape.
// The caller turns a span into samples:
//   - attributes (owner face, depth, normal): one line through the pixel centres (yFirst 0.5, yStep 1),
//     pixels whose centre lies in the span. Nothing is blended, so a pixel has the exact attributes of ONE
//     face, and faces that share an edge share its pixels without a gap or an overlap: the x of an edge at a
//     line is always computed from its upper end point with the same expression.
//   - coverage for the anti-aliased alpha: several lines per pixel row, see CoveragePlane.
#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace prkos::terrain::paint::raster {
/// First sample index at or after x for samples at (i + 0.5): pixels [centreStart(xa), centreStart(xb))
/// have their centres in [xa, xb).
inline int centreStart(double x, int limit) {
    const double c = std::ceil(x - 0.5);
    return c <= 0 ? 0 : c >= limit ? limit : static_cast<int>(c);
}

/// @brief Scan converter for arbitrary rings with the even-odd or the nonzero rule.
/// @brief Snap a pixel coordinate to a lattice of 2^-20 pixels.
/// @details Tile independence: the same world point has pixel coordinates in two tiles that differ by a whole
/// number of pixels only up to rounding, and an edge that runs exactly through a sample (common with the tidy
/// coordinates of generated outlines) would fall on different sides of it in the two tiles. Snapped corners
/// and snapped crossings differ by exactly that whole number, so both tiles decide alike.
inline double snap(double v) {
    return std::floor(v * 1048576.0 + 0.5) * (1.0 / 1048576.0);
}

class PolygonScanner {
public:
    void begin() {
        input.clear();
    }
    /// @brief Add one edge in pixel coordinates (horizontal edges are ignored).
    void add(double xa, double ya, double xb, double yb) {
        xa = snap(xa);
        ya = snap(ya);
        xb = snap(xb);
        yb = snap(yb);
        if (ya < yb) {
            input.push_back({xa, ya, xb, yb, 1});
        } else if (yb < ya) {
            input.push_back({xb, yb, xa, ya, -1});
        }
    }
    /// @brief Add a closed ring `[x0, y0, x1, y1, ...]` given in world units: pixel = (world - origin) *
    /// scale.
    void addRing(const double* xy, size_t count, double ox, double oy, double scale) {
        if (count < 6) {
            return;
        }
        double px = (xy[count - 2] - ox) * scale, py = (xy[count - 1] - oy) * scale;
        for (size_t i = 0; i < count; i += 2) {
            const double qx = (xy[i] - ox) * scale, qy = (xy[i + 1] - oy) * scale;
            add(px, py, qx, qy);
            px = qx;
            py = qy;
        }
    }
    /// @brief Report the spans of every sample line: `span(row, xa, xb)` with xa < xb, left to right.
    template <class Span> void scan(double yFirst, double yStep, int rows, bool nonzero, Span&& span) {
        work.clear();
        const double inv = 1 / yStep;
        for (const Input& e : input) {
            const int first = rowAt((e.y0 - yFirst) * inv, rows), last = rowAt((e.y1 - yFirst) * inv, rows);
            if (first < last) {
                work.push_back({e.x0, e.y0, (e.x1 - e.x0) / (e.y1 - e.y0), first, last, e.dir});
            }
        }
        std::sort(work.begin(), work.end(), [](const Work& a, const Work& b) { return a.first < b.first; });
        active.clear();
        size_t next = 0;
        int row = work.empty() ? rows : work[0].first;
        while (row < rows) {
            while (next < work.size() && work[next].first <= row) {
                active.push_back({0, static_cast<std::uint32_t>(next++)});
            }
            const double y = yFirst + row * yStep;
            size_t n = 0;
            for (size_t i = 0; i < active.size(); i++) {
                const Work& e = work[active[i].edge];
                if (e.last > row) {
                    active[n++] = {snap(e.x0 + (y - e.y0) * e.slope), active[i].edge};
                }
            }
            active.resize(n);
            if (n == 0) {
                if (next == work.size()) {
                    break;
                }
                row = work[next].first;
                continue;
            }
            for (size_t i = 1; i < n; i++) { // insertion sort: the order hardly changes from line to line
                const Active a = active[i];
                size_t k = i;
                while (k > 0 && active[k - 1].x > a.x) {
                    active[k] = active[k - 1];
                    k--;
                }
                active[k] = a;
            }
            if (nonzero) {
                int winding = 0;
                double start = 0;
                for (size_t i = 0; i < n; i++) {
                    const int before = winding;
                    winding += work[active[i].edge].dir;
                    if (before == 0 && winding != 0) {
                        start = active[i].x;
                    } else if (before != 0 && winding == 0 && start < active[i].x) {
                        span(row, start, active[i].x);
                    }
                }
            } else {
                for (size_t i = 0; i + 1 < n; i += 2) {
                    if (active[i].x < active[i + 1].x) {
                        span(row, active[i].x, active[i + 1].x);
                    }
                }
            }
            row++;
        }
    }

private:
    struct Input {
        double x0, y0, x1, y1; // y0 < y1
        int dir;
    };
    struct Work {
        double x0, y0, slope;
        int first, last; // sample lines [first, last)
        int dir;
    };
    struct Active {
        double x;
        std::uint32_t edge;
    };
    static int rowAt(double r, int rows) {
        const double c = std::ceil(r);
        return c <= 0 ? 0 : c >= rows ? rows : static_cast<int>(c);
    }
    std::vector<Input> input;
    std::vector<Work> work;
    std::vector<Active> active;
};

/// @brief Scan a convex polygon with n <= 8 corners (pixel coordinates): one span per sample line.
template <class Span>
void scanConvex(const double* cornerX, const double* cornerY, int n, double yFirst, double yStep, int rows,
                Span&& span) {
    double px[8], py[8];
    for (int i = 0; i < n; i++) {
        px[i] = snap(cornerX[i]);
        py[i] = snap(cornerY[i]);
    }
    double ymin = py[0], ymax = py[0];
    for (int i = 1; i < n; i++) {
        ymin = std::min(ymin, py[i]);
        ymax = std::max(ymax, py[i]);
    }
    const double inv = 1 / yStep, r0 = std::ceil((ymin - yFirst) * inv),
                 r1 = std::ceil((ymax - yFirst) * inv);
    const int first = r0 <= 0 ? 0 : r0 >= rows ? rows : static_cast<int>(r0);
    const int last = r1 <= 0 ? 0 : r1 >= rows ? rows : static_cast<int>(r1);
    if (first >= last) {
        return;
    }
    // every edge from its upper end point, like PolygonScanner (shared edges give the same x)
    double ex[8], ey0[8], ey1[8], es[8];
    int edges = 0;
    for (int i = 0; i < n; i++) {
        const int j = i + 1 == n ? 0 : i + 1;
        if (py[i] == py[j]) {
            continue;
        }
        const int a = py[i] < py[j] ? i : j, b = a == i ? j : i;
        ex[edges] = px[a];
        ey0[edges] = py[a];
        ey1[edges] = py[b];
        es[edges] = (px[b] - px[a]) / (py[b] - py[a]);
        edges++;
    }
    for (int row = first; row < last; row++) {
        const double y = yFirst + row * yStep;
        double xl = 1e300, xr = -1e300;
        for (int e = 0; e < edges; e++) {
            if (ey0[e] <= y && y < ey1[e]) {
                const double x = snap(ex[e] + (y - ey0[e]) * es[e]);
                xl = std::min(xl, x);
                xr = std::max(xr, x);
            }
        }
        if (xl < xr) {
            span(row, xl, xr);
        }
    }
}

/// @brief Coverage of the pixels by the UNION of everything drawn: the anti-aliased alpha of the picture.
/// @details SUB sample lines per pixel row, 8 samples per pixel on each (one bit per sample). Shapes only set
/// bits, so two faces that share an edge cover their common pixels exactly once: no seams and no background
/// bleeding at shared edges, whatever the drawing order (8-bit alpha blending, which the reference has to
/// use, leaves 75 % there).
class CoveragePlane {
public:
    static constexpr int SUB = 4;
    void reset(int w, int h) {
        width = w;
        height = h;
        bits.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * SUB, 0);
    }
    static constexpr double yFirst() {
        return 0.5 / SUB;
    }
    static constexpr double yStep() {
        return 1.0 / SUB;
    }
    int rows() const {
        return height * SUB;
    }
    /// @brief Cover the samples of line `row` (0 .. rows()) that lie in [xa, xb) (pixel coordinates).
    void cover(int row, double xa, double xb) {
        const int sa = centreStart(xa * 8, width * 8), sb = centreStart(xb * 8, width * 8);
        if (sa >= sb) {
            return;
        }
        std::uint8_t* line = bits.data() + static_cast<size_t>(row) * static_cast<size_t>(width);
        const int ba = sa >> 3, bb = (sb - 1) >> 3;
        const std::uint8_t head = static_cast<std::uint8_t>(0xff << (sa & 7));
        const std::uint8_t tail = static_cast<std::uint8_t>(0xff >> (7 - ((sb - 1) & 7)));
        if (ba == bb) {
            line[ba] |= head & tail;
            return;
        }
        line[ba] |= head;
        if (bb > ba + 1) {
            std::memset(line + ba + 1, 0xff, static_cast<size_t>(bb - ba - 1));
        }
        line[bb] |= tail;
    }
    /// @return Covered samples of pixel (x, y): 0 .. SUB * 8.
    int samples(int x, int y) const {
        int n = 0;
        const size_t at = static_cast<size_t>(y) * SUB * static_cast<size_t>(width) + static_cast<size_t>(x);
        for (int k = 0; k < SUB; k++) {
            n += std::popcount(bits[at + static_cast<size_t>(k) * static_cast<size_t>(width)]);
        }
        return n;
    }
    static constexpr int full() {
        return SUB * 8;
    }

private:
    int width{}, height{};
    std::vector<std::uint8_t> bits;
};
} // namespace prkos::terrain::paint::raster
