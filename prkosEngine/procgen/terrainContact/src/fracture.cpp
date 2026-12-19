// Rock broken to pieces (fracture.hpp).
#include "fracture.hpp"

#include "facets.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>

namespace prkos::terrainContact {
namespace {
using terrain::contact::Loose;
using terrain::contact::LooseTriangle;
using terrain::core::lerp;
using terrain::core::smoothstep;
using terrain::visual::mix32;
namespace jsm = terrain::jsm;

/// The large cells, metres: along the rock's plates and across them.
constexpr double cellLongM = 1.10, cellWideM = .66;
/// The size of a piece (the root of its area) at a joint and at the edge of the zone.
constexpr double smallestM = .17, largestM = .60;
constexpr int mostSplits = 7;
/// How far the plates lie from the rock's ribs (as the painter turns them).
constexpr double plateTurn = .6;
/// What stands in front of nothing: a piece never comes nearer than this to the face it broke from.
constexpr double behindFaceM = .004;
/// How far the middle of a piece stands out, as a share of its size from there to its edge.
constexpr double peakShare = .06;
/// How deep the gaps between the pieces are.
constexpr double grooveM = .045;

double areaOf(const std::vector<WorldPoint>& ring) {
    double twice = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    return std::abs(twice) / 2;
}
WorldPoint middleOf(const std::vector<WorldPoint>& ring) { // of its area
    double twice = 0;
    WorldPoint sum{};
    const WorldPoint o = ring[0];
    for (size_t k = 1; k + 1 < ring.size(); ++k) {
        const WorldPoint a = ring[k] - o, b = ring[k + 1] - o;
        const double t = a.x * b.y - b.x * a.y;
        twice += t;
        sum = sum + (a + b) * (t / 3);
    }
    return std::abs(twice) > 1e-12 ? o + sum * (1 / twice) : o;
}
/// The part of a convex ring on the side of a line its normal points away from.
std::vector<WorldPoint> clipped(const std::vector<WorldPoint>& ring, WorldPoint at, WorldPoint normal) {
    std::vector<WorldPoint> out;
    for (size_t k = 0; k < ring.size(); ++k) {
        const WorldPoint a = ring[k], b = ring[(k + 1) % ring.size()];
        const double da = dot(a - at, normal), db = dot(b - at, normal);
        if (da <= 0) {
            out.push_back(a);
        }
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
            out.push_back(a + (b - a) * (da / (da - db)));
        }
    }
    return out;
}
/// How far a ring is from a splinter: its area by its perimeter's square.
double compact(const std::vector<WorldPoint>& ring) {
    double round = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        round += length(ring[(k + 1) % ring.size()] - ring[k]);
    }
    return areaOf(ring) / (round * round);
}
/// How much of the sky the rock sees this far behind the face.
double openAt(double behindM) {
    return 1 - .60 * smoothstep(.04, .65, behindM);
}
} // namespace

Fracture::Fracture(const Model& model, int faceIndex, std::span<const std::uint32_t> pieces)
    : m(model), face(model.faces[size_t(faceIndex)]) {
    const double turn = m.input->scene->ribAngle * plateTurn * jsm::PI / 180;
    along = {jsm::cos(turn), jsm::sin(turn)};
    const auto mark = [](const Piece& p) {
        return std::pair{std::floor((p.a.x + p.b.x) * 5), std::floor((p.a.y + p.b.y) * 5)};
    };
    for (const auto k : pieces) {
        const auto& p = m.pieces[k];
        if (p.breakM > 0 && (p.before < 0 || mark(m.pieces[size_t(p.before)]) != mark(p))) {
            joints.push_back(&p);
        }
    }
}

Fracture::Near Fracture::nearest(WorldPoint p) const {
    Near best;
    for (const auto* j : joints) {
        const WorldPoint q = (j->a + j->b) * .5 - p;
        const double d = dot(q, q);
        if (d < best.distanceM) {
            best = {j, d};
        }
    }
    best.distanceM = best.piece ? std::sqrt(best.distanceM) : 1e9;
    return best;
}

WorldPoint Fracture::seedOf(int i, int j) const {
    return {i + .12 + .76 * m.traces.cell(i, j, 134), j + .12 + .76 * m.traces.cell(i, j, 135)};
}
std::pair<int, int> Fracture::cellAt(WorldPoint p) const {
    const WorldPoint q{(p.x * along.x + p.y * along.y) / cellLongM,
                       (-p.x * along.y + p.y * along.x) / cellWideM};
    const int i0 = int(std::floor(q.x)), j0 = int(std::floor(q.y));
    std::pair<int, int> best{i0, j0};
    double nearestD = 1e9;
    for (int j = j0 - 2; j <= j0 + 2; ++j) {
        for (int i = i0 - 2; i <= i0 + 2; ++i) {
            const WorldPoint d = seedOf(i, j) - q;
            if (dot(d, d) < nearestD) {
                nearestD = dot(d, d);
                best = {i, j};
            }
        }
    }
    return best;
}

const Fracture::Cell& Fracture::cell(int i, int j) {
    const auto [found, fresh] = cells.try_emplace({i, j});
    if (fresh) {
        const WorldPoint seed = seedOf(i, j);
        std::vector<WorldPoint> outline{{seed.x - 2, seed.y - 2},
                                        {seed.x + 2, seed.y - 2},
                                        {seed.x + 2, seed.y + 2},
                                        {seed.x - 2, seed.y + 2}};
        for (int dj = -2; dj <= 2; ++dj) {
            for (int di = -2; di <= 2; ++di) {
                if (di || dj) {
                    const WorldPoint other = seedOf(i + di, j + dj);
                    outline = clipped(outline, (seed + other) * .5, other - seed);
                }
            }
        }
        for (auto& p : outline) { // from the lattice into the level
            const double u = p.x * cellLongM, v = p.y * cellWideM;
            p = {u * along.x - v * along.y, u * along.y + v * along.x};
        }
        const auto id = mix32(mix32(std::uint32_t(i) ^ 0x51ed270bu) ^ std::uint32_t(j));
        split(found->second, std::move(outline), id, 0);
    }
    return found->second;
}

int Fracture::split(Cell& into, std::vector<WorldPoint> outline, std::uint32_t id, int depth) const {
    const int here = int(into.splits.size());
    into.splits.emplace_back();
    const WorldPoint middle = middleOf(outline);
    // The nearest any of it comes to a joint decides how small its pieces are to be.
    Near near = nearest(middle);
    for (const auto p : outline) {
        if (const Near other = nearest(p); other.distanceM < near.distanceM) {
            near = other;
        }
    }
    bool more = false;
    if (near.piece && near.piece->zoneM > 0 && depth < mostSplits) {
        const double x = near.distanceM / near.piece->zoneM;
        const double size = lerp(smallestM, largestM, smoothstep(0, 1, x)) * (.70 + .80 * U(id, 136)) *
                            lerp(1.5, 1, smoothstep(.10, .55, near.piece->force));
        more = x < 1 && std::sqrt(areaOf(outline)) > size * 1.25;
    }
    if (more) {
        // Across its length, near the middle, at no exact angle.
        WorldPoint longest{1, 0};
        double most = 0;
        for (size_t a = 0; a < outline.size(); ++a) {
            for (size_t b = a + 1; b < outline.size(); ++b) {
                const WorldPoint d = outline[b] - outline[a];
                if (dot(d, d) > most) {
                    most = dot(d, d);
                    longest = d;
                }
            }
        }
        const double l = std::sqrt(most);
        const WorldPoint way = longest * (1 / l), side{-way.y, way.x};
        // Of four ways the one that leaves the least of a splinter.
        WorldPoint at, normal;
        std::vector<WorldPoint> first, second;
        double best = 0;
        for (std::uint32_t k = 0; k < 4; ++k) {
            WorldPoint n = way + side * (.75 * (2 * U(id, 160 + k) - 1));
            n = n * (1 / length(n));
            const WorldPoint p = middle + way * (l * .18 * (2 * U(id, 164 + k) - 1));
            auto a = clipped(outline, p, n), b = clipped(outline, p, n * -1);
            if (a.size() < 3 || b.size() < 3) {
                continue;
            }
            if (const double worst = std::min(compact(a), compact(b)); worst > best) {
                best = worst;
                at = p;
                normal = n;
                first = std::move(a);
                second = std::move(b);
            }
        }
        if (best > 0) {
            const int a = split(into, std::move(first), mix32(id ^ 0x2c1b3c6du), depth + 1);
            const int b = split(into, std::move(second), mix32(id ^ 0x297a2d39u), depth + 1);
            auto& s = into.splits[size_t(here)];
            s.at = at;
            s.normal = normal;
            s.first = a;
            s.second = b;
            return here;
        }
    }
    into.splits[size_t(here)].shard = int(into.shards.size());
    into.shards.push_back(shardOf(std::move(outline), id));
    return here;
}

Shard Fracture::shardOf(std::vector<WorldPoint> outline, std::uint32_t id) const {
    Shard s;
    s.outline = std::move(outline);
    s.middle = middleOf(s.outline);
    s.id = id;
    s.innerM = 1e9;
    double size = 0;
    const size_t n = s.outline.size();
    for (size_t k = 0; k < n; ++k) {
        s.innerM = std::min(s.innerM, distanceToSegment(s.middle, s.outline[k], s.outline[(k + 1) % n]));
        size = std::max(size, length(s.outline[k] - s.middle));
    }
    const Near near = nearest(s.middle);
    if (!near.piece || s.innerM < .012) {
        return s;
    }
    const Piece& p = *near.piece;
    const double d = near.distanceM, x = p.zoneM > 0 ? d / p.zoneM : 1;
    if (x >= 1) {
        return s;
    }
    // Some of it must be rock outside the buildings, all of it clear of what nothing may come near. (Where it
    // runs over the edge of the face the painter ends it there.)
    bool clear = true, rock = false;
    const auto look = [&](WorldPoint q) {
        if (!m.built(q, face.frontM)) {
            rock = rock || face.region.contains(q);
            clear = clear && !m.guard.against(q);
        }
    };
    look(s.middle);
    for (size_t k = 0; k < n; ++k) {
        look(s.outline[k]);
        look((s.outline[k] + s.outline[(k + 1) % n]) * .5);
    }
    if (!clear || !rock) {
        s.state = rock ? Shard::State::Whole : Shard::State::Buried;
        return s;
    }
    s.deepestM = p.breakM;
    const double left = (1 - x) * (.50 + .50 * p.force);
    if (d < p.retreatM * (.80 + .60 * U(id, 139))) {
        s.state = Shard::State::Gone;
        s.behindM =
            p.breakM * (1 - .45 * std::min(1., d / std::max(.10, p.retreatM))) * (.62 + .38 * U(id, 140));
    } else if (U(id, 141) < .30 * p.force * (1 - x)) { // one that fell out further away
        s.state = Shard::State::Gone;
        s.behindM = std::min(p.breakM, .08 + .22 * U(id, 140));
    } else if (left > .02 + .24 * U(id, 142)) {
        s.state = Shard::State::Loosened;
        s.behindM = std::min(p.breakM, .012 + .13 * left * U(id, 140));
    } else {
        return s;
    }
    const double lean = s.state == Shard::State::Gone ? .22 : .06 + .16 * left;
    s.slopeX = lean * (2 * U(id, 143) - 1);
    s.slopeY = lean * (2 * U(id, 144) - 1);
    const double reach = std::abs(s.slopeX) * size + std::abs(s.slopeY) * size;
    s.behindM = std::clamp(s.behindM, behindFaceM + reach, std::max(behindFaceM + reach, p.breakM - reach));
    return s;
}

const Shard& Fracture::at(WorldPoint p) {
    const auto [i, j] = cellAt(p);
    const Cell& c = cell(i, j);
    int k = 0;
    while (c.splits[size_t(k)].shard < 0) {
        const auto& s = c.splits[size_t(k)];
        k = dot(p - s.at, s.normal) <= 0 ? s.first : s.second;
    }
    return c.shards[size_t(c.splits[size_t(k)].shard)];
}

double Fracture::behind(WorldPoint p) {
    if (joints.empty()) {
        return 0;
    }
    const Shard& s = at(p); // (its front stands out a little from its plane)
    return s.broken() ? std::max(0., s.behindAt(p) - s.innerM * peakShare) : 0;
}

void Fracture::emit(const Bounds& core, terrain::contact::Block& block, KeptBlock& kept) {
    if (joints.empty()) {
        return;
    }
    // Every cell whose seed lies in the block.
    double u0 = 1e9, u1 = -1e9, v0 = 1e9, v1 = -1e9;
    for (const WorldPoint p : {WorldPoint{core.left, core.top}, WorldPoint{core.right, core.top},
                               WorldPoint{core.right, core.bottom}, WorldPoint{core.left, core.bottom}}) {
        const double u = (p.x * along.x + p.y * along.y) / cellLongM,
                     v = (-p.x * along.y + p.y * along.x) / cellWideM;
        u0 = std::min(u0, u);
        u1 = std::max(u1, u);
        v0 = std::min(v0, v);
        v1 = std::max(v1, v);
    }
    for (int j = int(std::floor(v0)); j <= int(std::floor(v1)); ++j) {
        for (int i = int(std::floor(u0)); i <= int(std::floor(u1)); ++i) {
            const WorldPoint seed = seedOf(i, j);
            const double u = seed.x * cellLongM, v = seed.y * cellWideM;
            const WorldPoint p{u * along.x - v * along.y, u * along.y + v * along.x};
            if (!inside(core, p) || p.x == core.right || p.y == core.bottom ||
                nearest(p).distanceM > reachBreakM + 1) {
                continue;
            }
            for (const Shard& s : cell(i, j).shards) {
                if (s.broken()) {
                    emit(s, block);
                    ++(s.state == Shard::State::Gone ? kept.hollows : kept.fragments);
                }
            }
        }
    }
}

void Fracture::emit(const Shard& s, terrain::contact::Block& block) {
    const size_t n = s.outline.size();
    const bool gone = s.state == Shard::State::Gone;
    const Loose front = gone ? Loose::Broken : Loose::Fragment;
    const float shade = float(2 * U(s.id, 145) - 1);
    const auto tri = [&](const Point3& a, const Point3& b, const Point3& c, const Normal& towards, Loose kind,
                         double openA, double openB, double openC, const Normal* bend) {
        Normal normal = faceNormal(a, b, c);
        const double area = std::sqrt(dot3(normal, normal)) / 2;
        if (area < smallestTriangleM2) {
            return;
        }
        const bool turned = dot3(normal, towards) < 0;
        for (double& v : normal) {
            v *= (turned ? -1 : 1) / (2 * area);
        }
        if (bend) {
            for (size_t k = 0; k < 3; ++k) {
                normal[k] = .55 * normal[k] + .45 * (*bend)[k];
            }
        }
        block.loose.push_back(
            {{vertexOf(a, normal, openA), vertexOf(turned ? c : b, normal, turned ? openC : openB),
              vertexOf(turned ? b : c, normal, turned ? openB : openC)},
             kind,
             shade});
    };
    // Its front, a little smaller than its outline and with its edges worn off.
    const double gap = std::min(.22 * s.innerM, .004 + .008 * U(s.id, 146)),
                 worn = std::min(.30 * s.innerM, .014 + .022 * U(s.id, 147));
    const double outer = 1 - gap / s.innerM, inner = 1 - (gap + worn) / s.innerM;
    const auto behind = [&](WorldPoint p, double more) {
        return face.frontM + std::max(behindFaceM, s.behindAt(p) + more);
    };
    std::vector<Point3> rim, ridge;
    for (size_t k = 0; k < n; ++k) {
        const WorldPoint out = s.outline[k] - s.middle, o = s.middle + out * outer,
                         i = s.middle + out * inner;
        rim.push_back({o.x, o.y, behind(o, worn)});
        ridge.push_back({i.x, i.y, behind(i, s.innerM * .07 * U(s.id, 150 + std::uint32_t(k)))});
    }
    const WorldPoint peak =
        s.middle + WorldPoint{2 * U(s.id, 148) - 1, 2 * U(s.id, 149) - 1} * (s.innerM * .45);
    const Point3 top{peak.x, peak.y, behind(peak, -s.innerM * peakShare)};
    const Normal plane{s.slopeX, s.slopeY, 1}, up{0, -1, 0}, viewer{0, 0, 1};
    const double open = openAt(s.behindM), deep = std::min(face.backM - .02, face.frontM + s.deepestM + .12);
    for (size_t k = 0; k < n; ++k) {
        const size_t next = (k + 1) % n;
        tri(top, ridge[k], ridge[next], viewer, front, open, open, open, &plane);
        tri(ridge[k], rim[k], rim[next], viewer, front, open, open * .85, open * .85, nullptr);
        tri(ridge[k], rim[next], ridge[next], viewer, front, open, open * .85, open, nullptr);
        block.gone.push_back({face.prism,
                              face.slot,
                              {{{float(s.middle.x), float(s.middle.y)},
                                {float(s.outline[k].x), float(s.outline[k].y)},
                                {float(s.outline[next].x), float(s.outline[next].y)}}},
                              float(face.frontM)});
        // What is seen in the gap round it, and its side where that is seen from above: down to the bottom of
        // the break.
        const WorldPoint a = s.outline[k], b = s.outline[next], edge = b - a;
        const Point3 a0{a.x, a.y, behind(a, worn + grooveM)}, b0{b.x, b.y, behind(b, worn + grooveM)};
        tri({s.middle.x, s.middle.y, behind(s.middle, worn + grooveM)}, a0, b0, viewer, Loose::Broken, .4, .4,
            .4, nullptr);
        WorldPoint out{edge.y, -edge.x};
        out = dot(out, (a + b) * .5 - s.middle) < 0 ? out * -1 : out;
        if (a0.z < deep && b0.z < deep && out.y < -.08 * length(edge)) {
            const Point3 b1{b.x, b.y, deep}, a1{a.x, a.y, deep};
            tri(a0, b0, b1, up, Loose::Broken, open * .8, open * .8, .35, nullptr);
            tri(a0, b1, a1, up, Loose::Broken, open * .8, .35, .35, nullptr);
        }
    }
    // Under it the rock that has stayed ends in an edge of its own.
    for (size_t k = 0; k < n; ++k) {
        const WorldPoint a = s.outline[k], b = s.outline[(k + 1) % n], edge = b - a;
        WorldPoint out{edge.y, -edge.x};
        out = dot(out, (a + b) * .5 - s.middle) < 0 ? out * -1 : out;
        const double l = length(edge);
        if (l < 1e-6 || out.y < .08 * l) {
            continue;
        }
        const int parts = std::max(1, int(std::ceil(l / .08)));
        for (int c = 0; c < parts; ++c) {
            const WorldPoint p = a + edge * (double(c) / parts), q = a + edge * ((c + 1.) / parts),
                             beyond = (p + q) * .5 + out * (.006 / l);
            if (at(beyond).state != Shard::State::Whole || m.built(beyond, face.frontM) ||
                !face.region.contains(beyond)) {
                continue;
            }
            const double front0 = face.frontM, back = std::max(behind(p, worn), behind(q, worn)) + .03;
            const Point3 p0{p.x, p.y, front0}, q0{q.x, q.y, front0}, q1{q.x, q.y, back}, p1{p.x, p.y, back};
            tri(p0, q0, q1, up, Loose::Broken, 1, 1, open * .8, nullptr);
            tri(p0, q1, p1, up, Loose::Broken, 1, open * .8, open * .8, nullptr);
        }
    }
}
} // namespace prkos::terrainContact
