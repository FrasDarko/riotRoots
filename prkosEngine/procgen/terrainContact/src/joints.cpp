// Where the buildings meet the rock (model.hpp): the faces of the rock and the envelope of the buildings in
// one space, the joints between them by kind, and how far the rock's edge breaks back along each.
#include "model.hpp"

#include "prkos/geometry/perspective.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/parallel.hpp"

#include <algorithm>
#include <map>

namespace prkos::terrainContact {
namespace {
namespace scene = terrain::scene;

/// How far outside the edge of the envelope the rock must be for the two to meet, metres.
constexpr double contactM = .010;
constexpr double closeM = .004;
/// How far inside it the shell is looked for.
constexpr double shellM = .030;
/// How far round an open mouth its rim reaches, metres: the thickness of the shell and a little more.
constexpr double rimM = .60;
/// What is left of the rock behind a break at the joint, metres, and the share of its thickness a break may
/// go into it.
constexpr double breakShare = .5, breakClearM = .05;
constexpr double smallestBreakM = .025, rampM = .08;

bool walkKind(int kind) {
    return kind == scene::KIND.CAP || kind == scene::KIND.CAP_LOW;
}

struct Frame {
    double originX, originY, down, units;
    WorldPoint at(double x, double y) const { // a point of a prism's outline, where it lies in the level
        return {originX + x / units, originY + y / units - down};
    }
};
std::vector<Ring> placed(const terrain::Rings& rings, const Frame& frame) {
    std::vector<Ring> out;
    for (const auto& r : rings) {
        Ring ring;
        for (size_t k = 0; k + 1 < r.size(); k += 2) {
            ring.push_back(frame.at(r[k], r[k + 1]));
        }
        out.push_back(std::move(ring));
    }
    return out;
}
std::uint64_t keyOf(const std::vector<Ring>& rings) {
    Hash hash;
    for (const auto& ring : rings) {
        hash << ring.size();
        for (const auto p : ring) {
            hash << p;
        }
    }
    return hash.value();
}

/// The faces of the rock that may meet a building inside `around`, no deeper than `deepestM`.
void addRock(Model& m, const Bounds& around, double deepestM) {
    const auto& S = *m.input->scene;
    const double units = terrain::visual::unitsPerMetre;
    for (const auto& prism : S.prisms) {
        const double front = (prism.z - m.input->frontZ) / units, back = front + prism.depth / units;
        if (front >= deepestM || back <= 0 || prism.depth <= 0) {
            continue;
        }
        const double down = m.walkFrontM - m.rise * front;
        const Frame frame{m.originXM, m.originYM, down, units};
        const auto add = [&](int slot, const terrain::Rings& rings, double depthM) {
            auto outline = placed(rings, frame);
            FlatFace face{prism.id, slot, walkKind(prism.kind), depthM, back, down, {}, 0};
            face.key = (Hash{} << prism.id << slot << prism.kind << depthM << back << keyOf(outline)).value();
            face.region = Region(outline, Fill::EvenOdd);
            if (!face.region.empty() && overlap(face.region.bounds(), around)) {
                m.faces.push_back(std::move(face));
            }
        };
        add(0, prism.front, front);
        int slot = 0;
        for (const auto& floor : prism.floors) {
            ++slot;
            const double depthM = front + floor.depth / units;
            if (depthM < deepestM && depthM < back) {
                add(slot, floor.rings, depthM);
            }
        }
        for (const auto& wall : prism.walls) {
            const auto ring = placed({wall.ring}, frame).front();
            const size_t n = ring.size();
            const auto up = [&](size_t k) { return outwardOf(ring[k], ring[(k + 1) % n]).y < -.05; };
            for (size_t k = 0; n >= 3 && k < n; ++k) {
                if (!up(k) || up((k + n - 1) % n)) {
                    continue;
                }
                Ledge ledge;
                ledge.prism = prism.id;
                ledge.walk = walkKind(prism.kind);
                ledge.fromM = front + wall.from / units;
                ledge.toM = std::min(back, front + wall.to / units);
                ledge.outlineDown = down;
                ledge.points.push_back(ring[k]);
                ledge.box = {ring[k].x, ring[k].x, ring[k].y, ring[k].y};
                for (size_t e = k; up(e % n) && e < k + n; ++e) {
                    const auto p = ring[(e + 1) % n];
                    ledge.points.push_back(p);
                    ledge.box = {std::min(ledge.box.left, p.x), std::max(ledge.box.right, p.x),
                                 std::min(ledge.box.top, p.y), std::max(ledge.box.bottom, p.y)};
                }
                if (prism.shear) {
                    const auto& [xa, ka, xb, kb] = *prism.shear;
                    ledge.shear = {frame.at(xa, 0).x, ka / units, frame.at(xb, 0).x, kb / units};
                    ledge.shearFromM = front;
                    ledge.shearToM = back;
                }
                if (ledge.toM > ledge.fromM && overlap(ledge.box, around)) {
                    Hash hash;
                    hash << ledge.prism << ledge.walk << ledge.fromM << ledge.toM << ledge.shearFromM
                         << ledge.shearToM << keyOf({ledge.points});
                    for (const double s : ledge.shear) {
                        hash << s;
                    }
                    ledge.key = hash.value();
                    m.ledges.push_back(std::move(ledge));
                }
            }
        }
    }
}

/// The envelope of the buildings, its outer edge in short columns and what kind of joint each would be.
void addShells(Model& m) {
    struct Part {
        int building;
        const buildings::CutPart* cut;
    };
    std::vector<Part> parts;
    std::vector<double> depths;
    const auto buildings = m.input->buildings;
    for (size_t b = 0; b < buildings.size(); ++b) {
        for (const auto& cut : buildings[b].cut) {
            parts.push_back({int(b), &cut});
            depths.push_back(cut.depthM);
        }
    }
    std::ranges::sort(depths);
    depths.erase(std::ranges::unique(depths, [](double a, double b) { return b - a < 1e-6; }).begin(),
                 depths.end());
    std::map<int, Region> solids;
    for (const auto& part : parts) {
        if (!solids.contains(part.building)) {
            std::vector<Ring> rings;
            for (const auto& ring : buildings[size_t(part.building)].section) {
                rings.push_back(ring.ring);
            }
            if (rings.empty()) {
                m.skipped.push_back("building " + std::to_string(part.building) +
                                    " has no final section: its joints are left as they are");
            }
            solids.emplace(part.building, Region(rings, Fill::NonZero));
        }
    }
    double from = 0;
    for (const double to : depths) {
        std::vector<geometry::LabelledRing> region;
        for (size_t p = 0; p < parts.size(); ++p) {
            for (const auto& ring : parts[p].cut->rings) {
                if (parts[p].cut->depthM > to - 1e-6 && ring.size() >= 3) {
                    region.push_back(geometry::labelled(ring, std::uint32_t(p)));
                }
            }
        }
        const auto envelope = geometry::combine(region, {}, geometry::BooleanOp::Union);
        Shell shell{from, to, {}};
        std::vector<Ring> rings;
        for (const auto& r : envelope) {
            rings.push_back(r.ring);
        }
        shell.region = Region(rings, Fill::NonZero);
        const int index = int(m.shells.size());
        std::vector<WorldPoint> mouths;
        const size_t firstOfShell = m.columns.size();
        for (const auto& r : envelope) {
            const int first = int(m.columns.size());
            for (size_t k = 0; k < r.ring.size(); ++k) {
                const WorldPoint a = r.ring[k], b = r.ring[(k + 1) % r.ring.size()];
                const double l = length(b - a);
                if (l < 1e-9) {
                    continue;
                }
                const auto& part = parts[r.labels[k]];
                const int n = std::max(1, int(std::ceil(l / stepM - 1e-9)));
                const WorldPoint outward = outwardOf(a, b);
                for (int c = 0; c < n; ++c) {
                    ShellColumn column;
                    column.a = c == 0 ? a : a + (b - a) * (double(c) / n);
                    column.b = c + 1 == n ? b : a + (b - a) * (double(c + 1) / n);
                    column.middle = (column.a + column.b) * .5;
                    column.outward = outward;
                    column.building = part.building;
                    column.shell = index;
                    column.joint = part.cut->of == buildings::CutOf::Platform ? Joint::Platform
                                   : outward.y > .6                           ? Joint::Foundation
                                   : outward.y < -.45                         ? Joint::Roof
                                                                              : Joint::Side;
                    column.solid = solids.at(part.building).contains(column.middle - outward * shellM);
                    if (!column.solid) {
                        mouths.push_back(column.middle);
                    }
                    const int at = int(m.columns.size());
                    column.before = at - 1;
                    column.after = at + 1;
                    m.columns.push_back(std::move(column));
                }
            }
            if (int(m.columns.size()) > first) {
                m.columns[size_t(first)].before = int(m.columns.size()) - 1;
                m.columns.back().after = first;
            }
        }
        for (size_t c = firstOfShell; c < m.columns.size(); ++c) {
            auto& column = m.columns[c];
            if (column.joint != Joint::Platform && column.solid &&
                std::ranges::any_of(mouths, [&](WorldPoint p) {
                    return std::abs(p.x - column.middle.x) < rimM && length(p - column.middle) < rimM;
                })) {
                column.joint = Joint::Portal;
            }
        }
        m.shells.push_back(std::move(shell));
        from = to;
    }
}

/// What lies against the shell, column by column.
void cover(Model& m, int threads) {
    terrain::parallelRanges(
        int(m.columns.size()), 256,
        [&](int begin, int end) {
            for (int c = begin; c < end; ++c) {
                auto& column = m.columns[size_t(c)];
                const auto& shell = m.shells[size_t(column.shell)];
                // (asked twice: the tip of a corner may lie against it lower than contactM)
                const WorldPoint outside = column.middle + column.outward * contactM,
                                 close = column.middle + column.outward * closeM;
                for (size_t f = 0; f < m.faces.size(); ++f) {
                    const auto& face = m.faces[f];
                    const double lo = std::max(shell.fromM, face.frontM),
                                 hi = std::min(shell.toM, face.backM);
                    if (hi - lo > 1e-6 && (face.region.contains(outside) || face.region.contains(close))) {
                        column.covers.push_back({int(f), lo, hi, -1});
                    }
                }
            }
        },
        threads);
}

/// The joints on the faces of the rock, where no other rock hides them.
void addPieces(Model& m) {
    for (auto& column : m.columns) {
        if (!column.solid) {
            continue; // an opening: the rock was cut there, but no shell touches it
        }
        const double shellFrom = m.shells[size_t(column.shell)].fromM;
        for (auto& c : column.covers) {
            const auto& face = m.faces[size_t(c.face)];
            const double gap = std::max(0., -face.frontM);
            if ((shellFrom > 0 && face.frontM < shellFrom) || gap >= reachM) {
                continue; // its front lies at another envelope, or too far before the buildings
            }
            if (std::ranges::any_of(column.covers, [&](const Cover& o) {
                    const auto& other = m.faces[size_t(o.face)];
                    return other.frontM < face.frontM - 1e-6 && other.backM > face.frontM + 1e-6;
                })) {
                continue; // a seam under other rock
            }
            Piece piece;
            piece.a = column.a;
            piece.b = column.b;
            piece.outward = column.outward;
            piece.depthM = c.fromM;
            piece.gapM = gap;
            piece.joint = column.joint;
            piece.prism = face.prism;
            piece.slot = face.slot;
            piece.face = c.face;
            piece.building = column.building;
            c.piece = int(m.pieces.size());
            m.pieces.push_back(piece);
        }
    }
    const auto same = [&](int column, int face) {
        for (const auto& c : m.columns[size_t(column)].covers) {
            if (c.face == face) {
                return c.piece;
            }
        }
        return -1;
    };
    for (const auto& column : m.columns) {
        for (const auto& c : column.covers) {
            if (c.piece >= 0) {
                m.pieces[size_t(c.piece)].before = same(column.before, c.face);
                m.pieces[size_t(c.piece)].after = same(column.after, c.face);
            }
        }
    }
}

/// The joints of the supports: where the edge of a rock face runs through a rib that goes into the rock
/// behind it.
void addAnchors(Model& m) {
    for (size_t b = 0; b < m.input->buildings.size(); ++b) {
        for (const auto& support : m.input->buildings[b].supports) {
            const Region rib(support.outline, Fill::NonZero);
            if (rib.empty()) {
                continue;
            }
            if (support.surface.empty()) {
                m.skipped.push_back("a support of building " + std::to_string(b) +
                                    " has no surface yet: no traces at its anchors");
                continue;
            }
            const Bounds box = grown(rib.bounds(), .05);
            const auto depthAt = [&](WorldPoint p) {
                double best = .15 * .15, depth = -1;
                for (const auto& v : support.surface) {
                    const double dx = v.x - p.x, dy = v.y - p.y, d = dx * dx + dy * dy;
                    if (d < best) {
                        best = d;
                        depth = v.depth;
                    }
                }
                return depth;
            };
            for (size_t f = 0; f < m.faces.size(); ++f) {
                const auto& face = m.faces[f];
                if (face.slot != 0 || !overlap(face.region.bounds(), box)) {
                    continue;
                }
                for (const auto& [a, e] : face.region.all()) {
                    if (std::max(a.x, e.x) < box.left || std::min(a.x, e.x) > box.right ||
                        std::max(a.y, e.y) < box.top || std::min(a.y, e.y) > box.bottom) {
                        continue;
                    }
                    const int n = std::max(1, int(std::ceil(length(e - a) / stepM)));
                    for (int c = 0; c < n; ++c) {
                        const WorldPoint p = a + (e - a) * (double(c) / n), q = a + (e - a) * ((c + 1.) / n),
                                         middle = (p + q) * .5;
                        if (!rib.contains(middle)) {
                            continue;
                        }
                        const double depth = depthAt(middle);
                        if (depth < face.frontM - contactM || depth > face.backM || m.built(middle, depth)) {
                            continue;
                        }
                        Piece piece;
                        piece.a = p;
                        piece.b = q;
                        const WorldPoint out = outwardOf(p, q);
                        piece.outward = face.region.contains(middle + out * .005) ? out : out * -1;
                        piece.depthM = std::max(depth, face.frontM);
                        piece.gapM = piece.depthM - face.frontM;
                        piece.joint = Joint::Anchor;
                        piece.prism = face.prism;
                        piece.slot = face.slot;
                        piece.face = int(f);
                        piece.building = int(b);
                        if (piece.gapM < .18) {
                            m.pieces.push_back(piece);
                        }
                    }
                }
            }
        }
    }
}

Point3 placeOf(const Piece& p) {
    return {(p.a.x + p.b.x) / 2, (p.a.y + p.b.y) / 2, p.depthM};
}
bool traced(const Piece& p) {
    return std::max({p.amounts.excavation, p.amounts.erosion, p.amounts.minerals}) > .1;
}
/// The joint a piece belongs to from its first piece to its last; a closed one from where the gate is
/// narrowest.
std::vector<int> wholeJoint(const Model& m, int k) {
    int first = k;
    while (m.pieces[size_t(first)].before >= 0 && m.pieces[size_t(first)].before != k) {
        first = m.pieces[size_t(first)].before;
    }
    std::vector<int> out;
    for (int at = first; at >= 0 && (out.empty() || at != first); at = m.pieces[size_t(at)].after) {
        out.push_back(at);
    }
    if (m.pieces[size_t(first)].before >= 0) {
        const auto gate = [&](int at) { return m.traces.gate(placeOf(m.pieces[size_t(at)])); };
        std::ranges::rotate(out, std::ranges::min_element(out, {}, gate));
    }
    return out;
}
/// The gate leaves gaps along a joint by itself. The rare long one it would leave traced from end to end gets
/// one where the gate is narrowest, away from its ends; no other joint is touched.
void openGaps(Model& m) {
    constexpr double shutM = .10, openM = .35, endM = .8;
    std::vector<std::uint8_t> seen(m.pieces.size(), 0);
    for (size_t k = 0; k < m.pieces.size(); ++k) {
        if (seen[k] || m.pieces[k].joint == Joint::Anchor) {
            continue;
        }
        const auto joint = wholeJoint(m, int(k));
        std::vector<double> at; // how far along it the middle of each piece lies
        double whole = 0;
        bool unbroken = true;
        for (const int p : joint) {
            const auto& piece = m.pieces[size_t(p)];
            seen[size_t(p)] = 1;
            unbroken = unbroken && traced(piece);
            const double l = length(piece.b - piece.a);
            at.push_back(whole + l / 2);
            whole += l;
        }
        if (!unbroken || whole <= longJointM) {
            continue;
        }
        const bool closed = m.pieces[size_t(joint.front())].before >= 0;
        size_t best = 0;
        double narrowest = 2;
        for (size_t i = 0; i < joint.size(); ++i) {
            const double gate = m.traces.gate(placeOf(m.pieces[size_t(joint[i])]));
            if (gate < narrowest && (closed || (at[i] >= endM && at[i] <= whole - endM))) {
                narrowest = gate;
                best = i;
            }
        }
        for (size_t i = 0; i < joint.size(); ++i) {
            const double d = std::abs(at[i] - at[best]);
            auto& p = m.pieces[size_t(joint[i])];
            p.open = terrain::core::smoothstep(shutM, openM, closed ? std::min(d, whole - d) : d);
            p.amounts = {p.amounts.excavation * p.open, p.amounts.erosion * p.open,
                         p.amounts.minerals * p.open};
        }
    }
}

/// How much is left on each joint, and how far the rock breaks back from it.
void breakBack(Model& m, int threads) {
    const size_t n = m.pieces.size();
    std::vector<double> limit(n, 0.), raw(n, 0.);
    std::vector<int> why(n, -1);
    const auto middle = [](const Piece& p) { return (p.a + p.b) * .5; };
    terrain::parallelRanges(
        int(n), 64,
        [&](int begin, int end) {
            for (int k = begin; k < end; ++k) {
                auto& piece = m.pieces[size_t(k)];
                const auto& face = m.faces[size_t(piece.face)];
                const WorldPoint at = middle(piece);
                const double edge = face.region.edgeDistance(at + piece.outward * contactM, .65);
                const auto rock = geologyAt(*m.input->scene, at.x, at.y + face.outlineDown, edge);
                piece.amounts = m.traces.at({at.x, at.y, piece.depthM}, rock, piece.gapM, piece.joint);
            }
        },
        threads);
    openGaps(m);
    terrain::parallelRanges(
        int(n), 64,
        [&](int begin, int end) {
            for (int k = begin; k < end; ++k) {
                const auto& piece = m.pieces[size_t(k)];
                const auto& face = m.faces[size_t(piece.face)];
                const WorldPoint at = middle(piece);
                if (face.walk || piece.gapM > 0 || weightsOf(piece.joint).edgeM <= 0) {
                    why[size_t(k)] = int(Rejection::Kind);
                    continue;
                }
                // How much rock there is going away from the joint: to its other edge, an opening or another
                // building.
                double thick = 0;
                for (double s = .0125; s <= 1; s += .0125) {
                    const WorldPoint q = at + piece.outward * s;
                    if (!face.region.contains(q) || m.built(q, face.frontM)) {
                        break;
                    }
                    thick = s;
                }
                limit[size_t(k)] = retreatLimit(piece.joint, thick);
                if (limit[size_t(k)] < smallestBreakM) {
                    why[size_t(k)] = int(Rejection::Thin);
                    continue;
                }
                raw[size_t(k)] =
                    m.traces.retreat({at.x, at.y, piece.depthM}, piece.amounts, limit[size_t(k)]);
            }
        },
        threads);
    const auto neighbour = [&](const std::vector<double>& of, int k) { return k < 0 ? 0. : of[size_t(k)]; };
    std::vector<double> smooth(n, 0.);
    for (size_t k = 0; k < n; ++k) {
        const auto& piece = m.pieces[k];
        double r = std::min(limit[k], .25 * neighbour(raw, piece.before) + .5 * raw[k] +
                                          .25 * neighbour(raw, piece.after));
        if (r < smallestBreakM) {
            if (why[k] < 0) {
                why[k] = int(Rejection::Small);
            }
            continue;
        }
        // Nothing of the break may lie where something must stay: half as far, four times, then none.
        const Rejection* against = nullptr;
        for (int halved = 0; halved <= 4; ++halved, r /= 2) {
            against = nullptr;
            for (const double share : {0., .5, 1.}) {
                against = against ? against : m.guard.against(middle(piece) + piece.outward * (r * share));
            }
            if (!against) {
                break;
            }
        }
        if (against || r < smallestBreakM) {
            why[k] = int(against ? *against : Rejection::Small);
            continue;
        }
        smooth[k] = r;
    }
    // A break runs out into the whole edge over at least rampM.
    const auto toWhole = [&](size_t k) {
        double nearest = rampM;
        for (const bool forward : {false, true}) {
            double way = 0;
            int at = int(k);
            while (way < nearest) {
                const auto& here = m.pieces[size_t(at)];
                const int next = forward ? here.after : here.before;
                way += length(here.b - here.a) / 2;
                if (next < 0 || smooth[size_t(next)] == 0) {
                    nearest = std::min(nearest, way);
                    break;
                }
                way += length(m.pieces[size_t(next)].b - m.pieces[size_t(next)].a) / 2;
                at = next;
                if (at == int(k)) {
                    break;
                }
            }
        }
        return nearest;
    };
    for (size_t k = 0; k < n; ++k) {
        auto& piece = m.pieces[k];
        if (smooth[k] > 0) {
            const auto& face = m.faces[size_t(piece.face)];
            const WorldPoint at = middle(piece);
            piece.retreatM = smooth[k] * toWhole(k) / rampM;
            const double steep =
                terrain::core::lerp(.70, 1.25, m.traces.noise({at.x, at.y, piece.depthM}, .18, 118));
            piece.breakM =
                std::min({piece.retreatM * steep, (face.backM - face.frontM) * breakShare,
                          std::max(0., m.shellAt(piece.depthM)->toM - piece.depthM - breakClearM)});
            ++m.stats.breaks;
        } else if (why[k] >= 0) {
            ++m.stats.rejected[size_t(why[k])];
        }
    }
}

/// The lengths of the joints, and where their traces run on without a gap.
void measure(Model& m) {
    auto& s = m.stats;
    s.pieces = m.pieces.size();
    std::vector<std::uint8_t> seen(m.pieces.size(), 0);
    const auto size = [&](int k) { return length(m.pieces[size_t(k)].b - m.pieces[size_t(k)].a); };
    for (size_t k = 0; k < m.pieces.size(); ++k) {
        s.jointM += size(int(k));
        s.jointByKind[size_t(m.pieces[k].joint)] += size(int(k));
        if (seen[k] || m.pieces[k].joint == Joint::Anchor) {
            continue;
        }
        double whole = 0, run = 0, longest = 0;
        for (const int at : wholeJoint(m, int(k))) {
            seen[size_t(at)] = 1;
            whole += size(at);
            run = traced(m.pieces[size_t(at)]) ? run + size(at) : 0;
            longest = std::max(longest, run);
        }
        if (whole > longJointM) {
            ++s.longJoints;
            s.unbrokenJoints += longest >= whole - 1e-6;
        }
        s.longestTraceM = std::max(s.longestTraceM, longest);
    }
}
} // namespace

double Ledge::lean(double x, double z) const {
    if (shearToM <= shearFromM) {
        return 0;
    }
    const auto& [xa, ka, xb, kb] = shear;
    const double t = xb > xa ? std::clamp((x - xa) / (xb - xa), 0., 1.) : 0.;
    return (ka + (kb - ka) * t) * (z - shearFromM) / (shearToM - shearFromM);
}

void Guard::build(std::span<const Path> walks, std::span<const buildings::Building> buildings) {
    for (const auto& walk : walks) {
        for (size_t k = 0; k + 1 < walk.points.size(); ++k) {
            lines.push_back({walk.points[k], walk.points[k + 1], .10, Rejection::Walk});
        }
        if (!walk.points.empty()) {
            lines.push_back({walk.points.front(), walk.points.front(), .30, Rejection::Walk});
            lines.push_back({walk.points.back(), walk.points.back(), .30, Rejection::Walk});
        }
    }
    const auto add = [&](const std::vector<Ring>& rings, double margin, Rejection why) {
        Space space{Region(rings, Fill::NonZero), margin, why, keyOf(rings)};
        if (!space.region.empty()) {
            spaces.push_back(std::move(space));
        }
    };
    for (const auto& building : buildings) {
        for (const auto& hollow : building.hollows) {
            add({hollow.box}, .05, Rejection::Passage);
        }
        add(building.tunnelSpace, .05, Rejection::Passage);
        for (const auto& opening : building.openings) {
            if (!opening.opening.closed) {
                const auto& b = opening.box;
                add({{{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}}}, .05,
                    Rejection::Passage);
            }
        }
        for (const auto& support : building.supports) {
            add(support.outline, .15, Rejection::Anchor);
        }
    }
    if (lines.empty()) {
        return;
    }
    Bounds box{lines[0].a.x, lines[0].a.x, lines[0].a.y, lines[0].a.y};
    for (const auto& line : lines) {
        for (const auto p : {line.a, line.b}) {
            box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                   std::max(box.bottom, p.y)};
        }
    }
    box = grown(box, 1);
    left = box.left;
    top = box.top;
    width = int(std::ceil((box.right - box.left) / cellM)) + 1;
    height = int(std::ceil((box.bottom - box.top) / cellM)) + 1;
    cells.resize(size_t(width) * size_t(height));
    for (size_t k = 0; k < lines.size(); ++k) {
        const auto& line = lines[k];
        const double reach = line.marginM + .2; // and the size of what may lie there
        for (int j = int((std::min(line.a.y, line.b.y) - reach - top) / cellM);
             j <= int((std::max(line.a.y, line.b.y) + reach - top) / cellM); ++j) {
            for (int i = int((std::min(line.a.x, line.b.x) - reach - left) / cellM);
                 i <= int((std::max(line.a.x, line.b.x) + reach - left) / cellM); ++i) {
                cells[size_t(j) * size_t(width) + size_t(i)].push_back(std::uint32_t(k));
            }
        }
    }
}

const Rejection* Guard::against(WorldPoint p, double size) const {
    for (const auto& space : spaces) {
        const double reach = space.marginM + size;
        if (inside(grown(space.region.bounds(), reach), p) &&
            (space.region.contains(p) || space.region.edgeDistance(p, reach + 1e-9) <= reach)) {
            return &space.why;
        }
    }
    const double i = std::floor((p.x - left) / cellM), j = std::floor((p.y - top) / cellM);
    if (i >= 0 && j >= 0 && i < width && j < height) {
        for (const auto k : cells[size_t(j) * size_t(width) + size_t(i)]) {
            if (distanceToSegment(p, lines[k].a, lines[k].b) <= lines[k].marginM + size) {
                return &lines[k].why;
            }
        }
    }
    return nullptr;
}

std::vector<Guarded> Guard::outlines() const {
    std::vector<Guarded> out;
    for (const auto& line : lines) {
        out.push_back({line.a, line.b, line.marginM, line.why});
    }
    for (const auto& space : spaces) {
        for (const auto& [a, b] : space.region.all()) {
            out.push_back({a, b, space.marginM, space.why});
        }
    }
    return out;
}

void Guard::hash(Hash& into, const Bounds& box) const {
    for (const auto& line : lines) {
        const Bounds b{std::min(line.a.x, line.b.x), std::max(line.a.x, line.b.x),
                       std::min(line.a.y, line.b.y), std::max(line.a.y, line.b.y)};
        if (overlap(b, box)) {
            into << line.a << line.b << line.marginM;
        }
    }
    for (const auto& space : spaces) {
        if (overlap(space.region.bounds(), box)) {
            into << space.key << space.marginM << space.why;
        }
    }
}

const Shell* Model::shellAt(double depthM) const {
    for (const auto& shell : shells) {
        if (depthM < shell.toM) {
            return &shell;
        }
    }
    return nullptr;
}

bool Piece::operator==(const Piece& o) const {
    return a == o.a && b == o.b && outward == o.outward && depthM == o.depthM && gapM == o.gapM &&
           joint == o.joint && prism == o.prism && slot == o.slot && building == o.building &&
           amounts.excavation == o.amounts.excavation && amounts.erosion == o.amounts.erosion &&
           amounts.minerals == o.amounts.minerals && retreatM == o.retreatM && breakM == o.breakM;
}

Model modelOf(const Input& input, int threads) {
    Model m;
    const auto& scene = *input.scene;
    m.input = &input;
    m.traces = Traces(scene.noiseSeed);
    m.walkFrontM = walkFrontM;
    m.rise = scene.proj.py;
    m.originXM = scene.visual.originM[0];
    m.originYM = scene.visual.originM[1];
    if (scene.visual.version != terrain::ochreVisualVersion) {
        m.skipped.push_back("the rock has the Legacy look, which has no beds to read: no traces");
        return m;
    }
    if (scene.proj.px != 0) {
        m.skipped.push_back("the view looks along x as well, which the buildings do not: no traces");
        return m;
    }
    addShells(m);
    if (m.columns.empty()) {
        return m;
    }
    Bounds around = m.shells.front().region.bounds();
    addRock(m, grown(around, 1), m.shells.back().toM);
    cover(m, threads);
    addPieces(m);
    addAnchors(m);
    m.guard.build(input.walks, input.buildings);
    breakBack(m, threads);
    measure(m);
    Hash fields;
    fields << scene.noiseSeed << m.rise << m.originXM << m.originYM << input.frontZ;
    for (const auto id : scene.visual.surfaceIds) {
        fields << id;
    }
    fields << scene.bedding.key();
    m.fieldsKey = fields.value();
    return m;
}
} // namespace prkos::terrainContact
