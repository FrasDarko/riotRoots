// One block (model.hpp): the fields of every surface near a joint in it, and the maps made from them.
#include "fracture.hpp"
#include "strip.hpp"

#include "prkos/procgen/terrain/core.hpp"

#include <algorithm>
#include <limits>
#include <map>

namespace prkos::terrainContact {
namespace {
using terrain::contact::blockM;
using terrain::contact::blockTexels;
using terrain::contact::Masks;
using terrain::contact::Slope;

/// How far round a block its faces and its strips are measured, metres: the reach of a joint and a little;
/// for the strips the reach of a heap more; and how far the joints that break the pieces of a block lie, at
/// most the reach of a break and two large cells of its pattern.
constexpr double faceMarginM = .85, stripMarginM = 2.30, breakMarginM = 3.2;
constexpr int facePad = 34;
/// Rock over the edge of a shell keeps the traces of the joint under it this far in.
constexpr double overM = .30;
/// How far in from its edge the front of a shell is measured.
constexpr double frontM = shellFrontM;

std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0., 1.) * 255));
}
Amounts scaled(const Amounts& a, double s) {
    return {a.excavation * s, a.erosion * s, a.minerals * s};
}
std::int8_t slopeByte(double v) {
    return std::int8_t(std::lround(std::clamp(v * terrain::contact::slopeSteps, -127., 127.)));
}
std::uint64_t orderOf(Joint joint, WorldPoint a, WorldPoint b) {
    const auto cell = [](double v) {
        return std::uint64_t(std::llround(v / .002) + (1ll << 29)) & 0x3fffffff;
    };
    return std::uint64_t(joint) << 60 | cell((a.y + b.y) / 2) << 30 | cell((a.x + b.x) / 2);
}
Bounds coreOf(int x, int y) {
    return {x * blockM, (x + 1) * blockM, y * blockM, (y + 1) * blockM};
}
WorldPoint middleOf(const Piece& p) {
    return (p.a + p.b) * .5;
}

/// The maps of a flat face in the block; empty masks where nothing reaches it.
terrain::contact::FaceMap faceMap(const Model& m, int bx, int by, int faceIndex,
                                  const std::vector<std::uint32_t>& pieces) {
    const auto& face = m.faces[size_t(faceIndex)];
    constexpr int n = blockTexels + 2 * facePad;
    const auto at = [](int block, int i) { return (block * blockTexels - facePad + i + .5) * stepM; };
    Chart rock;
    for (int i = 0; i < n; ++i) {
        rock.u.push_back(at(bx, i));
        rock.v.push_back(at(by, i));
    }
    rock.valid.assign(size_t(n) * n, 0);
    Chart over = rock; // the rock over the edge of a shell
    const Shell* shell = m.shellAt(std::max(0., face.frontM));
    std::vector<std::uint8_t> taken(size_t(n), 0);
    for (int j = 0; j < n; ++j) {
        auto* row = rock.valid.data() + size_t(j) * n;
        face.region.row(rock.v[size_t(j)], rock.u[0], stepM, n, row);
        std::ranges::fill(taken, std::uint8_t{0});
        if (shell) {
            shell->region.row(rock.v[size_t(j)], rock.u[0], stepM, n, taken.data());
        }
        for (int i = 0; i < n; ++i) {
            if (taken[size_t(i)] && row[i]) {
                row[i] = 0;
                over.valid[size_t(j) * n + size_t(i)] = 1;
            }
        }
    }
    std::vector<Seed> seeds;
    for (const auto k : pieces) {
        const auto& p = m.pieces[k];
        seeds.push_back({p.a.x, p.a.y, p.b.x, p.b.y, p.gapM, orderOf(p.joint, p.a, p.b), int(k)});
    }
    const auto near = fieldOf(rock, seeds, reachM);
    for (auto& s : seeds) {
        s.baseM = 0;
    }
    const auto under = fieldOf(over, seeds, overM);

    // Between a piece's middle and its neighbours' a value changes evenly.
    const auto along = [&](const Piece& p, double share, double Piece::* of, double end = 0) {
        const double here = p.*of;
        const int next = share < .5 ? p.before : p.after;
        const double there = next >= 0 ? m.pieces[size_t(next)].*of : end;
        return here + ((here + there) / 2 - here) * std::abs(share - .5) * 2;
    };
    terrain::contact::FaceMap map{face.prism, face.slot, {}, {}};
    constexpr int apron = 1, size = blockTexels + 2 * apron;
    std::vector<float> height(size_t(size) * size, 0.f);
    std::vector<std::uint8_t> on(height.size(), 0);
    std::vector<Masks> masks(size_t(blockTexels) * blockTexels);
    bool any = false;
    for (int j = 0; j < size; ++j) {
        for (int i = 0; i < size; ++i) {
            const int ci = facePad - apron + i, cj = facePad - apron + j;
            const size_t cell = size_t(cj) * n + size_t(ci), here = size_t(j) * size + size_t(i);
            const bool below = over.valid[cell];
            on[here] = rock.valid[cell] || below;
            const Nearest& to = below ? under[cell] : near[cell];
            if (to.seed < 0) {
                continue;
            }
            const auto& piece = m.pieces[size_t(seeds[size_t(to.seed)].id)];
            const double d = below ? piece.gapM : double(to.distanceM);
            const WorldPoint q{rock.u[size_t(ci)], rock.v[size_t(cj)]};
            const bool inside = i >= apron && j >= apron && i < size - apron && j < size - apron;
            const size_t texel = inside ? size_t(j - apron) * blockTexels + size_t(i - apron) : 0;
            if (d >= .6) { // no channel of the rock reaches further
                continue;
            }
            const Point3 p{q.x, q.y, face.frontM};
            const auto rockThere =
                geologyAt(*m.input->scene, q.x, q.y + face.outlineDown, face.region.edgeDistance(q, .65));
            const Amounts a = scaled(m.traces.at(p, rockThere, d, piece.joint),
                                     along(piece, to.share, &Piece::open, piece.open));
            if (a.excavation <= 0 && a.erosion <= 0 && a.minerals <= 0) {
                continue;
            }
            height[here] =
                float(m.traces.relief(p, a, 0, m.traces.weak(rockThere, m.traces.grain(rockThere)), true));
            if (inside) {
                masks[texel] = {byte(a.excavation), 0, byte(a.erosion), byte(a.minerals)};
                any = any || masks[texel].any();
            }
        }
    }
    if (!any) {
        return map;
    }
    map.masks = std::move(masks);
    map.slopes.resize(map.masks.size());
    const auto slope = [&](size_t here, size_t step) {
        const size_t a = on[here - step] ? here - step : here, b = on[here + step] ? here + step : here;
        return a == b ? 0. : (double(height[b]) - height[a]) / (double((b - a) / step) * stepM);
    };
    for (int j = 0; j < blockTexels; ++j) {
        for (int i = 0; i < blockTexels; ++i) {
            const size_t here = size_t(j + apron) * size + size_t(i + apron);
            if (on[here]) {
                map.slopes[size_t(j) * blockTexels + size_t(i)] = {slopeByte(slope(here, 1)),
                                                                   slopeByte(slope(here, size))};
            }
        }
    }
    return map;
}

/// What the joints of a column keep of their traces.
double openOf(const Model& m, const ShellColumn& column) {
    double open = 1;
    for (const auto& cover : column.covers) {
        open = std::min(open, cover.piece >= 0 ? m.pieces[size_t(cover.piece)].open : 1);
    }
    return open;
}

/// A stretch of the depth a column of a strip is covered over.
struct Covered {
    double from, to;
    bool joint; ///< A joint runs along its edge (otherwise other rock, or no shell).
    Source source;
};
/// Make the surface and the seeds of a strip from what covers its columns: sorted, not overlapping.
/// @return Whether a joint runs along it; without one there is nothing to measure from.
bool lay(Strip& strip, std::vector<std::vector<Covered>> covered, double from, double to) {
    auto& chart = strip.chart;
    const int n = int(strip.columns.size());
    double nearest = 1e9;
    for (const auto& column : covered) {
        for (const auto& c : column) {
            if (c.joint) {
                nearest = std::min(nearest, c.from);
            }
        }
    }
    if (nearest >= to) {
        return false;
    }
    strip.frontM = from;
    strip.firstRow = int(std::floor(std::max(from, nearest - stripMarginM) / stepM + 1e-6));
    const int last = int(std::ceil(to / stepM - 1e-6));
    for (int r = strip.firstRow; r < last; ++r) {
        chart.v.push_back(std::clamp((r + .5) * stepM, from, to)); // the outer rows end with the surface
    }
    const int rows = chart.rows();
    chart.valid.assign(size_t(n) * size_t(rows), 1);
    strip.covers.assign(chart.valid.size(), {});
    const auto seed = [&](double u0, double v0, double u1, double v1, const Covered& c, int i) {
        const Point3 a = strip.point(i, v0), b = strip.point(i, v1);
        // (the kind, the place in the level and the depth: no two seeds of a strip share all three)
        const std::uint64_t order = orderOf(c.source.joint, {a.x, a.y + (v0 + v1) * .01}, {b.x, b.y});
        strip.seeds.push_back({u0, v0, u1, v1, 0, order, int(strip.seeds.size())});
        strip.sources.push_back(c.source);
    };
    const auto left = [&](int i) {
        return i == 0 ? chart.u[0] : (chart.u[size_t(i) - 1] + chart.u[size_t(i)]) / 2;
    };
    strip.joints.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        for (const auto& c : covered[size_t(i)]) {
            if (c.joint) {
                strip.joints[size_t(i)].push_back({c.from, c.to, c.source.joint});
            }
            for (int j = 0; j < rows; ++j) {
                if (chart.v[size_t(j)] >= c.from && chart.v[size_t(j)] <= c.to) {
                    chart.valid[strip.index(i, j)] = 0;
                    strip.covers[strip.index(i, j)] = {float(c.from), float(c.to), c.joint};
                }
            }
            if (!c.joint) {
                continue;
            }
            const double u0 = left(i), u1 = i + 1 < n ? left(i + 1) : chart.u[size_t(i)];
            if (c.from > from + 1e-6) {
                seed(u0, c.from, u1, c.from, c, i);
            }
            if (c.to < to - 1e-6) {
                seed(u0, c.to, u1, c.to, c, i);
            }
        }
        // Where the next column is free and this one is not, or the other way round.
        for (const int other : {i - 1, i + 1}) {
            if (other < 0 || other >= n) {
                continue;
            }
            for (const auto& c : covered[size_t(i)]) {
                if (!c.joint) {
                    continue;
                }
                double begin = c.from;
                const double u = other < i ? left(i) : left(other);
                for (const auto& o : covered[size_t(other)]) {
                    if (o.to <= begin || o.from >= c.to) {
                        continue;
                    }
                    if (o.from > begin + 1e-6) {
                        seed(u, begin, u, o.from, c, i);
                    }
                    begin = o.to;
                }
                if (begin < c.to - 1e-6) {
                    seed(u, begin, u, c.to, c, i);
                }
            }
        }
    }
    return true;
}
/// Join what overlaps; a joint in front keeps its own source.
std::vector<Covered> joined(std::vector<Covered> parts) {
    std::ranges::stable_sort(parts, {}, &Covered::from);
    std::vector<Covered> out;
    for (const auto& c : parts) {
        if (c.to <= c.from) {
            continue;
        }
        if (!out.empty() && c.from <= out.back().to + 1e-6 && (out.back().joint || !c.joint)) {
            out.back().to = std::max(out.back().to, c.to);
        } else if (!out.empty() && c.from < out.back().to) { // a joint behind other cover
            if (c.to > out.back().to) {
                out.push_back(c);
                out.back().from = out[out.size() - 2].to;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

/// The outer faces of the shells round the block, one strip per stretch of edge.
void addShellStrips(const Model& m, const Bounds& area, Fractures& fractures, std::vector<Strip>& strips) {
    const auto in = [&](int c) {
        return m.columns[size_t(c)].solid && inside(area, m.columns[size_t(c)].middle);
    };
    std::vector<std::uint8_t> done(m.columns.size(), 0);
    for (int pass = 0; pass < 2; ++pass) { // open stretches from their ends, then closed rings
        for (int c = 0; c < int(m.columns.size()); ++c) {
            if (done[size_t(c)] || !in(c) || (pass == 0 && in(m.columns[size_t(c)].before))) {
                continue;
            }
            int first = c;
            if (pass == 1) { // a whole ring: from where it looks down, where nothing lies
                int from = c;
                while (m.columns[size_t(from)].outward.y <= .5 && m.columns[size_t(from)].after != c) {
                    from = m.columns[size_t(from)].after;
                }
                first = m.columns[size_t(from)].outward.y > .5 ? from : c;
            }
            Strip strip;
            strip.owner = m.columns[size_t(c)].building;
            const Shell& shell = m.shells[size_t(m.columns[size_t(c)].shell)];
            std::vector<std::vector<Covered>> covered;
            bool joint = false;
            double u = 0;
            for (int at = first; !done[size_t(at)] && in(at); at = m.columns[size_t(at)].after) {
                done[size_t(at)] = 1;
                const auto& column = m.columns[size_t(at)];
                const double l = length(column.b - column.a);
                strip.columns.push_back({column.middle, column.outward});
                strip.chart.u.push_back(u + l / 2);
                strip.chart.height.push_back(-column.middle.y);
                u += l;
                std::vector<Covered> parts;
                for (const auto& cover : column.covers) {
                    const auto& face = m.faces[size_t(cover.face)];
                    // Where the rock is broken the shell is bare as far as the break goes into it.
                    const double bare =
                        cover.piece >= 0 ? fractures.behind(cover.face, column.middle + column.outward * .012)
                                         : 0;
                    parts.push_back(
                        {cover.fromM + bare,
                         cover.toM,
                         true,
                         {column.joint,
                          geologyAt(*m.input->scene, column.middle.x, column.middle.y + face.outlineDown, 1),
                          openOf(m, column)}});
                }
                covered.push_back(joined(std::move(parts)));
                joint = joint || !covered.back().empty();
            }
            if (joint && strip.columns.size() > 1) {
                if (lay(strip, std::move(covered), shell.fromM > 0 ? shell.fromM : -frontM, shell.toM)) {
                    strips.push_back(std::move(strip));
                }
            }
        }
    }
}

/// The side faces of the rock that look up, where a building stands on one or cuts it.
void addLedgeStrips(const Model& m, const Bounds& area, std::span<const int> shellColumns,
                    std::vector<Strip>& strips) {
    const double deepest = m.shells.back().toM;
    // The kind of the joint at a point: that of the nearest piece of a shell's edge.
    std::vector<std::pair<double, int>> byX;
    for (const int c : shellColumns) {
        byX.emplace_back(m.columns[size_t(c)].middle.x, c);
    }
    std::ranges::sort(byX);
    const auto jointAt = [&](WorldPoint p) {
        int best = -1;
        double nearest = .10;
        for (auto at = std::ranges::lower_bound(byX, std::pair{p.x - nearest, -1});
             at != byX.end() && at->first < p.x + nearest; ++at) {
            const double d = length(m.columns[size_t(at->second)].middle - p);
            if (d < nearest) {
                nearest = d;
                best = at->second;
            }
        }
        return best;
    };
    for (const auto& ledge : m.ledges) {
        if (!overlap(ledge.box, area) || ledge.fromM >= deepest || ledge.toM <= 0) {
            continue;
        }
        const double from = ledge.fromM, to = std::min(ledge.toM, deepest);
        const bool leans = ledge.lean.toM > ledge.lean.fromM;
        Strip strip;
        std::vector<std::vector<Covered>> covered;
        bool joint = false;
        const auto finish = [&] {
            if (joint && strip.columns.size() > 1) {
                strip.onRock = true;
                strip.owner = ledge.prism;
                strip.walk = ledge.walk;
                strip.ledge = leans ? &ledge : nullptr;
                if (lay(strip, std::move(covered), from, to)) {
                    strips.push_back(std::move(strip));
                }
            }
            strip = {};
            covered.clear();
            joint = false;
        };
        std::vector<const FlatFace*> beside; // the rock that may stand on it
        for (const auto& face : m.faces) {
            if (face.prism != ledge.prism && face.frontM < to && face.backM > from &&
                overlap(face.region.bounds(), grown(ledge.box, 2)) && overlap(face.region.bounds(), area)) {
                beside.push_back(&face);
            }
        }
        double u = 0;
        for (size_t e = 0; e + 1 < ledge.points.size(); ++e) {
            const WorldPoint a = ledge.points[e], b = ledge.points[e + 1], outward = outwardOf(a, b);
            const double l = length(b - a);
            const int n = std::max(1, int(std::ceil(l / stepM - 1e-9)));
            for (int c = 0; l > 1e-9 && c < n; ++c, u += l / n) {
                const WorldPoint p = a + (b - a) * ((c + .5) / n);
                if (!inside(area, p)) {
                    finish();
                    continue;
                }
                std::vector<Covered> parts;
                // (a plate that leans is asked every 5 cm of its depth)
                const double slice = leans ? .05 : 1e9;
                for (double v0 = from; v0 < to; v0 += slice) {
                    const double v1 = std::min(to, v0 + slice), mid = leans ? (v0 + v1) / 2 : 0;
                    const WorldPoint q{p.x + (leans ? ledge.lean.at(p.x, mid) : 0), p.y};
                    const WorldPoint outside = q + outward * .010, close = q + outward * .004,
                                     within = q - outward * .010;
                    for (const auto& shell : m.shells) {
                        const double lo = std::max(v0, shell.fromM), hi = std::min(v1, shell.toM);
                        if (hi <= lo || !(shell.region.contains(outside) || shell.region.contains(within))) {
                            continue;
                        }
                        const int column = jointAt(q);
                        const bool solid = column >= 0 && m.columns[size_t(column)].solid;
                        parts.push_back({lo,
                                         hi,
                                         solid,
                                         {solid ? m.columns[size_t(column)].joint : Joint::Side,
                                          geologyAt(*m.input->scene, q.x, q.y + ledge.outlineDown, 0),
                                          solid ? openOf(m, m.columns[size_t(column)]) : 1}});
                        joint = joint || solid;
                    }
                    for (const FlatFace* face : beside) {
                        const double lo = std::max(v0, face->frontM), hi = std::min(v1, face->backM);
                        if (hi > lo && (face->region.contains(outside) || face->region.contains(close))) {
                            parts.push_back({lo, hi, false, {}});
                        }
                    }
                }
                strip.columns.push_back({p, outward});
                strip.chart.u.push_back(u + l / n / 2);
                strip.chart.height.push_back(-p.y);
                covered.push_back(joined(std::move(parts)));
            }
        }
        finish();
    }
}

/// What falls from the edges of the rock onto the strips below them: where it lands is a seed of its own.
void addFalls(const Model& m, std::span<const std::uint32_t> pieces, const std::vector<Strip>& strips,
              std::vector<std::vector<Seed>>& feeds) {
    WorldPoint last{-1e9, 0};
    for (const auto k : pieces) {
        const auto& piece = m.pieces[k];
        if (piece.joint == Joint::Anchor) {
            continue;
        }
        const WorldPoint from = middleOf(piece);
        if (length(from - last) < .05) {
            continue; // an edge every 8 cm at most is enough
        }
        last = from;
        const double v = m.faces[size_t(piece.face)].frontM - .005;
        int best = -1, column = -1;
        double landing = from.y + reachM;
        for (size_t s = 0; s < strips.size(); ++s) {
            const auto& strip = strips[s];
            const int row = int(std::floor(v / stepM)) - strip.firstRow;
            if (row < 0 || row >= strip.chart.rows()) {
                continue;
            }
            for (size_t i = 0; i < strip.columns.size(); ++i) {
                const auto& c = strip.columns[i];
                if (c.outward.y < -.05 && std::abs(c.at.x - from.x) <= stepM / 2 && c.at.y > from.y + .01 &&
                    c.at.y < landing && strip.chart.valid[strip.index(int(i), row)]) {
                    landing = c.at.y;
                    best = int(s);
                    column = int(i);
                }
            }
        }
        if (best < 0) {
            continue;
        }
        bool clear = true;
        for (double y = from.y + .03; clear && y < landing - .02; y += .04) {
            const WorldPoint p{from.x + piece.outward.x * .005, y};
            clear = !m.built(p, std::max(v, 0.)) && std::ranges::none_of(m.faces, [&](const FlatFace& face) {
                return face.frontM < v && face.backM > v && face.region.contains(p);
            });
        }
        if (clear) {
            const double u = strips[size_t(best)].chart.u[size_t(column)];
            feeds[size_t(best)].push_back(
                {u, v, u, v, landing - from.y, orderOf(piece.joint, piece.a, piece.b), -1});
        }
    }
}

/// How much the strip rises round a column, seen from it: a hollow holds what settles.
double basinAt(const Strip& strip, int i, int j) {
    const auto& chart = strip.chart;
    const auto& here = strip.columns[size_t(i)];
    double sum = 0;
    int count = 0;
    for (const double radius : {.08, .20}) {
        for (int k = 0; k < 8; ++k) {
            constexpr double half = .70710678118654752;
            constexpr double across[8]{1, half, 0, -half, -1, -half, 0, half};
            const double u = chart.u[size_t(i)] + radius * across[k], v = radius * across[(k + 6) % 8];
            const int row = j + int(std::lround(v / stepM));
            if (u < chart.u.front() || u > chart.u.back() || row < 0 || row >= chart.rows()) {
                continue;
            }
            const auto next = std::ranges::lower_bound(chart.u, u);
            const int column = std::min(int(next - chart.u.begin()), chart.columns() - 1);
            if (!chart.valid[strip.index(column, row)]) {
                continue;
            }
            ++count;
            sum += std::max(0., dot(strip.columns[size_t(column)].at - here.at, here.outward));
        }
    }
    return count < 4 ? 0 : terrain::core::smoothstep(.004, .045, sum / count);
}

/// The channels of a strip and, where the block holds any of it, its map.
terrain::contact::StripMap stripMap(const Model& m, const Bounds& core, const Strip& strip,
                                    const std::vector<Seed>& falls) {
    const auto& chart = strip.chart;
    const int n = chart.columns(), rows = chart.rows();
    // Only what the block itself shows is asked for, so only the joints within reach of that count.
    const auto reaching = [&](const std::vector<Seed>& seeds) {
        std::vector<Seed> out;
        const Bounds area = grown(core, reachM + .15);
        for (const auto& s : seeds) {
            const auto next = std::ranges::lower_bound(chart.u, s.u0);
            const int i = std::min(int(next - chart.u.begin()), n - 1);
            if (inside(area, strip.columns[size_t(i)].at)) {
                out.push_back(s);
            }
        }
        return out;
    };
    const auto joints = reaching(strip.seeds);
    const auto near = fieldOf(chart, joints, reachM);
    const bool carries =
        std::ranges::any_of(strip.columns, [](const auto& c) { return upOf(c.outward.y) > 0; });
    std::vector<Nearest> feed;
    if (carries) {
        auto sources = joints;
        const auto fallen = reaching(falls);
        sources.insert(sources.end(), fallen.begin(), fallen.end());
        feed = fieldOf(chart, sources, reachM, .01);
    }
    std::vector<Masks> masks(chart.valid.size());
    std::vector<float> height(chart.valid.size(), 0.f);
    std::vector<std::uint8_t> shown(size_t(n), 0); // the block's own columns and those beside them
    for (int i = 0; i < n; ++i) {
        shown[size_t(i)] = inside(grown(core, .10), strip.columns[size_t(i)].at);
    }
    int first = n, last = -1, top = rows, bottom = -1;
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < n; ++i) {
            const size_t cell = strip.index(i, j);
            const Nearest& to = near[cell];
            if (!chart.valid[cell] || to.seed < 0 || !shown[size_t(i)]) {
                continue;
            }
            const auto& source = strip.sources[size_t(joints[size_t(to.seed)].id)];
            const double v = chart.v[size_t(j)], d = to.distanceM;
            const Point3 p = strip.point(i, v);
            const auto& column = strip.columns[size_t(i)];
            const Amounts a = scaled(m.traces.at(p, source.rock, d, source.joint, strip.onRock), source.open);
            double s = 0;
            const double up = v < 0 && !strip.onRock ? 0 : upOf(column.outward.y);
            if (up > 0 && feed[cell].seed >= 0) {
                const double pocket = std::max(basinAt(strip, i, j), .65 * band(d, .22));
                s = source.open * m.traces.sediment(p, d, source.joint,
                                                    {up, band(feed[cell].distanceM - .05, .75), pocket});
            }
            masks[cell] = {byte(a.excavation), byte(s), byte(a.erosion), byte(a.minerals)};
            if (!masks[cell].any()) {
                continue;
            }
            height[cell] = float(m.traces.relief(
                p, a, s, m.traces.weak(source.rock, m.traces.grain(source.rock)), strip.onRock));
            if (inside(core, column.at)) {
                first = std::min(first, i);
                last = std::max(last, i);
                top = std::min(top, j);
                bottom = std::max(bottom, j);
            }
        }
    }
    terrain::contact::StripMap map;
    if (last < 0) {
        return map;
    }
    // A column and a row more on every side, so that a point is read from one map.
    first = std::max(0, first - 2);
    last = std::min(n - 1, last + 2);
    top = std::max(0, top - 1);
    bottom = std::min(rows - 1, bottom + 1);
    map.owner = strip.owner;
    map.firstRow = strip.firstRow + top;
    map.rows = bottom - top + 1;
    for (int i = first; i <= last; ++i) {
        const auto& c = strip.columns[size_t(i)];
        map.columns.push_back({float(c.at.x), float(c.at.y), float(c.outward.x), float(c.outward.y)});
    }
    const auto slope = [&](int i, int j, int di, int dj) {
        const auto there = [&](int a, int b) {
            return a >= 0 && b >= 0 && a < n && b < rows && chart.valid[strip.index(a, b)];
        };
        const int ai = there(i - di, j - dj) ? i - di : i, aj = there(i - di, j - dj) ? j - dj : j;
        const int bi = there(i + di, j + dj) ? i + di : i, bj = there(i + di, j + dj) ? j + dj : j;
        const double way = di ? chart.u[size_t(bi)] - chart.u[size_t(ai)] : (bj - aj) * stepM;
        return way > 1e-6 ? (double(height[strip.index(bi, bj)]) - height[strip.index(ai, aj)]) / way : 0.;
    };
    for (int j = top; j <= bottom; ++j) {
        for (int i = first; i <= last; ++i) {
            const size_t cell = strip.index(i, j);
            // What the surface ends at shows through the interpolation at its edge: the value beside it.
            size_t from = cell;
            if (!chart.valid[cell]) {
                for (const int dj : {-1, 1}) {
                    if (j + dj >= 0 && j + dj < rows && chart.valid[strip.index(i, j + dj)]) {
                        from = strip.index(i, j + dj);
                    }
                }
            }
            map.masks.push_back(masks[from]);
            map.slopes.push_back(chart.valid[cell]
                                     ? Slope{slopeByte(slope(i, j, 1, 0)), slopeByte(slope(i, j, 0, 1))}
                                     : Slope{});
        }
    }
    if (strip.ledge) {
        map.shear = strip.ledge->lean.shear;
        map.shearFromM = strip.ledge->lean.fromM;
        map.shearToM = strip.ledge->lean.toM;
    }
    return map;
}
} // namespace

std::uint64_t keyOf(const Model& m, int x, int y) {
    const Bounds area = grown(coreOf(x, y), haloM);
    Hash hash;
    hash << m.fieldsKey << x << y;
    for (const auto& face : m.faces) {
        if (overlap(face.region.bounds(), area)) {
            hash << face.key;
        }
    }
    for (const auto& ledge : m.ledges) {
        if (overlap(ledge.box, area)) {
            hash << ledge.key;
        }
    }
    for (const auto& c : m.columns) {
        if (inside(area, c.middle)) {
            hash << c.a << c.b << c.joint << c.solid << m.shells[size_t(c.shell)].fromM
                 << m.shells[size_t(c.shell)].toM;
            for (const auto& cover : c.covers) {
                hash << m.faces[size_t(cover.face)].key << cover.fromM << cover.toM << (cover.piece >= 0);
            }
        }
    }
    for (const auto& p : m.pieces) {
        if (inside(area, p.a)) {
            hash << p.a << p.b << p.depthM << p.gapM << p.joint << p.prism << p.slot << p.retreatM << p.breakM
                 << p.zoneM << p.force << p.open << p.amounts.excavation << (p.before >= 0) << (p.after >= 0);
        }
    }
    m.guard.hash(hash, area);
    return hash.value();
}

KeptBlock blockOf(const Model& m, int x, int y, std::uint64_t key) {
    KeptBlock kept;
    kept.key = key;
    kept.x = x;
    kept.y = y;
    const Bounds core = coreOf(x, y), area = grown(core, stripMarginM);
    auto block = std::make_shared<terrain::contact::Block>();
    auto shell = std::make_shared<ShellBlock>();
    block->x = shell->x = x;
    block->y = shell->y = y;

    std::map<std::pair<int, int>, std::pair<int, std::vector<std::uint32_t>>> byFace; // prism and slot
    std::vector<std::uint32_t> pieces;
    const Bounds faces = grown(core, faceMarginM), breaks = grown(core, breakMarginM);
    Fractures fractures(m);
    for (size_t k = 0; k < m.pieces.size(); ++k) {
        const auto& p = m.pieces[k];
        if (inside(area, middleOf(p))) {
            pieces.push_back(std::uint32_t(k));
        }
        if (p.breakM > 0 && inside(breaks, middleOf(p))) {
            fractures.add(p.face, std::uint32_t(k));
        }
        if (inside(faces, middleOf(p))) {
            auto& entry = byFace[{p.prism, p.slot}];
            entry.first = p.face;
            entry.second.push_back(std::uint32_t(k));
        }
    }
    for (const auto& [face, entry] : byFace) {
        auto map = faceMap(m, x, y, entry.first, entry.second);
        if (!map.masks.empty()) {
            block->faces.push_back(std::move(map));
        }
    }
    std::vector<int> shellColumns;
    for (size_t c = 0; c < m.columns.size(); ++c) {
        if (inside(area, m.columns[c].middle)) {
            shellColumns.push_back(int(c));
        }
    }
    std::vector<Strip> strips;
    addShellStrips(m, area, fractures, strips);
    addLedgeStrips(m, area, shellColumns, strips);
    std::vector<std::vector<Seed>> falls(strips.size());
    addFalls(m, pieces, strips, falls);
    for (size_t s = 0; s < strips.size(); ++s) {
        auto map = stripMap(m, core, strips[s], falls[s]);
        if (!map.columns.empty()) {
            (strips[s].onRock ? block->ledges : shell->strips).push_back(std::move(map));
        }
        addLoose(m, core, strips[s], pieces, fractures, *block, kept);
    }
    fractures.emit(core, *block, kept);
    if (!block->loose.empty()) {
        auto& d = block->looseDrawn;
        d = {1e9, -1e9, 1e9, -1e9};
        for (const auto& t : block->loose) {
            for (const auto& v : t.corners) {
                const double drawn = double(v.y) + m.walkFrontM - m.rise * v.depthM;
                d = {std::min(d[0], double(v.x)), std::max(d[1], double(v.x)), std::min(d[2], drawn),
                     std::max(d[3], drawn)};
            }
        }
        for (const auto& t : block->gone) { // (higher than the pieces behind it)
            for (const auto& p : t.corners) {
                d[3] = std::max(d[3], double(p[1]) + m.walkFrontM - m.rise * t.depthM);
            }
        }
    }
    if (!block->faces.empty() || !block->ledges.empty() || !block->loose.empty()) {
        kept.rock = std::move(block);
    }
    if (!shell->strips.empty()) {
        kept.shell = std::move(shell);
    }
    return kept;
}
} // namespace prkos::terrainContact
