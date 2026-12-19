#include "prkos/procgen/buildings/supports.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace prkos::buildings {
namespace {
/// The most grid nodes one support's surface is solved on; a larger support takes a coarser grid.
constexpr size_t mostNodes = 4'000'000;
/// The outline's distance field is kept exact this many cells from the rim; further in only its sign
/// matters. The joined solid's is kept exact as far as its widest blend reaches.
constexpr int bandCells = 3;

struct Grid {
    double left{}, top{}, cell{};
    int nx{}, ny{};
    size_t at(int i, int j) const {
        return size_t(j) * size_t(nx) + size_t(i);
    }
    WorldPoint point(int i, int j) const {
        return {left + i * cell, top + j * cell};
    }
    /// A field at any point inside the grid, linear between its nodes.
    double sample(std::span<const float> field, WorldPoint p) const {
        const double fx = std::clamp((p.x - left) / cell, 0., nx - 1.001),
                     fy = std::clamp((p.y - top) / cell, 0., ny - 1.001);
        const int i = int(fx), j = int(fy);
        const double u = fx - i, v = fy - j;
        return (1 - v) * ((1 - u) * field[at(i, j)] + u * field[at(i + 1, j)]) +
               v * ((1 - u) * field[at(i, j + 1)] + u * field[at(i + 1, j + 1)]);
    }
};
double segmentDistance(WorldPoint p, WorldPoint a, WorldPoint b) {
    const double dx = b.x - a.x, dy = b.y - a.y, squared = dx * dx + dy * dy;
    double t = squared > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / squared : 0;
    t = std::clamp(t, 0., 1.);
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}
// The signed distance to rings at every node: negative inside (non-zero winding), exact within `band`
// cells and ± the band beyond.
std::vector<float> distanceField(std::span<const Ring> rings, const Grid& g, int cells) {
    const double band = cells * g.cell;
    std::vector<float> field(size_t(g.nx) * size_t(g.ny), float(band));
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const int i0 = std::max(0, int(std::floor((std::min(a.x, b.x) - band - g.left) / g.cell)));
            const int i1 = std::min(g.nx - 1, int(std::ceil((std::max(a.x, b.x) + band - g.left) / g.cell)));
            const int j0 = std::max(0, int(std::floor((std::min(a.y, b.y) - band - g.top) / g.cell)));
            const int j1 = std::min(g.ny - 1, int(std::ceil((std::max(a.y, b.y) + band - g.top) / g.cell)));
            for (int j = j0; j <= j1; ++j) {
                for (int i = i0; i <= i1; ++i) {
                    auto& f = field[g.at(i, j)];
                    f = std::min(f, float(segmentDistance(g.point(i, j), a, b)));
                }
            }
        }
    }
    // The sign, row by row, by the winding of the rings round each node.
    std::vector<std::pair<double, int>> crossings;
    for (int j = 0; j < g.ny; ++j) {
        const double y = g.top + j * g.cell;
        crossings.clear();
        for (const auto& ring : rings) {
            for (size_t k = 0; k < ring.size(); ++k) {
                const auto a = ring[k], b = ring[(k + 1) % ring.size()];
                if ((a.y <= y) != (b.y <= y)) {
                    const double x = a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x);
                    crossings.emplace_back(x, b.y > a.y ? 1 : -1);
                }
            }
        }
        std::ranges::sort(crossings);
        int winding = 0;
        size_t next = 0;
        for (int i = 0; i < g.nx; ++i) {
            const double x = g.left + i * g.cell;
            while (next < crossings.size() && crossings[next].first < x) {
                winding += crossings[next++].second;
            }
            if (winding != 0) {
                field[g.at(i, j)] = -field[g.at(i, j)];
            }
        }
    }
    return field;
}
} // namespace

double supportHalfThickness(double r, double limitM) {
    if (!(r > 0)) {
        return 0;
    }
    const double d0 = .24 * std::pow(r / .35, 2 / 2.8);
    return limitM > 0 ? d0 / std::pow(1 + std::pow(d0 / limitM, 6), 1 / 6.) : d0;
}

double supportBlend(double distanceM, double blendM) {
    if (!(blendM > 0) || !(distanceM < blendM)) {
        return 0;
    }
    const double root = std::sqrt(blendM) - std::sqrt(std::max(0., distanceM));
    return root * root;
}

double supportShift(WorldPoint point, std::span<const SlabBend> bends) {
    double shift = 0;
    for (const auto& bend : bends) {
        const double l = std::hypot(bend.along.x, bend.along.y);
        if (!(l > 0) || !(bend.reachM > 0) || !(bend.heightM > 0)) {
            continue;
        }
        const WorldPoint along{bend.along.x / l, bend.along.y / l};
        WorldPoint down{-along.y, along.x};
        if (down.y < 0) {
            down = {-down.x, -down.y};
        }
        const WorldPoint d{point.x - bend.at.x, point.y - bend.at.y};
        const double t = std::clamp(std::abs(d.x * along.x + d.y * along.y) / bend.reachM, 0., 1.);
        const double f = 1 - 3 * t * t + 2 * t * t * t;
        if (f <= 0) {
            continue;
        }
        const double a = std::clamp((d.x * down.x + d.y * down.y) / (bend.heightM * f), 0., 1.);
        shift = std::max(shift, bend.shiftM * f * (1 - std::sqrt(a * (2 - a))));
    }
    return shift;
}

std::vector<SurfaceVertex> supportSurface(std::span<const Ring> outline, const SurfaceSettings& settings,
                                          const std::function<bool(WorldPoint)>& rock) {
    std::vector<SurfaceVertex> triangles;
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = -left;
    for (const auto& ring : outline) {
        for (const auto p : ring) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    if (!(right > left) || !(bottom > top) || !(settings.cellM > 0)) {
        return triangles;
    }
    Grid g;
    g.cell = settings.cellM;
    while ((right - left) / g.cell * ((bottom - top) / g.cell) > double(mostNodes)) {
        g.cell *= 1.25;
    }
    g.left = left - 2 * g.cell;
    g.top = top - 2 * g.cell;
    g.nx = int(std::ceil((right - left) / g.cell)) + 5;
    g.ny = int(std::ceil((bottom - top) / g.cell)) + 5;
    const auto field = distanceField(outline, g, bandCells);
    const size_t count = field.size();
    auto inside = [&](size_t k) { return field[k] < 0; };
    // What the support is joined to, and how far its front comes forward round the joints.
    double widest = 0;
    for (const auto& joint : settings.joints) {
        widest = std::max(widest, joint.blendM);
    }
    const auto joined = settings.joined.empty()
                            ? std::vector<float>{}
                            : distanceField(settings.joined, g, int(std::ceil(widest / g.cell)) + 2);
    auto hiddenByJoined = [&](size_t k) { return !joined.empty() && joined[k] < 0; };
    // How far the front comes forward round the joints at `p`, `distance` from what it is joined to, and
    // how steeply it does there (the blend's slope away from the solid, −de/dw, taken no nearer the
    // solid than half a cell): of the joint that brings it furthest forward.
    struct Blend {
        double forward = 0, steep = 0;
    };
    const double nearest = .5 * g.cell;
    auto blendAt = [&](WorldPoint p, double distance) {
        Blend blend;
        for (const auto& joint : settings.joints) {
            const double t = std::clamp((std::hypot(p.x - joint.at.x, p.y - joint.at.y) - joint.aroundM) /
                                            std::max(joint.fadeM, 1e-9),
                                        0., 1.);
            const double k = joint.blendM * (1 - 3 * t * t + 2 * t * t * t);
            const double forward = supportBlend(distance, k);
            if (forward > blend.forward) {
                const double w = std::max(distance, nearest);
                blend = {forward, w < k ? (std::sqrt(k) - std::sqrt(w)) / std::sqrt(w) : 0.};
            }
        }
        return blend;
    };
    // At `p`: the blend there, and the direction away from what the support is joined to.
    struct JointSide {
        Blend blend;
        WorldPoint away;
    };
    auto jointSide = [&](WorldPoint p) {
        if (joined.empty()) {
            return JointSide{};
        }
        const double h = g.cell;
        const WorldPoint gradient{g.sample(joined, {p.x + h, p.y}) - g.sample(joined, {p.x - h, p.y}),
                                  g.sample(joined, {p.x, p.y + h}) - g.sample(joined, {p.x, p.y - h})};
        const double l = std::hypot(gradient.x, gradient.y);
        return JointSide{blendAt(p, g.sample(joined, p)),
                         l > 0 ? WorldPoint{gradient.x / l, gradient.y / l} : WorldPoint{0, 0}};
    };
    // The normal of the front, from the slope of the support's own face and the blend's.
    auto normalOf = [](double slopeX, double slopeY, const JointSide& side) {
        const double x = slopeX + side.blend.steep * side.away.x, y = slopeY + side.blend.steep * side.away.y;
        const double l = std::sqrt(x * x + y * y + 1);
        return std::array<float, 3>{float(x / l), float(y / l), float(1 / l)};
    };
    // The share of a cell from node p to neighbour q at which the rim lies.
    auto share = [&](size_t p, size_t q) {
        const double a = -field[p], b = field[q];
        return std::clamp(a / (a + b), .02, 1.);
    };

    // -Δu = 1, u = 0 on the rim (Shortley-Weller at nodes next to it), by over-relaxed Gauss-Seidel.
    struct Node {
        size_t k;
        size_t n[4];   ///< East, west, south, north; SIZE_MAX where the rim lies between.
        double a[4];   ///< Their weights.
        double centre; ///< The weight of the node itself.
    };
    std::vector<Node> nodes;
    std::vector<double> u(count, 0.);
    double deepest = 0;
    for (int j = 1; j + 1 < g.ny; ++j) {
        for (int i = 1; i + 1 < g.nx; ++i) {
            const size_t k = g.at(i, j);
            if (!inside(k)) {
                continue;
            }
            const size_t around[4]{g.at(i + 1, j), g.at(i - 1, j), g.at(i, j + 1), g.at(i, j - 1)};
            double theta[4];
            Node node{k, {}, {}, 0};
            for (int s = 0; s < 4; ++s) {
                const bool in = inside(around[s]);
                theta[s] = in ? 1. : share(k, around[s]);
                node.n[s] = in ? around[s] : SIZE_MAX;
            }
            for (int axis = 0; axis < 2; ++axis) {
                const double t1 = theta[2 * axis], t2 = theta[2 * axis + 1];
                node.a[2 * axis] = 2 / (t1 * (t1 + t2));
                node.a[2 * axis + 1] = 2 / (t2 * (t1 + t2));
                node.centre += 2 / (t1 * t2);
            }
            const double d = -field[k];
            u[k] = .5 * d * d;
            deepest = std::max(deepest, d);
            nodes.push_back(node);
        }
    }
    // The widest part sets how far the relaxation may lean (the optimum for a square of its size).
    const double across = std::max(2., 2 * std::max(deepest, double(bandCells) * g.cell) / g.cell);
    const double omega = std::min(1.95, 2 / (1 + std::sin(3.14159265358979 / across)));
    const double h2 = g.cell * g.cell;
    for (int sweep = 0; sweep < 6000; ++sweep) {
        double change = 0, largest = 0;
        for (const auto& node : nodes) {
            double sum = h2;
            for (int s = 0; s < 4; ++s) {
                if (node.n[s] != SIZE_MAX) {
                    sum += node.a[s] * u[node.n[s]];
                }
            }
            const double next = u[node.k] + omega * (sum / node.centre - u[node.k]);
            change = std::max(change, std::abs(next - u[node.k]));
            largest = std::max(largest, next);
            u[node.k] = next;
        }
        if (change <= 1e-7 * std::max(largest, 1e-6)) {
            break;
        }
    }

    // The front face at every node inside, and the rim where it meets the back: the support's own (`own`),
    // then brought forward round its joints.
    const double z0 = settings.middleM;
    std::vector<float> own(count, 0.f), depth(count, 0.f);
    std::vector<JointSide> sides(count);
    std::vector<bool> blocked(count, false); // hidden by what it is joined to or by the rock
    for (const auto& node : nodes) {
        const auto k = node.k;
        const int i = int(k % size_t(g.nx)), j = int(k / size_t(g.nx));
        const auto p = g.point(i, j);
        const double r = std::sqrt(std::max(0., 2 * u[k]));
        own[k] = float(z0 - supportShift(p, settings.bends) - supportHalfThickness(r, settings.limitM));
        sides[k] = jointSide(p);
        depth[k] = float(own[k] - sides[k].blend.forward);
        blocked[k] = hiddenByJoined(k) || (rock && rock(p));
    }
    auto ownRim = [&](WorldPoint p) { return z0 - supportShift(p, settings.bends); };
    // The normal at a node from the slope of the support's own face, towards the rim where a neighbour is
    // outside, and from the blend's.
    std::vector<std::array<float, 2>> slopes(count, {0.f, 0.f});
    std::vector<std::array<float, 3>> normals(count, {0.f, 0.f, 1.f});
    for (const auto& node : nodes) {
        const auto k = node.k;
        const int i = int(k % size_t(g.nx)), j = int(k / size_t(g.nx));
        const auto p = g.point(i, j);
        double slope[2];
        for (int axis = 0; axis < 2; ++axis) {
            double z[2], at[2];
            for (int side = 0; side < 2; ++side) {
                const int s = 2 * axis + side;
                const double sign = side == 0 ? 1 : -1;
                if (node.n[s] != SIZE_MAX) {
                    z[side] = own[node.n[s]];
                    at[side] = sign * g.cell;
                } else {
                    const size_t q = axis == 0 ? g.at(i + int(sign), j) : g.at(i, j + int(sign));
                    const double t = share(k, q) * g.cell;
                    const WorldPoint rim =
                        axis == 0 ? WorldPoint{p.x + sign * t, p.y} : WorldPoint{p.x, p.y + sign * t};
                    z[side] = ownRim(rim);
                    at[side] = sign * t;
                }
            }
            slope[axis] = (z[0] - z[1]) / (at[0] - at[1]);
        }
        slopes[k] = {float(slope[0]), float(slope[1])};
        normals[k] = normalOf(slope[0], slope[1], sides[k]);
    }

    // Marching squares over the cells: the parts inside the outline and outside the rock.
    auto in = [&](size_t k) { return inside(k) && !blocked[k]; };
    auto corner = [&](int i, int j) {
        const size_t k = g.at(i, j);
        const auto p = g.point(i, j);
        return SurfaceVertex{float(p.x), float(p.y), depth[k], normals[k]};
    };
    // Where the face ends on the cell edge from node p (kept) to node q (left out).
    auto rimPoint = [&](int pi, int pj, int qi, int qj) {
        const size_t p = g.at(pi, pj), q = g.at(qi, qj);
        const auto a = g.point(pi, pj), b = g.point(qi, qj);
        if (!inside(q)) {
            const double t = share(p, q);
            const WorldPoint at{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            // Outwards: the slope of the field along the edge and across it.
            const double along = (field[q] - field[p]) / g.cell;
            WorldPoint n{(qi - pi) * along, (qj - pj) * along};
            const int ox = qj != pj ? 1 : 0, oy = qi != pi ? 1 : 0; // the next row or column
            if (pi + ox < g.nx && pj + oy < g.ny && qi + ox < g.nx && qj + oy < g.ny) {
                const double slope =
                    (field[g.at(pi + ox, pj + oy)] + field[g.at(qi + ox, qj + oy)] - field[p] - field[q]) /
                    (2 * g.cell);
                n = {n.x + ox * slope, n.y + oy * slope};
            }
            double l = std::hypot(n.x, n.y);
            if (!(l > 0)) {
                n = {double(qi - pi), double(qj - pj)};
                l = 1;
            }
            // Where the rim runs along what the support is joined to and is blended into it, the face there
            // is the blend's, as where the solid cuts it.
            const auto side = jointSide(at);
            if (side.blend.forward > 0 && g.sample(joined, at) < g.cell) {
                return SurfaceVertex{float(at.x), float(at.y), float(ownRim(at) - side.blend.forward),
                                     normalOf(slopes[p][0], slopes[p][1], side)};
            }
            return SurfaceVertex{float(at.x),
                                 float(at.y),
                                 float(ownRim(at) - side.blend.forward),
                                 {float(n.x / l), float(n.y / l), 0.f}};
        }
        // What it is joined to, by its distance field: the face there is the support's own between the two
        // nodes, turned by the blend into the solid's.
        if (hiddenByJoined(q) && !hiddenByJoined(p)) {
            const double t = std::clamp(joined[p] / (joined[p] - joined[q]), 0.f, 1.f);
            const WorldPoint at{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            const auto side = jointSide(at);
            // Where it is blended into the solid, the face ends in the solid's own: it looks the way the
            // solid's face does there, so that no edge shows between the two.
            if (side.blend.forward > 0 && (side.away.x != 0 || side.away.y != 0)) {
                return SurfaceVertex{float(at.x),
                                     float(at.y),
                                     float(depth[p] + (depth[q] - depth[p]) * t),
                                     {float(side.away.x), float(side.away.y), 0.f}};
            }
            return SurfaceVertex{float(at.x), float(at.y), float(depth[p] + (depth[q] - depth[p]) * t),
                                 normalOf(slopes[p][0] + (slopes[q][0] - slopes[p][0]) * t,
                                          slopes[p][1] + (slopes[q][1] - slopes[p][1]) * t, side)};
        }
        // The rock: halve the edge until its rim is found, and take the face there between the two nodes.
        double t = 0;
        {
            double lo = 0, hi = 1;
            for (int step = 0; step < 8; ++step) {
                const double mid = (lo + hi) / 2;
                (rock && rock({a.x + (b.x - a.x) * mid, a.y + (b.y - a.y) * mid}) ? hi : lo) = mid;
            }
            t = (lo + hi) / 2;
        }
        const auto& np = normals[p];
        const auto& nq = normals[q];
        std::array<float, 3> n{};
        float l = 0;
        for (int c = 0; c < 3; ++c) {
            n[size_t(c)] = float(np[size_t(c)] + (nq[size_t(c)] - np[size_t(c)]) * t);
            l += n[size_t(c)] * n[size_t(c)];
        }
        l = std::sqrt(l);
        for (auto& c : n) {
            c /= l;
        }
        return SurfaceVertex{float(a.x + (b.x - a.x) * t), float(a.y + (b.y - a.y) * t),
                             float(depth[p] + (depth[q] - depth[p]) * t), n};
    };
    std::vector<SurfaceVertex> polygon;
    auto emit = [&]() {
        for (size_t k = 1; k + 1 < polygon.size(); ++k) {
            triangles.insert(triangles.end(), {polygon[0], polygon[k], polygon[k + 1]});
        }
        polygon.clear();
    };
    for (int j = 0; j + 1 < g.ny; ++j) {
        for (int i = 0; i + 1 < g.nx; ++i) {
            // Corners clockwise on screen: top left, top right, bottom right, bottom left.
            const int ci[4]{i, i + 1, i + 1, i}, cj[4]{j, j, j + 1, j + 1};
            bool kept[4];
            int keptCount = 0;
            for (int c = 0; c < 4; ++c) {
                kept[c] = in(g.at(ci[c], cj[c]));
                keptCount += kept[c];
            }
            if (keptCount == 0) {
                continue;
            }
            const bool saddle = keptCount == 2 && kept[0] == kept[2];
            const double middle = (field[g.at(ci[0], cj[0])] + field[g.at(ci[1], cj[1])] +
                                   field[g.at(ci[2], cj[2])] + field[g.at(ci[3], cj[3])]) /
                                  4;
            if (saddle && middle >= 0) {
                // Two corners apart: a triangle at each.
                for (int c = 0; c < 4; ++c) {
                    if (kept[c]) {
                        const int b = (c + 3) % 4, a = (c + 1) % 4;
                        polygon = {corner(ci[c], cj[c]), rimPoint(ci[c], cj[c], ci[a], cj[a]),
                                   rimPoint(ci[c], cj[c], ci[b], cj[b])};
                        emit();
                    }
                }
                continue;
            }
            for (int c = 0; c < 4; ++c) {
                const int a = (c + 1) % 4;
                if (kept[c]) {
                    polygon.push_back(corner(ci[c], cj[c]));
                }
                if (kept[c] != kept[a]) {
                    polygon.push_back(kept[c] ? rimPoint(ci[c], cj[c], ci[a], cj[a])
                                              : rimPoint(ci[a], cj[a], ci[c], cj[c]));
                }
            }
            emit();
        }
    }
    return triangles;
}
} // namespace prkos::buildings
