// What lies loose on a strip (strip.hpp): the sediment that has come to rest against the rock behind it and
// in its hollows, and the stones that broke off the rock above.
#include "facets.hpp"
#include "strip.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace prkos::terrainContact {
namespace {
using terrain::contact::Loose;
using terrain::contact::LooseTriangle;
using terrain::contact::LooseVertex;
using terrain::core::lerp;
using terrain::core::smoothstep;
namespace jsm = terrain::jsm;

/// Ground up to this steep (the y of its normal) carries sediment; anything steeper is a wall to it.
constexpr double levelUp = .78;
/// The sides of a heap rise this much per metre, and fall off to an edge or a guard by this much at most.
constexpr double reposeSlope = .62, edgeSlope = .85;
constexpr double lowestHeapM = .04;        ///< Lower ones stay material.
constexpr int nodeRows = 3;                ///< The surface of a heap has a corner every so many rows,
constexpr double nodeM = nodeRows * stepM; ///< and about as far apart along the edge.
/// Nothing lies nearer to the front edge of a roof or a ledge, metres.
constexpr double frontEdgeM = .07;
/// A rim is drawn this far above the ground, so that it never sinks into it.
constexpr double rimHeightM = .002;
/// The ground itself is asked about this far above it, metres: on it, it would be in what it belongs to.
constexpr double groundM = .004;
constexpr double none = -1e9;

/// The heaps on a strip: how high the sediment stands over each of its cells, upright.
class Heaps {
public:
    Heaps(const Model& model, const Strip& s, Fractures& breaks) : m(model), strip(s), fractures(breaks) {
        const auto& c = strip.columns;
        Bounds box{1e9, -1e9, 1e9, -1e9};
        for (const auto& column : c) {
            box = {std::min(box.left, column.at.x), std::max(box.right, column.at.x),
                   std::min(box.top, column.at.y), std::max(box.bottom, column.at.y)};
        }
        for (const auto& face : m.faces) {
            if (face.slot == 0 && overlap(face.region.bounds(), grown(box, 1))) {
                rock.push_back(&face);
            }
        }
        limit.assign(c.size(), none);
        never.assign(c.size(), nullptr);
        corner.assign(c.size(), {});
        hollow.assign(c.size(), 0);
        if (strip.onRock) {
            for (size_t f = 0; f < m.faces.size(); ++f) {
                if (m.faces[f].prism != strip.owner || m.faces[f].slot != 0) {
                    continue;
                }
                for (size_t i = 0; i < c.size(); ++i) {
                    for (const double under : {.02, .12, .30}) {
                        hollow[i] =
                            std::max(hollow[i], fractures.behind(int(f), {c[i].at.x, c[i].at.y + under}));
                    }
                }
            }
        }
        findRoom();
        findCorners();
    }
    const Rejection* forbidden(int i) const {
        return never[size_t(i)];
    }
    bool carries(int i) const {
        return limit[size_t(i)] > none;
    }
    /// How high the sediment stands over a cell; below 0 where there is none, so that its rim lies between.
    double wanted(int i, int j) const {
        if (i < 0 || j < 0 || i >= strip.chart.columns() || j >= strip.chart.rows()) {
            return -1;
        }
        const double v = strip.chart.v[size_t(j)];
        double h = -1;
        const Point3 p = strip.point(i, v);
        const double cover = m.traces.cover(p);
        if (level(i)) { // against the rock behind it
            const double most = m.traces.heap(p, cover);
            for (const int way : {-1, 1}) {
                for (int k = way < 0 ? i : i + 1; k >= 0 && k < strip.chart.columns(); k += way) {
                    const double along = std::abs(strip.chart.u[size_t(k)] - strip.chart.u[size_t(i)]);
                    if (most - reposeSlope * along <= h) {
                        break;
                    }
                    for (const auto& b : strip.joints[size_t(k)]) {
                        const double deep = std::max({b.from - v, v - b.to, 0.});
                        const double kind = std::min(1., .30 + weightsOf(b.joint).sediment);
                        h = std::max(h, kind * most - reposeSlope * std::sqrt(along * along + deep * deep));
                    }
                }
            }
        }
        double near = -1; // how much the rock still feeds here; below 0: not asked yet
        for (const Corner& at : corner[size_t(i)]) { // in a corner: level with its foot and higher
            if (at.heightM > 0) {
                if (near < 0) {
                    near = 1 - smoothstep(.45 * reachSedimentM, reachSedimentM, fromRock(i, v));
                }
                const double top =
                    near * at.heightM * (.30 + .70 * cover) * (.80 + .40 * m.traces.noise(p, .7, 128));
                const double there = strip.columns[size_t(i)].at.y - at.y + top - reposeSlope * at.awayM;
                const double apart = std::abs(there - h); // (the two run into each other)
                h = std::max(there, h) + (apart < .16 ? (.16 - apart) * (.16 - apart) / .64 : 0);
            }
        }
        if (h > 0) {
            h *= .84 + .32 * m.traces.noise(p, .42, 129);
        }
        return std::min({h, limit[size_t(i)], (v - from(i)) * edgeSlope});
    }
    /// How far a cell is from where the strip runs under the rock, metres; no further than is asked for.
    double fromRock(int i, double v) const {
        double nearest = reachSedimentM;
        for (const int way : {-1, 1}) {
            for (int k = way < 0 ? i : i + 1; k >= 0 && k < strip.chart.columns(); k += way) {
                const double along = std::abs(strip.chart.u[size_t(k)] - strip.chart.u[size_t(i)]);
                if (along >= nearest) {
                    break;
                }
                for (const auto& b : strip.joints[size_t(k)]) {
                    const double deep = std::max({b.from - v, v - b.to, 0.});
                    nearest = std::min(nearest, std::sqrt(along * along + deep * deep));
                }
            }
        }
        return nearest;
    }
    /// The depth at a column in front of which nothing lies: the edge, or the rock of a ledge broken away.
    double from(int i) const {
        return std::max(0., strip.frontM) + hollow[size_t(i)] + frontEdgeM;
    }
    /// A point of the ground at the share t of the way from one column to another, raised.
    Point3 point(int a, int b, double t, double depthM, double heightM) const {
        Point3 p = strip.point(a, depthM);
        if (a != b && t > 0) {
            const auto& u = strip.chart.u;
            const double at = u[size_t(a)] + (u[size_t(b)] - u[size_t(a)]) * t;
            const int step = b > a ? 1 : -1;
            int k = a;
            while (k + step != b && (u[size_t(k + step)] - at) * step < 0) {
                k += step;
            }
            const Point3 q0 = strip.point(k, depthM), q1 = strip.point(k + step, depthM);
            const double part =
                std::clamp((at - u[size_t(k)]) / (u[size_t(k + step)] - u[size_t(k)]), 0., 1.);
            p = {q0.x + (q1.x - q0.x) * part, q0.y + (q1.y - q0.y) * part, depthM};
        }
        return {p.x, p.y - heightM, p.z};
    }
    /// Whether a point is out of the rock, as broken as it is, and out of the buildings.
    bool clear(const Point3& p) const {
        const WorldPoint at{p.x, p.y};
        if (m.built(at, p.z)) {
            return false;
        }
        return std::ranges::none_of(rock, [&](const FlatFace* face) { return within(*face, p); });
    }
    /// A point moved forward until no rock is in front of it: the pieces of a break do not lie even, and the
    /// sediment ends at them.
    Point3 before(const Point3& p) const {
        const auto open = [&](double by) {
            return std::ranges::none_of(
                rock, [&](const FlatFace* face) { return within(*face, {p.x, p.y, p.z - by}); });
        };
        if (open(0)) {
            return p;
        }
        double low = 0, high = .02;
        while (high < 1.3 && !open(high)) {
            low = high;
            high += .02;
        }
        for (int k = 0; k < 4; ++k) {
            const double mid = (low + high) / 2;
            (open(mid) ? high : low) = mid;
        }
        return {p.x, p.y, p.z - high};
    }
    /// Whether a point is clear a little away from the ground it stands on.
    bool clearOver(int column, const Point3& p) const {
        const auto& out = strip.columns[size_t(column)].outward;
        return clear({p.x + out.x * groundM, p.y + out.y * groundM, p.z});
    }
    /// The most of a height that fits under the rock over a column.
    double fitting(int i, double depthM, double heightM) const {
        const auto free = [&](double h) { return clearOver(i, point(i, i, 0, depthM, h)); };
        if (heightM <= rimHeightM || free(heightM)) {
            return heightM;
        }
        double low = 0, high = heightM;
        for (int k = 0; k < 7; ++k) {
            const double mid = (low + high) / 2;
            (free(mid) ? low : high) = mid;
        }
        return low;
    }

    const Model& m;
    const Strip& strip;

private:
    struct Corner {
        double heightM{}, awayM{}, y{}; ///< Its height, how far it is, where its foot lies.
    };
    bool level(int i) const {
        return strip.columns[size_t(i)].outward.y <= -levelUp;
    }
    /// Whether a point lies in the rock behind a face, as broken as it is.
    bool within(const FlatFace& face, const Point3& p) const {
        const WorldPoint at{p.x, p.y};
        return face.fills(at, p.z - 1e-4) &&
               p.z > face.frontM + fractures.behind(int(&face - m.faces.data()), at) + 1e-4;
    }
    void findRoom() {
        const auto& c = strip.columns;
        for (int i = 0; i < int(c.size()); ++i) {
            if (c[size_t(i)].outward.y > -.02) {
                continue; // it looks down: nothing stands on it
            }
            never[size_t(i)] = m.guard.against(c[size_t(i)].at);
            double room = -.05;
            for (double h = 0;
                 h <= highestHeapM && !m.guard.against({c[size_t(i)].at.x, c[size_t(i)].at.y - h});
                 h += .05) {
                room = h;
            }
            limit[size_t(i)] = room;
        }
        if (strip.onRock) { // (what comes after the end of a ledge is not known here)
            limit.front() = std::min(limit.front(), 0.);
            limit.back() = std::min(limit.back(), 0.);
        }
        // Down to nothing at a guard and where the ground drops away, not cut off there.
        const auto fall = [&](int i, int from) {
            const auto &a = c[size_t(from)].at, &b = c[size_t(i)].at;
            const bool drops = level(i) && !level(from) && a.y > b.y + .4 * std::abs(a.x - b.x);
            const double there = drops ? 0 : limit[size_t(from)];
            if (there > none) {
                const double way = std::abs(strip.chart.u[size_t(i)] - strip.chart.u[size_t(from)]);
                limit[size_t(i)] = std::min(limit[size_t(i)], std::max(0., there) + edgeSlope * way);
            }
        };
        for (int i = 1; i < int(c.size()); ++i) {
            fall(i, i - 1);
        }
        for (int i = int(c.size()) - 2; i >= 0; --i) {
            fall(i, i + 1);
        }
    }
    /// Where level ground ends at something that rises: the sediment gathers there.
    void findCorners() {
        const auto& c = strip.columns;
        const int n = int(c.size());
        for (int foot = 0; foot < n; ++foot) {
            for (const int way : {-1, 1}) {
                const int next = foot + way;
                if (!level(foot) || next < 0 || next >= n || level(next) || limit[size_t(next)] == none ||
                    c[size_t(next)].at.y > c[size_t(foot)].at.y) {
                    continue;
                }
                double rises = 0; // how high what stands there is
                for (int k = next; k >= 0 && k < n && c[size_t(k)].outward.y < .10 && rises < .9; k += way) {
                    rises = std::max(rises, c[size_t(foot)].at.y - c[size_t(k)].at.y);
                }
                double wide = 0; // and how wide the ground before it
                for (int k = foot; k >= 0 && k < n && level(k) && wide < 1.4; k -= way) {
                    wide = std::abs(c[size_t(k)].at.x - c[size_t(foot)].at.x);
                }
                const double height = std::min({highestHeapM, rises * .85, wide * .70});
                if (height < .10) {
                    continue;
                }
                for (int k = foot; k >= 0 && k < n; k -= way) {
                    const double away = std::abs(c[size_t(k)].at.x - c[size_t(foot)].at.x);
                    if (away > 1.6 || limit[size_t(k)] == none) {
                        break;
                    }
                    put(k, {height, away, c[size_t(foot)].at.y});
                }
                for (int k = next; k >= 0 && k < n && limit[size_t(k)] > none &&
                                   c[size_t(k)].at.y > c[size_t(foot)].at.y - highestHeapM * 1.4;
                     k += way) {
                    put(k, {height, 0, c[size_t(foot)].at.y});
                }
            }
        }
    }
    void put(int i, const Corner& at) { // the two highest there
        auto& two = corner[size_t(i)];
        const auto value = [](const Corner& k) {
            return k.heightM > 0 ? k.heightM - reposeSlope * k.awayM : none;
        };
        const size_t low = value(two[0]) < value(two[1]) ? 0 : 1;
        if (value(at) > value(two[low])) {
            two[low] = at;
        }
    }

    Fractures& fractures;
    std::vector<const FlatFace*> rock; ///< The faces anything here may come up against.
    std::vector<double> limit;         ///< Per column: how high something may stand there; `none`: nothing.
    std::vector<const Rejection*> never;
    std::vector<double> hollow; ///< Per column: how far the rock under a ledge has broken away.
    std::vector<std::array<Corner, 2>> corner;
};

/// The surface of the heaps: marching squares between every third cell, its rim on the ground.
class HeapSurface {
public:
    HeapSurface(const Heaps& all, const Bounds& coreBox) : heaps(all), strip(all.strip), core(coreBox) {
        // (by the level's own grid, so that every block has the same corners)
        const auto& c = strip.columns;
        const auto in = [](double v) { return std::floor(v / nodeM); };
        for (int i = 0; i < int(c.size()); ++i) {
            if (i == 0 || i + 1 == int(c.size()) || in(c[size_t(i)].at.x) != in(c[size_t(i) - 1].at.x) ||
                in(c[size_t(i)].at.y) != in(c[size_t(i) - 1].at.y)) {
                columns.push_back(i);
            }
        }
        for (int j = 0; j < strip.chart.rows(); ++j) {
            if (j == 0 || j + 1 == strip.chart.rows() || (strip.firstRow + j) % nodeRows == 0) {
                rows.push_back(j);
            }
        }
        want.assign(columns.size() * rows.size(), -1);
        for (size_t b = 0; b < rows.size(); ++b) {
            for (size_t a = 0; a < columns.size(); ++a) {
                const bool free = strip.chart.valid[strip.index(columns[a], rows[b])];
                want[b * columns.size() + a] = free ? heaps.wanted(columns[a], rows[b]) : none;
            }
        }
    }
    void emit(terrain::contact::Block& block, KeptBlock& kept) {
        std::vector<std::uint8_t> in(want.size(), 0);
        for (size_t b = 0; b + 1 < rows.size(); ++b) {
            for (size_t a = 0; a + 1 < columns.size(); ++a) {
                const auto &c0 = strip.columns[size_t(columns[a])].at,
                           &c1 = strip.columns[size_t(columns[a + 1])].at;
                const WorldPoint middle = (c0 + c1) * .5;
                if (!inside(core, middle) || middle.x == core.right || middle.y == core.bottom) {
                    continue;
                }
                if (!stands(a, b)) {
                    continue;
                }
                in[b * columns.size() + a] = square(a, b, block);
            }
        }
        count(in, kept);
    }

    /// How high the surface stands over a cell at least; 0 at its rim and where there is none.
    double over(int i, int j) const {
        const auto square = [](const std::vector<int>& of, int at) {
            return size_t(std::ranges::upper_bound(of, at) - of.begin());
        };
        const size_t a = square(columns, i), b = square(rows, j);
        if (a == 0 || b == 0 || a >= columns.size() || b >= rows.size() || !stands(a - 1, b - 1)) {
            return 0;
        }
        const int i0 = columns[a - 1], i1 = columns[a], j0 = rows[b - 1], j1 = rows[b];
        double least = 1e9;
        for (const auto& n :
             {node(i0, j0, i1, j1), node(i1, j0, i0, j1), node(i1, j1, i0, j0), node(i0, j1, i1, j0)}) {
            least = std::min(least, n ? n->heightM : 0);
        }
        return std::max(0., least);
    }

private:
    /// A corner of a square. One that is covered lies on the joint: the heap beside it runs on to there.
    struct Node {
        int i{}, beside{};
        double across{}, v{}, heightM{}; ///< Below 0: outside the heap.
        int row{};
    };
    double wantAt(int a, int b) const {
        return a < 0 || b < 0 || a >= int(columns.size()) || b >= int(rows.size())
                   ? none
                   : want[size_t(b) * columns.size() + size_t(a)];
    }
    /// Whether anything within a hand or two of a square is high enough to be seen as a heap.
    bool stands(size_t a, size_t b) const {
        for (int db = -3; db <= 4; ++db) {
            for (int da = -3; da <= 4; ++da) {
                if (wantAt(int(a) + da, int(b) + db) >= lowestHeapM) {
                    return true;
                }
            }
        }
        return false;
    }
    bool free(int i, int j) const {
        return strip.chart.valid[strip.index(i, j)] != 0;
    }
    Node at(int i, int j, double v, int beside = -1) const {
        Node n{i, beside < 0 ? i : beside, 0, v, heaps.wanted(i, j), j};
        if (n.heightM > 0) {
            n.heightM = std::max(rimHeightM, heaps.fitting(i, v, n.heightM));
        }
        if (n.beside != i) { // as far towards the covered column as the rock leaves free
            double low = 0, high = 1;
            for (int k = 0; k < 6; ++k) {
                const double mid = (low + high) / 2;
                const double h = std::max(groundM, n.heightM);
                const bool open = heaps.clearOver(i, heaps.point(i, beside, mid, v, groundM)) &&
                                  heaps.clearOver(i, heaps.point(i, beside, mid, v, h));
                (open ? low : high) = mid;
            }
            n.across = low;
        }
        return n;
    }
    /// The corner at (i, j) of the square that also has the column `oi` and the row `oj`.
    std::optional<Node> node(int i, int j, int oi, int oj) const {
        if (free(i, j)) {
            return at(i, j, strip.chart.v[size_t(j)]);
        }
        // The last free cell of a column on the way to its covered one, and where the joint runs behind it.
        const auto ending = [&](int column, int beside) {
            int k = oj;
            const int step = j > oj ? 1 : -1;
            while (k + step != j && free(column, k + step)) {
                k += step;
            }
            const auto& c = strip.covers[strip.index(column, k + step)];
            const double v =
                std::clamp(double(step > 0 ? c.from : c.to), strip.chart.v[size_t(std::min(j, oj))],
                           strip.chart.v[size_t(std::max(j, oj))]);
            return at(column, k, v, beside);
        };
        if (free(i, oj)) {
            return ending(i, -1);
        }
        if (free(oi, j)) {
            return at(oi, j, strip.chart.v[size_t(j)], i);
        }
        if (free(oi, oj)) {
            return ending(oi, i);
        }
        return std::nullopt;
    }
    Point3 pointAt(const Node& n, double heightM) const {
        return heaps.point(n.i, n.beside, n.across, n.v, heightM);
    }
    LooseVertex corner(const Node& n) const {
        // The slope of its top from the cells round it.
        const auto& chart = strip.chart;
        const auto top = [&](int i, int j) -> std::optional<Point3> {
            if (i < 0 || j < 0 || i >= chart.columns() || j >= chart.rows() || !free(i, j)) {
                return std::nullopt;
            }
            const double h = heaps.wanted(i, j);
            return h > -.05 ? std::optional(heaps.point(i, i, 0, chart.v[size_t(j)], h)) : std::nullopt;
        };
        const auto slope = [&](int di, int dj, double Point3::* along) {
            const auto here = top(n.i, n.row), a = top(n.i - di, n.row - dj), b = top(n.i + di, n.row + dj);
            const auto &from = a ? a : here, &to = b ? b : here;
            if (!from || !to || std::abs((*to).*along - (*from).*along) < .02) {
                return 0.;
            }
            return std::clamp((to->y - from->y) / ((*to).*along - (*from).*along), -1.4, 1.4);
        };
        // The grain of what lies there, on the normal only.
        const Point3 p = pointAt(n, n.heightM);
        const auto grain = [&](double dx, double dz) {
            return .010 *
                   (heaps.m.traces.noise({p.x + dx, p.y, p.z + dz}, .11, 117) -
                    heaps.m.traces.noise({p.x - dx, p.y, p.z - dz}, .11, 117)) /
                   .03;
        };
        return vertexOf(heaps.before(p), {slope(nodeRows, 0, &Point3::x) + grain(.015, 0), -1,
                                          -slope(0, nodeRows, &Point3::z) + grain(0, .015)});
    }
    LooseVertex rim(const Node& in, const Node& out) const { // where its height falls to nothing
        const double t =
            std::clamp(in.heightM / std::max(1e-9, in.heightM - std::max(-1., out.heightM)), 0., 1.);
        const double v = in.v + (out.v - in.v) * t;
        Point3 p{};
        if (in.beside == in.i && out.beside == out.i) {
            p = heaps.point(in.i, out.i, in.i == out.i ? 0 : t, v, rimHeightM);
        } else {
            const Point3 a = pointAt(in, rimHeightM), b = pointAt(out, rimHeightM);
            p = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, v};
        }
        const auto& n = corner(in).normal;
        return vertexOf(heaps.before(p), {n[0], n[1], n[2]}, .85);
    }
    bool square(size_t a, size_t b, terrain::contact::Block& block) const {
        const int i0 = columns[a], i1 = columns[a + 1], j0 = rows[b], j1 = rows[b + 1];
        const std::array corners{node(i0, j0, i1, j1), node(i1, j0, i0, j1), node(i1, j1, i0, j0),
                                 node(i0, j1, i1, j0)};
        std::array<bool, 4> in{};
        int count = 0;
        for (size_t k = 0; k < 4; ++k) {
            if (!corners[k]) {
                return false; // all of it covered
            }
            in[k] = corners[k]->heightM > 0;
            count += in[k];
        }
        if (count == 0) {
            return false;
        }
        if (count == 2 && in[0] == in[2]) { // two opposite corners: each ends by itself
            for (size_t k = 0; k < 4; ++k) {
                if (in[k]) {
                    polygon({corner(*corners[k]), rim(*corners[k], *corners[(k + 1) % 4]),
                             rim(*corners[k], *corners[(k + 3) % 4])},
                            block);
                }
            }
            return true;
        }
        std::vector<LooseVertex> ring;
        for (size_t k = 0; k < 4; ++k) {
            const size_t next = (k + 1) % 4;
            if (in[k]) {
                ring.push_back(corner(*corners[k]));
            }
            if (in[k] != in[next]) {
                ring.push_back(in[k] ? rim(*corners[k], *corners[next]) : rim(*corners[next], *corners[k]));
            }
        }
        polygon(ring, block);
        return true;
    }
    void polygon(const std::vector<LooseVertex>& ring, terrain::contact::Block& block) const {
        for (size_t k = 1; k + 1 < ring.size(); ++k) {
            LooseTriangle t{{ring[0], ring[k], ring[k + 1]}, Loose::Sediment, 0};
            const auto face = faceNormal(pointOf(t.corners[0]), pointOf(t.corners[1]), pointOf(t.corners[2]));
            if (std::sqrt(dot3(face, face)) / 2 < smallestTriangleM2) {
                continue;
            }
            Normal outward{};
            for (const auto& v : t.corners) {
                for (size_t a = 0; a < 3; ++a) {
                    outward[a] += v.normal[a];
                }
            }
            if (dot3(face, outward) < 0) {
                std::swap(t.corners[1], t.corners[2]);
            }
            t.shade = float(2 * heaps.m.traces.noise(pointOf(t.corners[0]), .30, 121) - 1);
            block.loose.push_back(t);
        }
    }
    /// How many heaps the squares that were made belong to.
    void count(std::vector<std::uint8_t>& in, KeptBlock& kept) const {
        const size_t w = columns.size();
        for (size_t first = 0; first < in.size(); ++first) {
            if (!in[first]) {
                continue;
            }
            ++kept.heaps;
            std::vector<size_t> next{first};
            in[first] = 0;
            while (!next.empty()) {
                const size_t k = next.back();
                next.pop_back();
                for (const size_t o : {k % w ? k - 1 : k, k % w + 1 < w ? k + 1 : k, k >= w ? k - w : k,
                                       k + w < in.size() ? k + w : k}) {
                    if (in[o]) {
                        in[o] = 0;
                        next.push_back(o);
                    }
                }
            }
        }
    }

    const Heaps& heaps;
    const Strip& strip;
    Bounds core;
    std::vector<int> columns, rows;
    std::vector<double> want;
};

constexpr double stoneCellM = .32;   ///< One stone at most in each.
constexpr double stoneReachM = 1.25; ///< How far from a joint stones lie.

/// A stone that may lie in a cell of the level's grid.
struct Stone {
    int cellX{}, cellZ{};
    int column{};
    double x{}, v{}, radius{};
    double sunkM{};   ///< How high over the ground it lies: the least sediment under its foot.
    int from{}, to{}; ///< The columns of the stretch it lies on.
    double order{};
};

class Stones {
public:
    Stones(const Heaps& all, const HeapSurface& top, const Bounds& coreBox,
           std::span<const std::uint32_t> near)
        : heaps(all), surface(top), strip(all.strip), m(all.m), core(coreBox), pieces(near) {}

    void lay(terrain::contact::Block& block, KeptBlock& kept) {
        const auto& columns = strip.columns;
        std::vector<Stone> found;
        for (int i = 0; i < int(columns.size()); ++i) { // along every stretch that carries anything
            if (!carries(i)) {
                continue;
            }
            int end = i;
            while (end + 1 < int(columns.size()) && carries(end + 1)) {
                ++end;
            }
            search(i, end, found, kept);
            i = end;
        }
        for (const auto& s : found) {
            if (!inside(core, columns[size_t(s.column)].at)) {
                continue;
            }
            const bool behind = std::ranges::any_of(found, [&](const Stone& o) {
                const bool first = o.order != s.order
                                       ? o.order < s.order
                                       : std::pair{o.cellX, o.cellZ} < std::pair{s.cellX, s.cellZ};
                return first && std::hypot(o.x - s.x, o.v - s.v) < (o.radius + s.radius) * .9;
            });
            if (behind) {
                ++kept.rejected[size_t(Rejection::Overlap)];
                continue;
            }
            emit(s, block);
            ++kept.stones;
        }
    }

private:
    bool carries(int i) const {
        return strip.columns[size_t(i)].outward.y <= -levelUp;
    }
    double U(const Stone& s, std::uint32_t channel) const {
        return m.traces.cell(s.cellX, s.cellZ, channel);
    }
    /// The column nearest to x between two; -1 beyond them.
    int columnAt(double x, int from, int to) const {
        const auto& c = strip.columns;
        if (x < c[size_t(from)].at.x - stepM / 2 || x > c[size_t(to)].at.x + stepM / 2) {
            return -1;
        }
        const auto first = c.begin() + from, last = c.begin() + to + 1;
        const auto next = std::partition_point(first, last, [&](const auto& k) { return k.at.x < x; });
        int i = int(next - c.begin());
        if (i > to || (i > from && x - c[size_t(i) - 1].at.x < c[size_t(i)].at.x - x)) {
            --i;
        }
        return i;
    }
    /// The corners of its outline round its middle: x and the depth.
    std::vector<WorldPoint> outline(const Stone& s) const {
        const int corners = 4 + int(U(s, 119) * 3);
        const double deep = .70 + .30 * U(s, 120); // (its breadth is 1)
        std::vector<WorldPoint> out;
        for (int k = 0; k < corners; ++k) {
            const double turn = (k + .8 * (U(s, 170 + std::uint32_t(k)) - .5)) / corners * 2 * jsm::PI;
            const double r = s.radius * (.76 + .24 * U(s, 180 + std::uint32_t(k)));
            out.push_back({r * jsm::cos(turn), r * deep * jsm::sin(turn)});
        }
        return out;
    }
    /// A point of it, p from its middle and raised: it lies as the ground does.
    Point3 pointOn(const Stone& s, WorldPoint p, double heightM) const {
        const auto& c = strip.columns;
        const int i = std::max(s.from, columnAt(s.x + p.x, s.from, s.to));
        const auto& at = c[size_t(i)];
        // (between the middles of two columns the ground runs on at the slope of the nearer)
        const double y = at.at.y - (s.x + p.x - at.at.x) * at.outward.x / at.outward.y;
        return {s.x + p.x, y - s.sunkM - heightM, s.v + p.y};
    }
    double tallOf(const Stone& s) const {
        return 2 * s.radius * (.48 + .34 * U(s, 118));
    }
    void search(int from, int to, std::vector<Stone>& found, KeptBlock& kept) const {
        const auto& c = strip.columns;
        const int x0 = int(std::floor(c[size_t(from)].at.x / stoneCellM)),
                  x1 = int(std::floor(c[size_t(to)].at.x / stoneCellM));
        const int z0 = int(std::floor(strip.chart.v.front() / stoneCellM)),
                  z1 = int(std::floor(strip.chart.v.back() / stoneCellM));
        for (int cz = z0; cz <= z1; ++cz) {
            for (int cx = x0; cx <= x1; ++cx) {
                Stone s;
                s.cellX = cx;
                s.cellZ = cz;
                s.x = (cx + .15 + .70 * U(s, 112)) * stoneCellM;
                s.v = (cz + .15 + .70 * U(s, 113)) * stoneCellM;
                s.from = from;
                s.to = to;
                s.column = columnAt(s.x, from, to);
                const int row = int(std::floor(s.v / stepM)) - strip.firstRow;
                if (s.column < 0 || row < 0 || row >= strip.chart.rows()) {
                    continue;
                }
                const WorldPoint at = c[size_t(s.column)].at;
                double torn = 0; // how hard the rock near here broke: that is what lies about
                for (const auto k : pieces) {
                    const auto& p = m.pieces[k];
                    const WorldPoint q = (p.a + p.b) * .5;
                    const double away = std::hypot(q.x - at.x, q.y - at.y, p.depthM - s.v);
                    torn = std::max(torn, p.force * (1 - smoothstep(.35, stoneReachM, away)));
                }
                if (U(s, 114) >= .55 * torn) {
                    continue;
                }
                const double size = U(s, 115);
                s.radius = (.12 + .28 * size * (.4 + .6 * size)) / 2;
                s.order = U(s, 116);
                if (const auto why = refusal(s)) {
                    kept.rejected[size_t(*why)] += inside(core, at);
                    continue;
                }
                found.push_back(s);
            }
        }
    }
    std::optional<Rejection> refusal(Stone& s) const {
        const WorldPoint middle = strip.columns[size_t(s.column)].at;
        const double tall = tallOf(s);
        auto foot = outline(s);
        foot.push_back({0, 0});
        s.sunkM = 1e9;
        double most = 0;
        for (const auto& p : foot) {
            const int i = columnAt(s.x + p.x, s.from, s.to);
            const int row = int(std::floor((s.v + p.y) / stepM)) - strip.firstRow;
            if (i < 0 || row < 0 || row >= strip.chart.rows() || s.v + p.y < heaps.from(i) ||
                !strip.chart.valid[strip.index(i, row)]) {
                return Rejection::Unsupported;
            }
            if (const auto* why = heaps.forbidden(i)) {
                return *why;
            }
            const double h = surface.over(i, row);
            s.sunkM = std::min(s.sunkM, h);
            most = std::max(most, h);
        }
        if (most - s.sunkM > tall * .75) {
            return Rejection::Unsupported; // most of it would be buried
        }
        for (const auto& p : foot) {
            for (const double h : {.03, .35, .7, 1.}) {
                if (!heaps.clear(pointOn(s, p, tall * h))) {
                    return Rejection::Unsupported;
                }
            }
        }
        if (const auto* why = m.guard.against({middle.x, middle.y - s.sunkM - tall / 2}, s.radius)) {
            return *why;
        }
        return std::nullopt;
    }
    void emit(const Stone& s, terrain::contact::Block& block) const {
        // A lump with a flat, tilted top: its foot, its widest, its shoulder and the top.
        const double tall = tallOf(s);
        const auto corners = outline(s);
        const size_t n = corners.size();
        const WorldPoint lean{.5 * (U(s, 122) - .5), .5 * (U(s, 123) - .5)};
        const auto ring = [&](double size, double share, double tilt, std::uint32_t channel) {
            std::vector<Point3> out;
            for (size_t k = 0; k < n; ++k) {
                const WorldPoint p = corners[k] * (size * (.78 + .22 * U(s, channel + std::uint32_t(k))));
                const double h = std::clamp(share * tall + tilt * (lean.x * p.x + lean.y * p.y), 0., tall);
                out.push_back(pointOn(s, p, std::max(h, rimHeightM)));
            }
            return out;
        };
        const auto low = ring(.88, 0, 0, 190), wide = ring(1, .34, .8, 200), high = ring(.80, .84, 1.6, 210);
        const Point3 top = pointOn(s, {0, 0}, tall * .93), heart = pointOn(s, {0, 0}, tall * .4);
        const float shade = float(2 * U(s, 124) - 1);
        const auto face = [&](const Point3& a, const Point3& b, const Point3& d, double openA, double openB,
                              double openD) {
            auto normal = faceNormal(a, b, d);
            if (std::sqrt(dot3(normal, normal)) / 2 < smallestTriangleM2) {
                return;
            }
            const Normal out{(a.x + b.x + d.x) / 3 - heart.x, (a.y + b.y + d.y) / 3 - heart.y,
                             -((a.z + b.z + d.z) / 3 - heart.z)};
            const bool turned = dot3(normal, out) < 0;
            if (turned) {
                normal = {-normal[0], -normal[1], -normal[2]};
            }
            block.loose.push_back(
                {{vertexOf(a, normal, openA), vertexOf(turned ? d : b, normal, turned ? openD : openB),
                  vertexOf(turned ? b : d, normal, turned ? openB : openD)},
                 Loose::Debris,
                 shade});
        };
        const auto band = [&](const std::vector<Point3>& under, const std::vector<Point3>& over,
                              double openUnder, double openOver) {
            for (size_t k = 0; k < n; ++k) {
                const size_t next = (k + 1) % n;
                face(under[k], under[next], over[next], openUnder, openUnder, openOver);
                face(under[k], over[next], over[k], openUnder, openOver, openOver);
            }
        };
        band(low, wide, .55, .9);
        band(wide, high, .9, 1);
        for (size_t k = 0; k < n; ++k) {
            face(high[k], high[(k + 1) % n], top, 1, 1, 1);
        }
    }

    const Heaps& heaps;
    const HeapSurface& surface;
    const Strip& strip;
    const Model& m;
    Bounds core;
    std::span<const std::uint32_t> pieces;
};
} // namespace

void addLoose(const Model& m, const Bounds& core, const Strip& strip, std::span<const std::uint32_t> pieces,
              Fractures& fractures, terrain::contact::Block& block, KeptBlock& kept) {
    // A walkable plate keeps its edge and a platform its top; on both the sediment stays a tint.
    const bool platform =
        std::ranges::all_of(strip.sources, [](const Source& s) { return s.joint == Joint::Platform; });
    const bool holds =
        std::ranges::any_of(strip.columns, [](const Strip::Column& c) { return c.outward.y <= -levelUp; });
    if (strip.walk || platform || !holds) {
        return;
    }
    const Heaps heaps(m, strip, fractures);
    HeapSurface surface(heaps, core);
    surface.emit(block, kept);
    Stones(heaps, surface, core, pieces).lay(block, kept);
}
} // namespace prkos::terrainContact
