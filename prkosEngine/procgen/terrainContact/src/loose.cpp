// What lies loose on a strip (strip.hpp): the heaps the sediment makes where there is enough of it, and the
// stones that broke off the rock above.
#include "strip.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace prkos::terrainContact {
namespace {
using terrain::contact::Loose;
using terrain::contact::LooseTriangle;
using terrain::contact::LooseVertex;
namespace jsm = terrain::jsm;

constexpr double smallestHeapM2 = .012, lowestHeapM = .015;
/// Smaller triangles are left out, square metres: their corners are closer than a level's floats tell apart.
constexpr double smallestTriangleM2 = 1e-6;
/// The ground itself is asked about this far above it, metres: on it, it would be in what it belongs to.
constexpr double groundM = .004;
constexpr double stoneCellM = .16; ///< One stone at most in each.

LooseVertex vertexOf(const Point3& p, const std::array<double, 3>& n) {
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return {float(p.x), float(p.y), float(p.z), {float(n[0] / l), float(n[1] / l), float(n[2] / l)}};
}
/// The normal of a triangle (x right, y down, z towards the viewer), not of unit length.
std::array<double, 3> faceNormal(const Point3& a, const Point3& b, const Point3& c) {
    const double ux = b.x - a.x, uy = b.y - a.y, uz = -(b.z - a.z), vx = c.x - a.x, vy = c.y - a.y,
                 vz = -(c.z - a.z);
    return {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
}
double dot3(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Point3 pointOf(const LooseVertex& v) {
    return {v.x, v.y, v.depthM};
}

/// The part of a strip heaps may stand on, and how high.
struct Ground {
    const Model& m;
    const Strip& strip;
    std::vector<float> room;             ///< Per column: how high something may stand there, metres.
    std::vector<const Rejection*> never; ///< Per column: what forbids it.
    std::vector<const FlatFace*> rock;   ///< The faces anything here may come up against.

    Ground(const Model& model, const Strip& s)
        : m(model), strip(s), room(s.columns.size(), 0.f), never(s.columns.size(), nullptr) {
        Bounds box{1e9, -1e9, 1e9, -1e9};
        for (const auto& c : s.columns) {
            box = {std::min(box.left, c.at.x), std::max(box.right, c.at.x), std::min(box.top, c.at.y),
                   std::max(box.bottom, c.at.y)};
        }
        for (const auto& face : m.faces) {
            if (face.slot == 0 && overlap(face.region.bounds(), grown(box, .2))) {
                rock.push_back(&face);
            }
        }
        for (size_t i = 0; i < s.columns.size(); ++i) {
            const auto& c = s.columns[i];
            if (upOf(c.outward.y) <= 0) {
                continue;
            }
            never[i] = m.guard.against(c.at);
            if (never[i]) {
                continue;
            }
            for (const double h : {highestHeapM, .06, .03}) {
                const WorldPoint top = c.at + c.outward * h;
                if (!m.guard.against(top) && !m.built(top, 0)) {
                    room[i] = float(h);
                    break;
                }
            }
        }
    }
    /// A point `heightM` above the surface, the share `across` of the way from a column to the one beside it.
    Point3 point(int i, int beside, double across, double depthM, double heightM) const {
        const Point3 a = strip.point(i, depthM, heightM), b = strip.point(beside, depthM, heightM);
        return {a.x + (b.x - a.x) * across, a.y + (b.y - a.y) * across, a.z + (b.z - a.z) * across};
    }
    bool clear(int i, int beside, double across, double depthM, double heightM) const {
        const Point3 there = point(i, beside, across, depthM, heightM);
        return clear(i, {there.x, there.y}, depthM, heightM);
    }
    /// Whether a point that lies `heightM` above the surface at a column is out of the rock and the walls.
    bool clear(int i, WorldPoint p, double depthM, double heightM) const {
        if (heightM > .002 && m.built(p, depthM)) {
            return false;
        }
        return std::ranges::none_of(rock, [&](const FlatFace* face) {
            if (depthM <= face->frontM + 1e-4 || depthM >= face->backM || !face->region.contains(p)) {
                return false;
            }
            if (!strip.breaks.empty()) {
                for (const auto& b : strip.breaks[size_t(i)]) {
                    if (&m.faces[size_t(b.face)] == face) {
                        return depthM > face->frontM + b.breakM * (1 - heightM / b.retreatM);
                    }
                }
            }
            return true;
        });
    }
    /// The most of a height that fits under the rock there.
    double fitting(int i, double depthM, double heightM) const {
        if (clear(i, i, 0, depthM, heightM)) {
            return heightM;
        }
        double low = 0, high = heightM;
        for (int k = 0; k < 6; ++k) {
            const double mid = (low + high) / 2;
            (clear(i, i, 0, depthM, mid) ? low : high) = mid;
        }
        return low;
    }
    /// How much of the way to a covered column beside it both the ground and a height keep clear: as far as
    /// the joint.
    double reaching(int i, int beside, double depthM, double heightM) const {
        double low = 0, high = 1;
        for (int k = 0; k < 6; ++k) {
            const double mid = (low + high) / 2;
            const bool free = clear(i, beside, mid, depthM, groundM) &&
                              (heightM <= groundM || clear(i, beside, mid, depthM, heightM));
            (free ? low : high) = mid;
        }
        return low;
    }
    bool holds(int i, int j) const {
        return i >= 0 && j >= 0 && i < strip.chart.columns() && j < strip.chart.rows() &&
               strip.chart.valid[strip.index(i, j)] && room[size_t(i)] > 0;
    }
};

/// The height of the heaps over every cell of a strip, 0 where there is none.
std::vector<float> heapHeights(const Ground& g, const Bounds& core, KeptBlock& kept) {
    const auto& strip = g.strip;
    const auto& chart = strip.chart;
    const int n = chart.columns(), rows = chart.rows();
    std::vector<float> height(chart.valid.size(), 0.f);
    std::vector<std::uint8_t> member(chart.valid.size(), 0);
    std::array<bool, rejections> refused{};
    bool some = false;
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < n; ++i) {
            const size_t cell = strip.index(i, j);
            if (strip.sediment[cell] < heapFrom) {
                continue;
            }
            if (!g.holds(i, j)) {
                if (const auto* why = g.never[size_t(i)]; why && inside(core, strip.columns[size_t(i)].at)) {
                    refused[size_t(*why)] = true;
                }
                continue;
            }
            member[cell] = 1;
            some = true;
        }
    }
    for (size_t k = 0; k < rejections; ++k) {
        kept.rejected[k] += refused[k];
    }
    if (!some) {
        return height;
    }
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < n; ++i) {
            const size_t cell = strip.index(i, j);
            if (!member[cell]) {
                continue;
            }
            // To the rim, which is where the sediment thins out; not the joint it leans against.
            double rim = 1;
            for (int dj = -3; dj <= 3; ++dj) {
                for (int di = -3; di <= 3; ++di) {
                    const int a = i + di, b = j + dj;
                    if (b < 0 || b >= rows || a < 0 || a >= n) {
                        continue;
                    }
                    const size_t other = strip.index(a, b);
                    if (!member[other] && !strip.covers[other].joint) {
                        rim = std::min(rim, std::hypot(chart.u[size_t(a)] - chart.u[size_t(i)],
                                                       chart.v[size_t(b)] - chart.v[size_t(j)]) -
                                                stepM / 2);
                    }
                }
            }
            const double h = std::min(heapHeight(strip.sediment[cell], strip.pocket[cell], rim),
                                      double(g.room[size_t(i)]));
            height[cell] = float(g.fitting(i, chart.v[size_t(j)], h));
        }
    }
    // Pieces too small or too low stay material. (Asked of what lies within 20 cm, so that a block need not
    // know how far a heap runs.)
    const auto tops = height;
    std::vector<std::uint8_t> known(member.size(), 0);
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < n; ++i) {
            if (!member[strip.index(i, j)] || known[strip.index(i, j)]) {
                continue;
            }
            std::vector<std::pair<int, int>> heap{{i, j}};
            known[strip.index(i, j)] = 1;
            double area = 0;
            bool here = false;
            for (size_t k = 0; k < heap.size(); ++k) {
                const auto [a, b] = heap[k];
                const double wide = a + 1 < n ? chart.u[size_t(a) + 1] - chart.u[size_t(a)]
                                              : chart.u[size_t(a)] - chart.u[size_t(a) - 1];
                area += wide * stepM;
                here = here || inside(core, strip.columns[size_t(a)].at);
                for (const auto& [di, dj] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                    const int c = a + di, d = b + dj;
                    if (c >= 0 && d >= 0 && c < n && d < rows && member[strip.index(c, d)] &&
                        !known[strip.index(c, d)]) {
                        known[strip.index(c, d)] = 1;
                        heap.emplace_back(c, d);
                    }
                }
            }
            bool stands = false;
            for (const auto& [a, b] : heap) {
                float top = 0;
                for (int dj = -8; dj <= 8; ++dj) {
                    for (int di = -8; di <= 8; ++di) {
                        if (a + di >= 0 && a + di < n && b + dj >= 0 && b + dj < rows) {
                            top = std::max(top, tops[strip.index(a + di, b + dj)]);
                        }
                    }
                }
                if (area < smallestHeapM2 || top < float(lowestHeapM)) {
                    height[strip.index(a, b)] = 0;
                } else {
                    stands = true;
                }
            }
            if (here) {
                stands ? ++kept.heaps : ++kept.rejected[size_t(Rejection::LowHeap)];
            }
        }
    }
    return height;
}

/// The surface of the heaps: marching squares between the cells, its rim on the ground.
void emitHeaps(const Ground& g, const Bounds& core, const std::vector<float>& height,
               terrain::contact::Block& block) {
    const auto& strip = g.strip;
    const auto& chart = strip.chart;
    const int n = chart.columns(), rows = chart.rows();
    /// A corner of a square between four cells. A cell that is covered lies on the joint: the heap beside it
    /// runs on to there and ends.
    struct Node {
        int i, j;      ///< The cell whose heap it has.
        int beside;    ///< The covered column the joint runs before; i itself: the corner lies in its own.
        double across; ///< The share of the way there.
        double v, sediment, heightM;
    };
    const auto point = [&](const Node& at, double heightM) {
        return g.point(at.i, at.beside, at.across, at.v, heightM);
    };
    // The corner at (i, j) of the square that also has the column `oi` and the row `oj`.
    const auto node = [&](int i, int j, int oi, int oj) -> std::optional<Node> {
        const auto free = [&](int a, int b) { return chart.valid[strip.index(a, b)] != 0; };
        const auto edge = [&](int a) { // where the joint of a covered cell crosses the square
            const auto& c = strip.covers[strip.index(a, j)];
            return std::clamp(double(j > oj ? c.from : c.to), chart.v[size_t(std::min(j, oj))],
                              chart.v[size_t(std::max(j, oj))]);
        };
        const auto from = [&](int a, int b, int beside, double v) {
            const size_t cell = strip.index(a, b);
            const double h = height[cell] > 0 ? g.fitting(a, v, height[cell]) : 0;
            return Node{a,      b,
                        beside, a == beside ? 0 : g.reaching(a, beside, v, h),
                        v,      height[cell] > 0 ? strip.sediment[cell] : 0.,
                        h};
        };
        if (free(i, j)) {
            const size_t cell = strip.index(i, j);
            return Node{
                i, j, i, 0, chart.v[size_t(j)], height[cell] > 0 ? strip.sediment[cell] : 0., height[cell]};
        }
        if (free(i, oj)) {
            return from(i, oj, i, edge(i));
        }
        if (free(oi, j)) {
            return from(oi, j, i, chart.v[size_t(j)]);
        }
        if (free(oi, oj)) {
            return from(oi, oj, i, edge(oi));
        }
        return std::nullopt;
    };
    const auto normalAt = [&](const Node& at) {
        const auto& c = strip.columns[size_t(at.i)];
        // Level towards a joint, down to the ground towards a rim.
        const auto there = [&](int i, int j) {
            if (i < 0 || j < 0 || i >= n || j >= rows) {
                return 0.f;
            }
            return strip.covers[strip.index(i, j)].joint && !chart.valid[strip.index(i, j)]
                       ? height[strip.index(at.i, at.j)]
                       : height[strip.index(i, j)];
        };
        const double wide =
            at.i > 0 && at.i + 1 < n ? chart.u[size_t(at.i) + 1] - chart.u[size_t(at.i) - 1] : 2 * stepM;
        const double up = double(there(at.i + 1, at.j) - there(at.i - 1, at.j)) / wide,
                     back = double(there(at.i, at.j + 1) - there(at.i, at.j - 1)) / (2 * stepM);
        // The grain of what lies there, on the normal only.
        const Point3 p = point(at, 0);
        const double grain = .022 *
                             (g.m.traces.noise({p.x + .0125, p.y, p.z}, .13, 117) -
                              g.m.traces.noise({p.x - .0125, p.y, p.z}, .13, 117)) /
                             .025;
        const double lift = up + grain;
        return std::array<double, 3>{c.outward.x + c.outward.y * lift, c.outward.y - c.outward.x * lift,
                                     back};
    };
    const auto corner = [&](const Node& at) { return vertexOf(point(at, at.heightM), normalAt(at)); };
    const auto between = [&](const Node& in, const Node& out) { // where the sediment falls to heapFrom
        const double t =
            std::clamp((in.sediment - heapFrom) / std::max(1e-9, in.sediment - out.sediment), 0., 1.);
        const Point3 a = point(in, 0), b = point(out, 0);
        const auto& c = strip.columns[size_t(in.i)];
        return vertexOf({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t},
                        {c.outward.x, c.outward.y, 0});
    };
    const auto emit = [&](const std::vector<LooseVertex>& polygon) {
        for (size_t k = 1; k + 1 < polygon.size(); ++k) {
            LooseTriangle t{{polygon[0], polygon[k], polygon[k + 1]}, Loose::Sediment, 0};
            const auto face = faceNormal(pointOf(t.corners[0]), pointOf(t.corners[1]), pointOf(t.corners[2]));
            if (std::sqrt(dot3(face, face)) / 2 < smallestTriangleM2) {
                continue;
            }
            std::array<double, 3> outward{};
            for (const auto& v : t.corners) {
                for (size_t a = 0; a < 3; ++a) {
                    outward[a] += v.normal[a];
                }
            }
            if (dot3(face, outward) < 0) {
                std::swap(t.corners[1], t.corners[2]);
            }
            const Point3 p = pointOf(t.corners[0]);
            t.shade = float(2 * g.m.traces.noise(p, .30, 121) - 1);
            block.loose.push_back(t);
        }
    };
    for (int j = 0; j + 1 < rows; ++j) {
        for (int i = 0; i + 1 < n; ++i) {
            const auto &c0 = strip.columns[size_t(i)].at, &c1 = strip.columns[size_t(i) + 1].at;
            if (!inside(core, (c0 + c1) * .5) || ((c0 + c1) * .5).x == core.right ||
                ((c0 + c1) * .5).y == core.bottom) {
                continue;
            }
            const std::array corners{node(i, j, i + 1, j + 1), node(i + 1, j, i, j + 1),
                                     node(i + 1, j + 1, i, j), node(i, j + 1, i + 1, j)};
            if (!corners[0] || !corners[1] || !corners[2] || !corners[3]) {
                continue; // all of it covered
            }
            const std::array<Node, 4> q{*corners[0], *corners[1], *corners[2], *corners[3]};
            std::array<bool, 4> in{};
            int count = 0;
            for (size_t k = 0; k < 4; ++k) {
                in[k] = q[k].sediment >= heapFrom;
                count += in[k];
            }
            if (count == 0) {
                continue;
            }
            const bool split = count == 2 && in[0] == in[2] &&
                               (q[0].sediment + q[1].sediment + q[2].sediment + q[3].sediment) / 4 < heapFrom;
            if (split) { // two opposite corners with nothing between them
                for (size_t k = 0; k < 4; ++k) {
                    if (in[k]) {
                        emit({corner(q[k]), between(q[k], q[(k + 1) % 4]), between(q[k], q[(k + 3) % 4])});
                    }
                }
                continue;
            }
            std::vector<LooseVertex> polygon;
            for (size_t k = 0; k < 4; ++k) {
                const size_t next = (k + 1) % 4;
                if (in[k]) {
                    polygon.push_back(corner(q[k]));
                }
                if (in[k] != in[next]) {
                    polygon.push_back(in[k] ? between(q[k], q[next]) : between(q[next], q[k]));
                }
            }
            emit(polygon);
        }
    }
}

/// A stone that may lie in a cell of the level's grid.
struct Stone {
    int cellX{}, cellZ{};
    int column{};
    double x{}, v{}, radius{};
    double order{};
};

class Stones {
public:
    Stones(const Ground& ground, const Bounds& coreBox, std::span<const std::uint32_t> near,
           const std::vector<float>& heaps)
        : g(ground), core(coreBox), pieces(near), height(heaps) {}

    void lay(terrain::contact::Block& block, KeptBlock& kept) {
        const auto& columns = g.strip.columns;
        std::vector<Stone> found;
        for (int i = 0; i < int(columns.size()); ++i) { // along every stretch that carries anything
            if (upOf(columns[size_t(i)].outward.y) <= 0) {
                continue;
            }
            int end = i;
            while (end + 1 < int(columns.size()) && upOf(columns[size_t(end) + 1].outward.y) > 0) {
                ++end;
            }
            search(i, end, found, kept);
            i = end;
        }
        for (const auto& s : found) {
            if (!inside(core, g.strip.columns[size_t(s.column)].at)) {
                continue;
            }
            const bool behind = std::ranges::any_of(found, [&](const Stone& o) {
                const bool first = o.order != s.order
                                       ? o.order < s.order
                                       : std::pair{o.cellX, o.cellZ} < std::pair{s.cellX, s.cellZ};
                return first && std::hypot(o.x - s.x, o.v - s.v) < o.radius + s.radius;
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
    /// The plane a stone lies on.
    struct Frame {
        WorldPoint origin, along, up;
        double v;
        Frame(const Strip& strip, const Stone& s) : up(strip.columns[size_t(s.column)].outward), v(s.v) {
            along = {-up.y, up.x};
            const Point3 at = strip.point(s.column, s.v);
            const double off = s.x - strip.columns[size_t(s.column)].at.x;
            origin = WorldPoint{at.x, at.y} + along * (std::abs(along.x) > .3 ? off / along.x : 0.);
        }
        /// A point of its foot (x along the edge, y the depth) raised by a height.
        Point3 point(WorldPoint p, double heightM) const {
            return {origin.x + along.x * p.x + up.x * heightM, origin.y + along.y * p.x + up.y * heightM,
                    v + p.y};
        }
    };
    double U(const Stone& s, std::uint32_t channel) const {
        return g.m.traces.cell(s.cellX, s.cellZ, channel);
    }
    /// The column nearest to x between two; -1 beyond them.
    int columnAt(double x, int from, int to) const {
        const auto& c = g.strip.columns;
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
    /// The corners of its foot, round its middle: x along the edge and the depth.
    std::vector<WorldPoint> foot(const Stone& s) const {
        const int corners = 5 + int(U(s, 119) * 4);
        std::vector<WorldPoint> out;
        for (int k = 0; k < corners; ++k) {
            const double turn = (k + .7 * (U(s, 130 + std::uint32_t(k)) - .5)) / corners * 2 * jsm::PI;
            const double r = s.radius * (.72 + .28 * U(s, 140 + std::uint32_t(k)));
            out.push_back({r * jsm::cos(turn), r * jsm::sin(turn)});
        }
        return out;
    }
    void search(int from, int to, std::vector<Stone>& found, KeptBlock& kept) const {
        const auto& strip = g.strip;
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
                s.column = columnAt(s.x, from, to);
                const int row = int(std::floor(s.v / stepM)) - strip.firstRow;
                if (s.column < 0 || row < 0 || row >= strip.chart.rows()) {
                    continue;
                }
                const double sediment = strip.sediment[strip.index(s.column, row)], chance = U(s, 114);
                if (chance >= .26 * sediment) {
                    continue;
                }
                const WorldPoint at = c[size_t(s.column)].at;
                double dug = 0; // the strongest trace of digging it may have come from
                for (const auto k : pieces) {
                    const auto& p = g.m.pieces[k];
                    const WorldPoint q = (p.a + p.b) * .5;
                    if (p.amounts.excavation > dug &&
                        std::hypot(q.x - at.x, q.y - at.y, p.depthM - s.v) <= reachM) {
                        dug = p.amounts.excavation;
                    }
                }
                if (chance >= .26 * sediment * (.35 + .65 * dug)) {
                    continue;
                }
                const double size = U(s, 115);
                s.radius = (.04 + .14 * size * size) / 2;
                s.order = U(s, 116);
                if (const auto why = refusal(s, from, to)) {
                    kept.rejected[size_t(*why)] += inside(core, at);
                    continue;
                }
                found.push_back(s);
            }
        }
    }
    std::optional<Rejection> refusal(const Stone& s, int from, int to) const {
        const auto& strip = g.strip;
        const auto& middle = strip.columns[size_t(s.column)];
        const Frame frame(strip, s);
        auto corners = foot(s);
        corners.push_back({0, 0});
        for (const auto& p : corners) {
            const int i = columnAt(s.x + p.x * -middle.outward.y, from, to);
            const int row = int(std::floor((s.v + p.y) / stepM)) - strip.firstRow;
            if (i < 0 || row < 0 || row >= strip.chart.rows() || !strip.chart.valid[strip.index(i, row)] ||
                std::abs(dot(strip.columns[size_t(i)].at - middle.at, middle.outward)) > .005) {
                return Rejection::Unsupported;
            }
            if (g.never[size_t(i)]) {
                return *g.never[size_t(i)];
            }
            for (const double h : {groundM, highestHeapM + s.radius}) {
                const Point3 q = frame.point(p, h);
                if (!g.holds(i, row) || !g.clear(i, {q.x, q.y}, q.z, h)) {
                    return Rejection::Unsupported;
                }
            }
        }
        if (const auto* why = g.m.guard.against(middle.at, s.radius)) {
            return *why;
        }
        return std::nullopt;
    }
    void emit(const Stone& s, terrain::contact::Block& block) const {
        const auto& strip = g.strip;
        const Frame frame(strip, s);
        const int row = int(std::floor(s.v / stepM)) - strip.firstRow;
        // It sits in the heap it came down with, if there is one.
        const double sunk = height[strip.index(s.column, row)] * .7;
        const double tall = 2 * s.radius * (.25 + .30 * U(s, 118));
        const auto corners = foot(s);
        std::vector<Point3> low, high;
        const WorldPoint shift{(U(s, 122) - .5) * s.radius * .4, (U(s, 123) - .5) * s.radius * .4};
        for (size_t k = 0; k < corners.size(); ++k) {
            low.push_back(frame.point(corners[k], sunk));
            const double in = .50 + .30 * U(s, 150 + std::uint32_t(k));
            high.push_back(frame.point(corners[k] * in + shift,
                                       sunk + tall * (.70 + .30 * U(s, 160 + std::uint32_t(k)))));
        }
        const Point3 top = frame.point(shift, sunk + tall), heart = frame.point({0, 0}, sunk + tall * .3);
        const float shade = float(U(s, 124));
        const auto face = [&](const Point3& a, const Point3& b, const Point3& d) {
            auto normal = faceNormal(a, b, d);
            if (std::sqrt(dot3(normal, normal)) / 2 < smallestTriangleM2) {
                return;
            }
            const std::array<double, 3> out{(a.x + b.x + d.x) / 3 - heart.x, (a.y + b.y + d.y) / 3 - heart.y,
                                            -((a.z + b.z + d.z) / 3 - heart.z)};
            const bool turned = dot3(normal, out) < 0;
            if (turned) {
                normal = {-normal[0], -normal[1], -normal[2]};
            }
            block.loose.push_back(
                {{vertexOf(a, normal), vertexOf(turned ? d : b, normal), vertexOf(turned ? b : d, normal)},
                 Loose::Debris,
                 shade});
        };
        for (size_t k = 0; k < low.size(); ++k) {
            const size_t next = (k + 1) % low.size();
            face(low[k], low[next], high[next]);
            face(low[k], high[next], high[k]);
            face(high[k], high[next], top);
        }
    }

    const Ground& g;
    Bounds core;
    std::span<const std::uint32_t> pieces;
    const std::vector<float>& height;
};
} // namespace

void addLoose(const Model& m, const Bounds& core, const Strip& strip, std::span<const std::uint32_t> pieces,
              terrain::contact::Block& block, KeptBlock& kept) {
    // A walkable plate keeps its edge and a platform its top; on both the sediment stays a tint.
    const bool platform =
        std::ranges::all_of(strip.sources, [](const Source& s) { return s.joint == Joint::Platform; });
    if (strip.walk || platform || std::ranges::none_of(strip.sediment, [](float s) { return s > 0; })) {
        return;
    }
    const Ground ground(m, strip);
    const auto height = heapHeights(ground, core, kept);
    emitHeaps(ground, core, height, block);
    Stones(ground, core, pieces, height).lay(block, kept);
}
} // namespace prkos::terrainContact
