// Port of src/trace.js (Rock.trace). Keep the order of floating-point operations and the order in
// which cells are visited (it is the order of the returned rings): see DETERMINISM.md.
#include "prkos/procgen/terrain/trace.hpp"

#include "prkos/procgen/terrain/parallel.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace prkos::terrain::trace {
namespace {
constexpr std::uint8_t UNSET = 255;

/// `a || b` of the reference for an option: zero and NaN select the default.
double orDefault(double value, double fallback) {
    return value == 0 || std::isnan(value) ? fallback : value;
}
/// `clampI(Math.floor(v), a, b)` with integer bounds. Clamped as a double first, so that an infinite
/// or huge v (an empty layout has an infinite band top) never reaches the integer conversion.
int clampFloor(double v, int a, int b) {
    const double f = std::floor(v);
    return f < a ? a : f > b ? b : static_cast<int>(f);
}
} // namespace

// ---------------------------------------------------------------- sparse region field
Field sampleField(const layout::Layout& L, const FieldOptions& opts) {
    const double g = orDefault(opts.grid, 2);
    const int q = static_cast<int>(std::max(2.0, jsm::round(orDefault(opts.coarse, 6) / g)));
    const double capBand = orDefault(opts.capBand, 0);
    const double W = L.W, H = L.H, G = L.G, C = g * q;
    const double y0 = std::max(0.0, std::floor((L.minTop - 8) / C) * C); // band top, aligned to coarse cells
    const int nCx = static_cast<int>(std::max(1.0, std::ceil(W / C)));
    const int nCy = static_cast<int>(std::max(1.0, std::ceil((H - y0) / C)));
    const int nx = nCx * q + 1, ny = nCy * q + 1;
    const auto node = [nx](int i, int j) { return static_cast<std::size_t>(j) * nx + i; };
    const auto coarse = [nCx](int I, int J) { return static_cast<std::size_t>(J) * nCx + I; };

    Field F;
    F.nx = nx;
    F.ny = ny;
    F.q = q;
    F.nCx = nCx;
    F.nCy = nCy;
    F.x0 = 0; // X(i) = 0 + i * g: adding zero is exact, so this is the reference's i * g
    F.y0 = y0;
    F.g = g;
    F.capBand = capBand;
    F.val.assign(static_cast<std::size_t>(nx) * ny, UNSET);
    std::vector<std::uint8_t>& val = F.val;
    const auto outside = [&](double x, double y) { return x < 0 || x > W || y < 0 || y > H; };

    // evaluate a list of node rows in one column (with the scratch of the range of columns it is in: the
    // columns are evaluated on several threads, each writes only its own nodes)
    struct Scratch {
        std::vector<double> ys, depths;
        std::vector<int> js;
        std::vector<layout::Region> codes;
    };
    const auto column = [&](Scratch& scratch, int i, const std::vector<int>& list) {
        auto& [ys, depths, js, codes] = scratch;
        const double x = F.X(i);
        ys.clear();
        js.clear();
        for (const int j : list) {
            if (val[node(i, j)] != UNSET) {
                continue;
            }
            js.push_back(j);
            ys.push_back(F.Y(j));
        }
        if (js.empty()) {
            return;
        }
        if (x < 0 || x > W) {
            for (const int j : js) {
                val[node(i, j)] = OUT;
            }
            return;
        }
        codes.resize(ys.size());
        depths.resize(ys.size());
        layout::regionColumn(L, x, ys, codes, depths);
        for (std::size_t k = 0; k < js.size(); k++) {
            const double y = ys[k];
            int v = static_cast<int>(codes[k]);
            if (codes[k] == layout::Region::Front && depths[k] < capBand) {
                v |= CAP;
            }
            if (y > G) {
                v |= BELOW;
            }
            val[node(i, js[k])] = static_cast<std::uint8_t>(outside(x, y) ? OUT : v);
        }
    };

    // run `each(scratch, i)` for i in [0, count), on several threads, a scratch per range of columns
    const auto parallelColumns = [&](int count, const auto& each) {
        parallelRanges(count, 8, [&](int begin, int end) {
            Scratch scratch;
            for (int i = begin; i < end; i++) {
                each(scratch, i);
            }
        });
    };

    // 1. coarse nodes
    std::vector<int> coarseRows;
    for (int J = 0; J <= nCy; J++) {
        coarseRows.push_back(J * q);
    }
    parallelColumns(nCx + 1, [&](Scratch& scratch, int I) { column(scratch, I * q, coarseRows); });

    // 2. active cells: corners differ, or a small feature overlaps the cell
    std::vector<std::uint8_t> act(static_cast<std::size_t>(nCx) * nCy, 0);
    const auto cv = [&](int I, int J) { return val[node(I * q, J * q)]; };
    for (int J = 0; J < nCy; J++) {
        for (int I = 0; I < nCx; I++) {
            const std::uint8_t a = cv(I, J);
            if (cv(I + 1, J) != a || cv(I, J + 1) != a || cv(I + 1, J + 1) != a) {
                act[coarse(I, J)] = 1;
            }
        }
    }
    const auto markBox = [&](double bx0, double by0, double bx1, double by1) {
        const int I0 = clampFloor(bx0 / C, 0, nCx - 1), I1 = clampFloor(bx1 / C, 0, nCx - 1);
        const int J0 = clampFloor((by0 - y0) / C, 0, nCy - 1), J1 = clampFloor((by1 - y0) / C, 0, nCy - 1);
        for (int J = J0; J <= J1; J++) {
            for (int I = I0; I <= I1; I++) {
                act[coarse(I, J)] = 1;
            }
        }
    };
    for (const layout::Block& b : L.blocks) {
        markBox(b.minx - 2, b.miny - 2, b.maxx + 2, b.maxy + 2);
    }
    for (const layout::Void& e : L.openings) {
        markBox(e.cx - e.R - 6, e.cy - e.R - 6, e.cx + e.R + 6, e.cy + e.R + 6);
    }
    for (const layout::Void& e : L.voids) {
        if (e.kind != layout::VoidKind::Hole) {
            markBox(e.cx - e.R - 6, e.cy - e.R - 6, e.cx + e.R + 6, e.cy + e.R + 6);
        }
    }
    // dilate by one cell (edges near a cell border, dilation of the back layer)
    std::vector<std::uint8_t> act2 = act;
    for (int J = 0; J < nCy; J++) {
        for (int I = 0; I < nCx; I++) {
            if (!act[coarse(I, J)]) {
                continue;
            }
            for (int dj = -1; dj <= 1; dj++) {
                for (int di = -1; di <= 1; di++) {
                    const int a = I + di, b = J + dj;
                    if (a >= 0 && b >= 0 && a < nCx && b < nCy) {
                        act2[coarse(a, b)] = 1;
                    }
                }
            }
        }
    }

    // 3. refine active cells (column by column): the node rows of the cells of every column of coarse cells
    // that are active and not done yet, then every column of nodes with those of the coarse columns it
    // borders (a node takes the same value whichever list evaluates it)
    std::vector<std::vector<int>> rows(static_cast<std::size_t>(nCx));
    std::vector<std::uint8_t> done(static_cast<std::size_t>(nCx) * nCy, 0);
    const auto refine = [&] {
        for (int I = 0; I < nCx; I++) {
            std::vector<int>& list = rows[static_cast<std::size_t>(I)];
            list.clear();
            for (int J = 0; J < nCy; J++) {
                if (act2[coarse(I, J)] && !done[coarse(I, J)]) {
                    done[coarse(I, J)] = 1;
                    for (int j = J * q; j <= J * q + q; j++) {
                        list.push_back(j);
                    }
                }
            }
        }
        parallelColumns(nx, [&](Scratch& scratch, int i) {
            const int I = i / q;
            if (I < nCx) {
                column(scratch, i, rows[static_cast<std::size_t>(I)]);
            }
            if (i % q == 0 && I > 0) {
                column(scratch, i, rows[static_cast<std::size_t>(I - 1)]);
            }
        });
    };
    refine();
    // 3b. grow the refined region until it is closed: an inactive cell whose border carries a refined
    // node that differs from the cell's uniform value is crossed by a feature (an open contour otherwise)
    for (int pass = 0; pass < 64; pass++) {
        int grown = 0;
        for (int J = 0; J < nCy; J++) {
            for (int I = 0; I < nCx; I++) {
                if (act2[coarse(I, J)]) {
                    continue;
                }
                const std::uint8_t a = cv(I, J);
                const int i0 = I * q, j0 = J * q;
                bool differs = false;
                for (int t = 0; t <= q && !differs; t++) {
                    const std::size_t n[4] = {node(i0 + t, j0), node(i0 + t, j0 + q), node(i0, j0 + t),
                                              node(i0 + q, j0 + t)};
                    for (const std::size_t k : n) {
                        const std::uint8_t v = val[k];
                        if (v != UNSET && v != a) {
                            differs = true;
                            break;
                        }
                    }
                }
                if (differs) {
                    act2[coarse(I, J)] = 1;
                    grown++;
                }
            }
        }
        if (!grown) {
            break;
        }
        refine();
    }

    // 4. the rest takes the (uniform) value of its coarse cell
    for (int j = 0; j < ny; j++) {
        const int Jc = std::min(nCy, j / q) * q;
        for (int i = 0; i < nx; i++) {
            const std::size_t k = node(i, j);
            if (val[k] == UNSET) {
                val[k] = val[node(std::min(nCx, i / q) * q, Jc)];
            }
        }
    }
    F.act = std::move(act2);
    return F;
}

// ---------------------------------------------------------------- marching squares (sparse)
namespace {
/// Solid must lie to the RIGHT of the walking direction (y pointing down).
Ring orient(Ring r, const Inside& inside) {
    const int n = static_cast<int>(r.size() / 2);
    int vote = 0;
    for (int t = 0; t < 9; t++) {
        const int i = static_cast<int>(std::floor((t + 0.5) / 9 * n)), j = (i + 1) % n;
        const double x0 = r[2 * i], y0 = r[2 * i + 1], dx = r[2 * j] - x0, dy = r[2 * j + 1] - y0;
        const double len = jsm::hypot(dx, dy);
        if (len < 0.3) {
            continue;
        }
        const double mx = x0 + dx / 2, my = y0 + dy / 2, nx = -dy / len, ny = dx / len; // right-hand normal
        const bool R = inside(mx + nx * 0.7, my + ny * 0.7), Lf = inside(mx - nx * 0.7, my - ny * 0.7);
        if (R && !Lf) {
            vote++;
        } else if (Lf && !R) {
            vote--;
        }
    }
    if (vote >= 0) {
        return r;
    }
    Ring o;
    o.reserve(r.size());
    for (int i = n - 1; i >= 0; i--) {
        o.push_back(r[2 * i]);
        o.push_back(r[2 * i + 1]);
    }
    return o;
}
} // namespace

// F: grid; m(k) -> 0/1 mask of node k; inside(x, y): exact test for bisection.
// Only cells inside active coarse cells (plus the border of the grid) can contain edges.
Rings contours(const Grid& F, const NodeMask& m, const Inside& inside, int steps, double eps) {
    const int nx = F.nx, ny = F.ny, q = F.q, nCx = F.nCx, nCy = F.nCy;
    // An edge of the grid is identified by its upper / left node and its direction. The ids are 64-bit:
    // the reference computes them as doubles, and a large world has more than 2^31 of them.
    using EdgeId = std::int64_t;
    const EdgeId NXp = static_cast<EdgeId>(nx) + 2;
    const auto mv = [&](int i, int j) {
        return (i < 0 || j < 0 || i >= nx || j >= ny) ? 0 : m(static_cast<std::size_t>(j) * nx + i);
    };
    const auto hId = [NXp](int i, int j) { return ((j + 1) * NXp + (i + 1)) * 2; }; // edge (i, j)-(i+1, j)
    const auto vId = [NXp](int i, int j) {
        return ((j + 1) * NXp + (i + 1)) * 2 + 1;
    }; // edge (i, j)-(i, j+1)

    // The two maps A and B of the reference (first and second neighbour of a crossing), as one record
    // per crossing in the order of insertion into A: that order is the order of the rings.
    constexpr EdgeId none = -1;
    struct Crossing {
        EdgeId id, a, b;
    };
    std::vector<Crossing> crossings;
    std::unordered_map<EdgeId, std::size_t> indexOf;
    const auto attach = [&](EdgeId from, EdgeId to) {
        const auto [entry, inserted] = indexOf.try_emplace(from, crossings.size());
        if (inserted) {
            crossings.push_back({from, to, none});
        } else {
            crossings[entry->second].b = to;
        }
    };
    const auto link = [&](EdgeId a, EdgeId b) {
        attach(a, b);
        attach(b, a);
    };
    const auto cell = [&](int i, int j) {
        const int tl = mv(i, j), tr = mv(i + 1, j), br = mv(i + 1, j + 1), bl = mv(i, j + 1);
        const int cs = tl | (tr << 1) | (br << 2) | (bl << 3);
        if (cs == 0 || cs == 15) {
            return;
        }
        const EdgeId T = hId(i, j), Bm = hId(i, j + 1), Lf = vId(i, j), Rt = vId(i + 1, j);
        switch (cs) {
        case 1:
        case 14:
            link(Lf, T);
            break;
        case 2:
        case 13:
            link(T, Rt);
            break;
        case 3:
        case 12:
            link(Lf, Rt);
            break;
        case 4:
        case 11:
            link(Rt, Bm);
            break;
        case 6:
        case 9:
            link(T, Bm);
            break;
        case 7:
        case 8:
            link(Lf, Bm);
            break;
        case 5:
        case 10: { // saddle: decide by the cell centre
            const bool mid = inside((F.X(i) + F.X(i + 1)) / 2, (F.Y(j) + F.Y(j + 1)) / 2);
            if ((cs == 5) == mid) {
                link(T, Rt);
                link(Bm, Lf);
            } else {
                link(Lf, T);
                link(Rt, Bm);
            }
            break;
        }
        default:
            break;
        }
    };
    for (int J = 0; J < nCy; J++) {
        for (int I = 0; I < nCx; I++) {
            if (!F.act[static_cast<std::size_t>(J) * nCx + I]) {
                continue;
            }
            for (int j = J * q; j < J * q + q; j++) {
                for (int i = I * q; i < I * q + q; i++) {
                    cell(i, j);
                }
            }
        }
    }
    for (int i = -1; i < nx; i++) {
        cell(i, -1);
        cell(i, ny - 1);
    }
    for (int j = 0; j < ny - 1; j++) {
        cell(-1, j);
        cell(nx - 1, j);
    }

    // crossing on an edge: bisection between the node inside and the node outside
    const auto pos = [&](EdgeId id, double& px, double& py) {
        const bool v = (id & 1) != 0;
        const EdgeId k = id >> 1;
        const int j = static_cast<int>(k / NXp) - 1, i = static_cast<int>(k % NXp) - 1;
        const int i2 = v ? i : i + 1, j2 = v ? j + 1 : j;
        double ax = F.X(i), ay = F.Y(j), bx = F.X(i2), by = F.Y(j2);
        if (!mv(i, j)) { // a = inside
            std::swap(ax, bx);
            std::swap(ay, by);
        }
        for (int s = 0; s < steps; s++) {
            const double mx = (ax + bx) / 2, my = (ay + by) / 2;
            if (inside(mx, my)) {
                ax = mx;
                ay = my;
            } else {
                bx = mx;
                by = my;
            }
        }
        px = (ax + bx) / 2;
        py = (ay + by) / 2;
    };

    // every crossing's position, each on its own: on several threads when there are many (the bisection
    // asks `inside` steps times per crossing)
    std::vector<double> cx(crossings.size()), cy(crossings.size());
    const auto place = [&](int begin, int end) {
        for (int c = begin; c < end; c++) {
            pos(crossings[static_cast<std::size_t>(c)].id, cx[static_cast<std::size_t>(c)],
                cy[static_cast<std::size_t>(c)]);
        }
    };
    const int count = static_cast<int>(crossings.size());
    if (count >= 2048) {
        parallelRanges(count, 256, place);
    } else {
        place(0, count);
    }

    std::vector<std::uint8_t> seen(crossings.size(), 0);
    Rings rings;
    for (std::size_t first = 0; first < crossings.size(); first++) {
        if (seen[first]) {
            continue;
        }
        const EdgeId id0 = crossings[first].id;
        Ring pts;
        EdgeId prev = none;
        std::size_t cur = first;
        for (int guard = 0; guard < 10000000; guard++) {
            seen[cur] = 1;
            pts.push_back(cx[cur]);
            pts.push_back(cy[cur]);
            const EdgeId a = crossings[cur].a, b = crossings[cur].b;
            const EdgeId nxt = a != prev ? a : b;
            if (nxt == none || nxt == id0) {
                break;
            }
            const std::size_t next = indexOf.find(nxt)->second; // every linked edge is a crossing
            if (seen[next]) {
                break;
            }
            prev = crossings[cur].id;
            cur = next;
        }
        if (pts.size() < 6) {
            continue;
        }
        Ring simp = core::simplifyRing(pts, eps);
        if (simp.size() < 6 || std::abs(core::ringArea(simp)) < 1.5) {
            continue;
        }
        rings.push_back(orient(std::move(simp), inside));
    }
    return rings;
}

Rings gridContours(double x0, double y0, int nx, int ny, double grid, std::span<const std::uint8_t> mask,
                   const Inside& inside, int steps, double eps) {
    Grid F;
    F.nx = nx;
    F.ny = ny;
    F.q = 1;
    F.nCx = nx - 1;
    F.nCy = ny - 1;
    F.x0 = x0;
    F.y0 = y0;
    F.g = grid;
    F.act.assign(
        static_cast<std::size_t>(std::max<std::int64_t>(0, static_cast<std::int64_t>(nx - 1) * (ny - 1))), 1);
    return contours(F, [mask](std::size_t k) { return static_cast<int>(mask[k]); }, inside, steps, eps);
}
} // namespace prkos::terrain::trace
