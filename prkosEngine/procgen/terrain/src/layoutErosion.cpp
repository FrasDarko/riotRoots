// Port of src/layout.js (Rock.layout), part 3: step 11 of generate(), the differential erosion, and
// closedPockets. Keep the order of floating-point operations: see DETERMINISM.md.
#include "layoutInternal.hpp"
#include "prkos/procgen/terrain/parallel.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace prkos::terrain::layout::detail {
namespace {
using core::clamp;
using core::perlin;

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

size_t at(int i) {
    return static_cast<size_t>(i);
}

// closed air pockets in a window of 1-unit samples (step 11): open samples (crumbs count as open, they
// fall) not 4-connected to the window's border, made by the erosion only -> a mask of samples to keep
// (with the rock samples around them: edges between samples), or an empty mask (null in the reference).
std::vector<std::uint8_t> closedPockets(const Layout& L, Probe& q, const ErodeWindow& win,
                                        std::vector<std::uint8_t>& open, std::vector<std::uint8_t>& mask,
                                        std::vector<std::int32_t>& fst,
                                        const std::vector<std::uint8_t>& open0, double ex0, double ey0,
                                        double g, int nx, int ny) {
    const int W2 = win.w, H2 = win.h, N = W2 * H2;
    for (int k = 0; k < N; k++) {
        if (mask[at(k)]) {
            open[at(k)] = 1;
        }
    }
    std::vector<std::uint8_t> oseen(at(N), 0);
    const auto flood = [&](int sp, std::vector<int>* cells) {
        while (sp) {
            const int k = fst[at(--sp)], i = k % W2;
            if (cells) {
                cells->push_back(k);
            }
            if (i > 0 && open[at(k - 1)] && !oseen[at(k - 1)]) {
                oseen[at(k - 1)] = 1;
                fst[at(sp++)] = k - 1;
            }
            if (i < W2 - 1 && open[at(k + 1)] && !oseen[at(k + 1)]) {
                oseen[at(k + 1)] = 1;
                fst[at(sp++)] = k + 1;
            }
            if (k >= W2 && open[at(k - W2)] && !oseen[at(k - W2)]) {
                oseen[at(k - W2)] = 1;
                fst[at(sp++)] = k - W2;
            }
            if (k + W2 < N && open[at(k + W2)] && !oseen[at(k + W2)]) {
                oseen[at(k + W2)] = 1;
                fst[at(sp++)] = k + W2;
            }
        }
    };
    int sp = 0;
    for (int i = 0; i < W2; i++) {
        for (const int j : {0, H2 - 1}) {
            const int k = j * W2 + i;
            if (open[at(k)] && !oseen[at(k)]) {
                oseen[at(k)] = 1;
                fst[at(sp++)] = k;
            }
        }
    }
    for (int j = 0; j < H2; j++) {
        for (const int i : {0, W2 - 1}) {
            const int k = j * W2 + i;
            if (open[at(k)] && !oseen[at(k)]) {
                oseen[at(k)] = 1;
                fst[at(sp++)] = k;
            }
        }
    }
    flood(sp, nullptr);
    std::vector<std::uint8_t> fill;
    std::vector<int> cells;
    for (int k0 = 0; k0 < N; k0++) {
        if (!open[at(k0)] || oseen[at(k0)]) {
            continue;
        }
        cells.clear();
        oseen[at(k0)] = 1;
        fst[0] = k0;
        flood(1, &cells);
        // only air the erosion made (front rock without it): a hole that was closed before stays as it was
        // (e.g. an opening closed off by talus; its samples over a node that was open are tried first, so
        // it is found at once)
        const auto at0 = [&](int k) {
            const double x = win.x0 + k % W2, y = win.y0 + k / W2;
            const double i = jsm::round((x - ex0) / g), j = jsm::round((y - ey0) / g);
            return i >= 0 && j >= 0 && i < nx && j < ny &&
                   open0[static_cast<size_t>(j) * at(nx) + static_cast<size_t>(i)] != 0;
        };
        // (the reference sets L.erode = null around these calls: the classification without the erosion)
        const auto was = [&](int k) {
            const double x = win.x0 + k % W2, y = win.y0 + k / W2;
            return regionAt(q, L, nullptr, x, y) != Region::Front;
        };
        const bool made = !std::any_of(cells.begin(), cells.end(), [&](int k) { return at0(k) && was(k); }) &&
                          !std::any_of(cells.begin(), cells.end(), [&](int k) { return !at0(k) && was(k); });
        if (!made) {
            continue;
        }
        if (fill.empty()) {
            fill.assign(at(N), 0);
        }
        for (const int k : cells) {
            mask[at(k)] = 0; // a crumb inside the pocket is held by the filled rock
            const int i = k % W2, j = k / W2;
            for (int dj = -1; dj <= 1; dj++) {
                for (int di = -1; di <= 1; di++) {
                    const int a2 = i + di, b2 = j + dj, o = b2 * W2 + a2;
                    if (a2 >= 0 && b2 >= 0 && a2 < W2 && b2 < H2 && (!open[at(o)] || o == k)) {
                        fill[at(o)] = 1;
                    }
                }
            }
        }
    }
    return fill;
}
} // namespace

// ---- 11. differential erosion: distance of every rock point to open space on its left / right
// (open = not solid in the collision: air, galleries, arches). Built from the uneroded classification.
void differentialErosion(Layout& L, std::size_t underCount) {
    const Params& P = L.P;
    const double G = L.G, seed = L.seed;
    L.erode.reset();
    if (!(P.erosion > 0.01)) {
        return;
    }
    Probe q;
    const double g = ERODE.grid;
    const double ex0 = std::floor((L.x0 - g) / g) * g, ey0 = std::floor((L.minTop - g) / g) * g;
    const int nx = static_cast<int>(std::ceil((L.x1 + g - ex0) / g)) + 1;
    const int ny = static_cast<int>(std::ceil((G - ey0) / g)) + 1;
    const size_t cellCount = at(nx) * at(ny);
    std::vector<std::uint8_t> solid(cellCount), rock(cellCount);
    std::vector<float> dep(cellCount), bdep(cellCount);
    std::vector<std::uint8_t> open0(cellCount); // open in the collision before the erosion
    std::vector<float> dD(cellCount); // distance down through front rock / blocks to open space or a gallery
    std::vector<double> ys(at(ny));
    for (int j = 0; j < ny; j++) {
        ys[at(j)] = std::min(G, ey0 + j * g);
    }
    // the air of a cove behind its cliff face and of an arch or leg opening counts as rock here: the stem
    // under a cantilever is one smooth sweep, the sides of an arch follow its curve - their soft beds are
    // not worn back into notches (user: the erosion notches on the sides of the arches looked random; with
    // the same warp as the classification)
    const auto keepAir = [&](Probe& p, double x, double y) {
        const double wx = x + L.warpA * perlin(x * 0.013, y * 0.013, seed + 11);
        const double wy = y + L.warpA * perlin(x * 0.013 + 17.3, y * 0.013 + 5.1, seed + 12);
        for (size_t n = 0; n < underCount; n++) {
            const Void& e = L.voids[n];
            if ((x - e.xm) * e.xDir > 0 && std::abs(wx - e.cx) < e.R && std::abs(wy - e.cy) < e.R &&
                inCove(e, wx, wy)) {
                return true;
            }
        }
        const std::vector<int>& lst = L.voidBk[static_cast<size_t>(clamp(std::floor(x / L.BK), 0, L.NB - 1))];
        for (const int index : lst) {
            const Void& e = L.voids[at(index)];
            if (e.kind == VoidKind::Arch && std::abs(wx - e.cx) < e.R && std::abs(wy - e.cy) < e.R &&
                ellFront(p, e, wx, wy) <= 1) {
                return true;
            }
        }
        return false;
    };
    // every column on its own (several threads)
    parallelRanges(nx, 8, [&](int begin, int end) {
        Probe p;
        std::vector<double> depths(at(ny)), bdepths(at(ny));
        std::vector<Region> codes(at(ny));
        for (int i = begin; i < end; i++) {
            regionColumn(p, L, nullptr, ex0 + i * g, ys, codes, depths, bdepths);
            for (int j = 0; j < ny; j++) {
                const size_t k = at(j) * at(nx) + at(i);
                const Region code = codes[at(j)];
                const double y = ys[at(j)];
                solid[k] =
                    code == Region::Front || code == Region::Block ||
                            ((code == Region::Air || code == Region::Arch) && keepAir(p, ex0 + i * g, y))
                        ? 1
                        : 0;
                // incl. gallery back walls (they hold upper levels), without the inner arch surface (not a
                // support)
                rock[k] = (code != Region::Air && code != Region::Arch) || y >= G ? 1 : 0;
                open0[k] = code != Region::Front && code != Region::Block && y < G ? 1 : 0;
                dep[k] = static_cast<float>(code == Region::Front ? depths[at(j)] : NaN);
                bdep[k] = static_cast<float>(code == Region::Front ? bdepths[at(j)] : NaN);
            }
            double d = 1e6;
            for (int j = ny - 1; j >= 0; j--) {
                const Region code = codes[at(j)];
                d = code == Region::Front || code == Region::Block || ys[at(j)] >= G ? d + g : 0;
                dD[at(j) * at(nx) + at(i)] = static_cast<float>(d);
            }
        }
    });
    // dL / dR: distance to open space on the left / right; fL / fR: the least rock below (dD) on the way
    // from that face (the floor rule of ERODE fades the recess out towards its face, never only near it:
    // that left closed air pockets)
    Erode E;
    E.dL.assign(cellCount, 0.0f);
    E.dR.assign(cellCount, 0.0f);
    E.fL.assign(cellCount, 0.0f);
    E.fR.assign(cellCount, 0.0f);
    for (int j = 0; j < ny; j++) {
        double last = -1e6, m = 1e6;
        for (int i = 0; i < nx; i++) {
            const size_t k = at(j) * at(nx) + at(i);
            if (!solid[k]) {
                last = i;
                m = 1e6;
            } else {
                m = std::min(m, static_cast<double>(dD[k]));
            }
            E.dL[k] = static_cast<float>((i - last) * g);
            E.fL[k] = static_cast<float>(m);
        }
        last = 1e6;
        m = 1e6;
        for (int i = nx - 1; i >= 0; i--) {
            const size_t k = at(j) * at(nx) + at(i);
            if (!solid[k]) {
                last = i;
                m = 1e6;
            } else {
                m = std::min(m, static_cast<double>(dD[k]));
            }
            E.dR[k] = static_cast<float>((last - i) * g);
            E.fR[k] = static_cast<float>(m);
        }
    }
    // exposure = true 2D distance to open space (smooth on sloped / curved faces; a per-row horizontal
    // distance jumps from column to column there and leaves a comb of thin teeth); dL + dR = row width,
    // for the stems
    E.x0 = ex0;
    E.y0 = ey0;
    E.g = g;
    E.nx = nx;
    E.ny = ny;
    E.amount = P.erosion;
    E.protect.assign(cellCount, 0);
    E.fallen.assign(cellCount, 0);
    // no floating islands: rock that the erosion would cut off from the ground keeps the eroded cells
    // around it
    const int total = nx * ny;
    std::vector<std::uint8_t> er(cellCount), seen(cellCount), comp(cellCount);
    std::vector<std::int32_t> st(cellCount);
    std::vector<int> cells;
    // whether the soft bed of a cell is worn back: the same in every pass (eroded() reads E.protect only
    // at the cell itself, which the passes test first, and E.fills only after them), so it is decided
    // once, row by row on several threads
    std::vector<std::uint8_t> worn(cellCount);
    parallelRanges(ny, 4, [&](int begin, int end) {
        for (int k = begin * nx; k < end * nx; k++) {
            const double depth = static_cast<double>(dep[at(k)]);
            worn[at(k)] = rock[at(k)] && depth == depth &&
                                  eroded(L, &E, ex0 + (k % nx) * g, ey0 + (k / nx) * g, depth,
                                         static_cast<double>(bdep[at(k)]))
                              ? 1
                              : 0;
        }
    });
    for (int pass = 0; pass < 12; pass++) {
        for (int k = 0; k < total; k++) {
            er[at(k)] = rock[at(k)] && (E.fallen[at(k)] || (!E.protect[at(k)] && worn[at(k)])) ? 1 : 0;
        }
        std::fill(seen.begin(), seen.end(), std::uint8_t{0});
        int sp = 0;
        for (int i = 0; i < nx; i++) {
            const int k = (ny - 1) * nx + i;
            if (rock[at(k)] && !er[at(k)]) {
                seen[at(k)] = 1;
                st[at(sp++)] = k;
            }
        }
        while (sp) {
            const int k = st[at(--sp)], i = k % nx, j = k / nx;
            const int around[4] = {i > 0 ? k - 1 : -1, i < nx - 1 ? k + 1 : -1, j > 0 ? k - nx : -1,
                                   j < ny - 1 ? k + nx : -1};
            for (const int o : around) {
                if (o >= 0 && !seen[at(o)] && rock[at(o)] && !er[at(o)]) {
                    seen[at(o)] = 1;
                    st[at(sp++)] = o;
                }
            }
        }
        // pieces the erosion would cut off: a small one falls (removed), a large one keeps the whole eroded
        // band around it (a full-width connection - protecting only the cells next to it would leave thin
        // stilts)
        int fixed = 0;
        std::fill(comp.begin(), comp.end(), std::uint8_t{0});
        for (int k0 = 0; k0 < total; k0++) {
            if (!rock[at(k0)] || er[at(k0)] || seen[at(k0)] || comp[at(k0)]) {
                continue;
            }
            cells.clear();
            int i0 = nx, i1 = -1, j0 = ny, j1 = -1, sp3 = 0;
            comp[at(k0)] = 1;
            st[at(sp3++)] = k0;
            while (sp3) {
                const int k = st[at(--sp3)], i = k % nx, j = k / nx;
                cells.push_back(k);
                i0 = std::min(i0, i);
                i1 = std::max(i1, i);
                j0 = std::min(j0, j);
                j1 = std::max(j1, j);
                const int around[4] = {i > 0 ? k - 1 : -1, i < nx - 1 ? k + 1 : -1, j > 0 ? k - nx : -1,
                                       j < ny - 1 ? k + nx : -1};
                for (const int o : around) {
                    if (o >= 0 && rock[at(o)] && !er[at(o)] && !seen[at(o)] && !comp[at(o)]) {
                        comp[at(o)] = 1;
                        st[at(sp3++)] = o;
                    }
                }
            }
            if (static_cast<double>(cells.size()) * g * g < ERODE.fallArea) {
                for (const int k : cells) {
                    if (!E.fallen[at(k)]) {
                        E.fallen[at(k)] = 1;
                        fixed++;
                    }
                }
            } else {
                for (int j = std::max(0, j0 - 4); j <= std::min(ny - 1, j1 + 4); j++) {
                    for (int i = std::max(0, i0 - 4); i <= std::min(nx - 1, i1 + 4); i++) {
                        const size_t o = at(j) * at(nx) + at(i);
                        if (er[o] && !E.fallen[o] && !E.protect[o]) {
                            E.protect[o] = 1;
                            fixed++;
                        }
                    }
                }
            }
        }
        if (!fixed) {
            break;
        }
    }
    // crumbs below the grid's resolution: around every group of eroded cells, classify again (eroded) on a
    // 1-unit grid; rock surrounded by air inside that window is cut off -> removed (exact, local). In the
    // same window, closed air pockets: air the erosion made that no longer reaches any other open space ->
    // filled back (the recess of a soft bed can start a little inside the face, behind a lip kept by the cap
    // band, a hard shelf or the floor rule; the collision got a closed hole there)
    // (E.crumbs and E.fills stay empty until all windows are done, as in the reference)
    std::vector<ErodeWindow> crumbs, fills;
    std::vector<std::uint8_t> lab(cellCount), fs, open, fseen;
    std::vector<std::int32_t> fst;
    std::vector<double> fy;
    std::vector<Region> fc;
    for (int k0 = 0; k0 < total; k0++) {
        if (!er[at(k0)] || lab[at(k0)]) {
            continue;
        }
        int i0 = nx, i1 = -1, j0 = ny, j1 = -1, sp2 = 0;
        lab[at(k0)] = 1;
        st[at(sp2++)] = k0;
        while (sp2) {
            const int k = st[at(--sp2)], i = k % nx, j = k / nx;
            i0 = std::min(i0, i);
            i1 = std::max(i1, i);
            j0 = std::min(j0, j);
            j1 = std::max(j1, j);
            for (int dj = -2; dj <= 2; dj++) {
                for (int di = -2; di <= 2; di++) {
                    const int a2 = i + di, b2 = j + dj;
                    if (a2 < 0 || b2 < 0 || a2 >= nx || b2 >= ny) {
                        continue;
                    }
                    const int o = b2 * nx + a2;
                    if (er[at(o)] && !lab[at(o)]) {
                        lab[at(o)] = 1;
                        st[at(sp2++)] = o;
                    }
                }
            }
        }
        const double wx0 = ex0 + (i0 - 4) * g, wy0 = ey0 + (j0 - 4) * g;
        const double fw = (i1 - i0 + 8) * g + 1, fh = (j1 - j0 + 8) * g + 1;
        const int W2 = static_cast<int>(std::ceil(fw)), H2 = static_cast<int>(std::ceil(fh));
        const size_t samples = at(W2) * at(H2);
        fy.resize(at(H2));
        fc.resize(at(H2));
        fs.assign(samples, 0);
        open.assign(samples, 0); // open in the collision (air, gallery band, arch)
        for (int j = 0; j < H2; j++) {
            fy[at(j)] = wy0 + j;
        }
        for (int i = 0; i < W2; i++) {
            regionColumn(q, L, &E, wx0 + i, fy, fc, {}, {});
            for (int j = 0; j < H2; j++) {
                const Region code = fc[at(j)];
                const size_t k = at(j) * at(W2) + at(i);
                fs[k] = (code != Region::Air && code != Region::Arch) || fy[at(j)] >= G ? 1 : 0;
                open[k] = code != Region::Front && code != Region::Block && fy[at(j)] < G ? 1 : 0;
            }
        }
        fseen.assign(samples, 0);
        fst.resize(samples);
        int fp = 0;
        for (int i = 0; i < W2; i++) {
            for (const int j : {0, H2 - 1}) {
                const int k = j * W2 + i;
                if (fs[at(k)] && !fseen[at(k)]) {
                    fseen[at(k)] = 1;
                    fst[at(fp++)] = k;
                }
            }
        }
        for (int j = 0; j < H2; j++) {
            for (const int i : {0, W2 - 1}) {
                const int k = j * W2 + i;
                if (fs[at(k)] && !fseen[at(k)]) {
                    fseen[at(k)] = 1;
                    fst[at(fp++)] = k;
                }
            }
        }
        while (fp) {
            const int k = fst[at(--fp)], i = k % W2, j = k / W2;
            for (int dj = -1; dj <= 1; dj++) {
                for (int di = -1; di <= 1; di++) {
                    const int a2 = i + di, b2 = j + dj;
                    if (a2 < 0 || b2 < 0 || a2 >= W2 || b2 >= H2) {
                        continue;
                    }
                    const int o = b2 * W2 + a2;
                    if (fs[at(o)] && !fseen[at(o)]) {
                        fseen[at(o)] = 1;
                        fst[at(fp++)] = o;
                    }
                }
            }
        }
        std::vector<std::uint8_t> mask(samples, 0);
        bool any = false;
        for (int k = 0; k < W2 * H2; k++) {
            if (fs[at(k)] && !fseen[at(k)]) { // dilate by one unit (edges between samples)
                const int i = k % W2, j = k / W2;
                for (int dj = -1; dj <= 1; dj++) {
                    for (int di = -1; di <= 1; di++) {
                        const int a2 = i + di, b2 = j + dj;
                        if (a2 >= 0 && b2 >= 0 && a2 < W2 && b2 < H2 && !fseen[at(b2 * W2 + a2)]) {
                            mask[at(b2 * W2 + a2)] = 1;
                        }
                    }
                }
                any = true;
            }
        }
        ErodeWindow window;
        window.x0 = wx0;
        window.y0 = wy0;
        window.w = W2;
        window.h = H2;
        // closedPockets clears the crumbs inside a pocket it fills; the reference has pushed the mask by
        // then and changes it through the shared array, so the crumb is stored after the call here
        std::vector<std::uint8_t> fill =
            closedPockets(L, q, window, open, mask, fst, open0, ex0, ey0, g, nx, ny);
        if (any) {
            ErodeWindow crumb = window;
            crumb.mask = std::move(mask);
            crumbs.push_back(std::move(crumb));
        }
        if (!fill.empty()) {
            window.mask = std::move(fill);
            fills.push_back(std::move(window));
        }
    }
    E.crumbs = std::move(crumbs);
    E.fills = std::move(fills);
    L.erode = std::move(E);
}
} // namespace prkos::terrain::layout::detail
