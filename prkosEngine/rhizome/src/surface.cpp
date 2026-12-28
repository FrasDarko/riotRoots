#include "prkos/rhizome/surface.hpp"
#include "prkos/rhizome/walk.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace prkos::rhizome {
namespace {
/// Two ends joined by hand may lie this far apart, metres.
constexpr double joinedM = 1e-3;
/// How far inside a patch a gate is aimed for: past the bend of a border between two gates.
constexpr double insideM = .2;
/// How much a bend turns from one gate round it to the next: seen from one, the next is not hidden by it.
constexpr double turnRad = .7;
/// A gate of a flat patch or a sweep knows the nearest others in so many directions.
constexpr int sectors = 10;

Vec2 wide(const std::array<float, 2>& v) {
    return {v[0], v[1]};
}
std::array<float, 2> narrow(Vec2 v) {
    return {float(v.x), float(v.y)};
}
std::string plain(const std::u16string& text) {
    std::string out;
    for (const char16_t c : text) {
        out += c < 128 ? char(c) : '?';
    }
    return out;
}
struct Hash {
    std::uint64_t value = 14695981039346656037ull;
    void add(std::uint64_t v) {
        for (int k = 0; k < 8; ++k) {
            value = (value ^ (v >> (8 * k) & 255)) * 1099511628211ull;
        }
    }
};
} // namespace

std::string_view nameOf(Role role) {
    constexpr std::array<std::string_view, roleCount> names{
        "front", "floor", "ceiling", "wall", "outside", "rear wall", "window frame", "rib", "joint", "panel"};
    return names[std::size_t(role)];
}
std::string_view nameOf(Closed why) {
    constexpr std::array<std::string_view, closedCount> names{
        "open",        "end",         "glass", "gap", "rock", "not modelled", "invalid surface",
        "portal shut", "contact lost"};
    return names[std::size_t(why)];
}
std::string_view nameOf(PatchKind kind) {
    constexpr std::array<std::string_view, 3> names{"plane", "sweep", "mesh"};
    return names[std::size_t(kind)];
}

std::uint32_t ShapeBuilder::add(PatchKind kind, std::uint32_t data, const Label& label) {
    Patch patch;
    patch.kind = kind;
    patch.role = label.role;
    patch.data = data;
    Hash key;
    for (const char16_t c : label.owner) {
        key.add(c);
    }
    key.add(std::uint64_t(label.role) << 32 | label.part);
    key.add(label.number);
    patch.key = key.value;
    shape_.patches.push_back(patch);
    labels_.push_back(label);
    own_.emplace_back();
    return std::uint32_t(shape_.patches.size() - 1);
}
void ShapeBuilder::problem(std::uint32_t patch, const std::string& what) {
    const auto& label = labels_[patch];
    shape_.report.problems.push_back("patch " + std::to_string(patch) + " (" + plain(label.owner) + ", " +
                                     std::string(nameOf(label.role)) + " " + std::to_string(label.part) +
                                     "/" + std::to_string(label.number) + "): " + what);
}

std::uint32_t ShapeBuilder::plane(const Flat& frame, const std::vector<std::vector<Vec2>>& rings,
                                  const Label& label, Closed closed) {
    Plane plane;
    plane.origin = frame.origin;
    plane.u = frame.u;
    plane.v = frame.v;
    const auto patch = add(PatchKind::Plane, std::uint32_t(shape_.planes.size()), label);
    shape_.planes.push_back(plane);
    for (const auto& ring : rings) {
        for (std::size_t k = 0; k < ring.size(); ++k) {
            Edge edge;
            edge.border.a = narrow(ring[k]);
            edge.border.b = narrow(ring[(k + 1) % ring.size()]);
            edge.border.patch = patch;
            edge.border.closed = closed;
            own_[patch].push_back(edge);
        }
    }
    return patch;
}

std::uint32_t ShapeBuilder::edgeAtLow(const Sweep&, std::uint32_t station) {
    return station;
}
std::uint32_t ShapeBuilder::edgeAtLast(const Sweep& sweep, std::uint32_t knot) {
    return (sweep.tube ? 0 : sweep.steps()) + knot;
}
std::uint32_t ShapeBuilder::edgeAtHigh(const Sweep& sweep, std::uint32_t station) {
    return sweep.steps() + (sweep.ring ? 0 : sweep.lanes()) + sweep.steps() - 1 - station;
}
std::uint32_t ShapeBuilder::edgeAtFirst(const Sweep& sweep, std::uint32_t knot) {
    return (sweep.tube ? 0 : 2 * sweep.steps()) + sweep.lanes() + sweep.lanes() - 1 - knot;
}

std::uint32_t ShapeBuilder::sweep(const SweepPlan& plan, const Label& label) {
    Sweep sweep;
    sweep.station = std::uint32_t(shape_.stations.size());
    sweep.stations = std::uint32_t(plan.stations.size());
    sweep.ring = plan.ring;
    sweep.tube = plan.tube;
    sweep.smooth = plan.smooth;
    // Sweeps with one cross-section share its knots: a level has thousands of roundings and few kinds.
    const auto sameKnot = [](const Knot& p, const Knot& q) {
        return p.a == q.a && p.b == q.b && p.da == q.da && p.db == q.db && p.straight == q.straight;
    };
    const auto known =
        std::search(shape_.knots.begin(), shape_.knots.end(), plan.knots.begin(), plan.knots.end(), sameKnot);
    sweep.knot = std::uint32_t(known - shape_.knots.begin());
    sweep.knots = std::uint32_t(plan.knots.size());
    if (known == shape_.knots.end()) {
        shape_.knots.insert(shape_.knots.end(), plan.knots.begin(), plan.knots.end());
    }
    const auto patch = add(PatchKind::Sweep, std::uint32_t(shape_.sweeps.size()), label);
    double along = 0;
    for (std::size_t k = 0; k < plan.stations.size(); ++k) {
        auto station = plan.stations[k];
        if (k > 0) {
            along += math::length(station.at.wide() - plan.stations[k - 1].at.wide());
        }
        station.along = float(along);
        shape_.stations.push_back(station);
    }
    const auto n = float(sweep.steps()), m = float(sweep.lanes());
    auto& edges = own_[patch]; // all the way round it, each going on where the one before ends
    const auto side = [&](std::array<float, 2> a, std::array<float, 2> b, Closed why) {
        Edge edge;
        edge.border.a = a;
        edge.border.b = b;
        edge.border.patch = patch;
        edge.border.closed = why;
        edges.push_back(edge);
    };
    if (!sweep.tube) {
        for (std::uint32_t k = 0; k < sweep.steps(); ++k) {
            side({float(k), 0}, {float(k + 1), 0}, plan.low);
        }
    }
    if (!sweep.ring) {
        for (std::uint32_t k = 0; k < sweep.lanes(); ++k) {
            side({n, float(k)}, {n, float(k + 1)}, plan.last);
        }
    }
    if (!sweep.tube) {
        for (std::uint32_t k = sweep.steps(); k-- > 0;) {
            side({float(k + 1), m}, {float(k), m}, plan.high);
        }
    }
    if (!sweep.ring) {
        for (std::uint32_t k = sweep.lanes(); k-- > 0;) {
            side({0, float(k + 1)}, {0, float(k)}, plan.first);
        }
    }
    sweep.cuts = std::uint32_t(edges.size());
    shape_.sweeps.push_back(sweep);
    return patch;
}

std::uint32_t ShapeBuilder::mesh(const MeshPlan& plan, const Label& label) {
    Mesh mesh;
    mesh.triangle = std::uint32_t(shape_.triangles.size());
    const auto patch = add(PatchKind::Mesh, std::uint32_t(shape_.meshes.size()), label);
    const auto base = std::uint32_t(shape_.vertices.size());
    mesh.vertex = base;
    mesh.vertices = std::uint32_t(plan.points.size());
    for (const auto p : plan.points) {
        shape_.vertices.push_back(Point3::of(p));
    }
    for (const auto& t : plan.triangles) {
        const auto a = plan.points[t[0]], b = plan.points[t[1]], c = plan.points[t[2]];
        const double area = math::length(math::cross(b - a, c - a)) / 2;
        const double longest = std::max({math::length(b - a), math::length(c - b), math::length(a - c)});
        if (!(area > 1e-5 * longest * longest) || !(longest > 1e-7)) {
            continue; // no surface: its neighbours meet where it was only if they share an edge, checked
                      // below
        }
        Triangle triangle;
        for (int k = 0; k < 3; ++k) {
            triangle.corner[std::size_t(k)] = base + t[std::size_t(k)];
        }
        shape_.triangles.push_back(triangle);
        ++mesh.triangles;
    }
    // Who lies across each edge: the triangle that runs along it the other way.
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, std::uint32_t>> runs;
    bool broken = false;
    for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
        const auto& corner = shape_.triangles[mesh.triangle + t].corner;
        for (std::uint32_t k = 0; k < 3; ++k) {
            broken =
                !runs.emplace(std::pair{corner[k], corner[(k + 1) % 3]}, std::pair{t, k}).second || broken;
        }
    }
    std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> rim; // by the corner an edge starts in
    for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
        auto& triangle = shape_.triangles[mesh.triangle + t];
        for (std::uint32_t k = 0; k < 3; ++k) {
            const auto other = runs.find({triangle.corner[(k + 1) % 3], triangle.corner[k]});
            if (other != runs.end()) {
                triangle.next[k] = other->second.first;
            } else {
                triangle.next[k] = Triangle::border;
                broken = !rim.emplace(triangle.corner[k], std::pair{t, k}).second || broken;
            }
        }
    }
    // The rim in loops, so that edges in a row follow each other.
    auto& edges = own_[patch];
    while (!rim.empty()) {
        auto at = rim.begin();
        while (at != rim.end()) {
            const auto [t, k] = at->second;
            auto& triangle = shape_.triangles[mesh.triangle + t];
            triangle.next[k] = Triangle::border | std::uint32_t(edges.size());
            Edge edge;
            edge.border.a = {float(t), float(k)};
            edge.border.patch = patch;
            edge.border.closed = broken ? Closed::Invalid : plan.rim;
            edges.push_back(edge);
            rim.erase(at);
            at = rim.find(triangle.corner[(k + 1) % 3]);
        }
    }
    shape_.meshes.push_back(mesh);
    if (broken) {
        problem(patch, "more than two triangles meet along an edge");
    }
    if (mesh.triangles == 0) {
        problem(patch, "no triangle with an extent");
    }
    return patch;
}

void ShapeBuilder::cut(std::uint32_t patch, const std::vector<Vec2>& ring, Closed why) {
    for (std::size_t k = 0; k < ring.size(); ++k) {
        Edge edge;
        edge.border.a = narrow(ring[k]);
        edge.border.b = narrow(ring[(k + 1) % ring.size()]);
        edge.border.patch = patch;
        edge.border.closed = why;
        edge.border.cut = true;
        own_[patch].push_back(edge);
    }
}
void ShapeBuilder::pane(const std::vector<Vec2>& ring, double z) {
    shape_.panes.push_back({std::uint32_t(shape_.panePoints.size()), std::uint32_t(ring.size()), float(z)});
    for (const auto p : ring) {
        shape_.panePoints.push_back(narrow(p));
    }
}

std::uint32_t ShapeBuilder::edges(std::uint32_t patch) const {
    return std::uint32_t(own_[patch].size());
}
bool ShapeBuilder::joined(std::uint32_t patch, std::uint32_t edge) const {
    return own_[patch][edge].twinPatch != none;
}
std::array<Vec3, 2> ShapeBuilder::ends(std::uint32_t patch, std::uint32_t edge) const {
    const auto& border = own_[patch][edge].border;
    return {cornerOf(shape_, border, false), cornerOf(shape_, border, true)};
}
const Sweep& ShapeBuilder::sweepOf(std::uint32_t patch) const {
    return shape_.sweeps[shape_.patches[patch].data];
}
void ShapeBuilder::report(std::string problem) {
    shape_.report.problems.push_back(std::move(problem));
}
double ShapeBuilder::gapBetween(const Border& a, const Border& b) const {
    return std::max(math::length(cornerOf(shape_, a, false) - cornerOf(shape_, b, true)),
                    math::length(cornerOf(shape_, a, true) - cornerOf(shape_, b, false)));
}
bool ShapeBuilder::join(std::uint32_t patchA, std::uint32_t edgeA, std::uint32_t patchB,
                        std::uint32_t edgeB) {
    if (edgeA >= own_[patchA].size() || edgeB >= own_[patchB].size()) {
        problem(patchA, "joined at an edge there is not");
        return false;
    }
    auto &a = own_[patchA][edgeA], &b = own_[patchB][edgeB];
    const double gap = gapBetween(a.border, b.border);
    if (gap > joinedM || a.twinPatch != none || b.twinPatch != none) {
        a.border.closed = b.border.closed = Closed::Invalid;
        problem(patchA, a.twinPatch != none || b.twinPatch != none
                            ? "an edge joined twice, to patch " + std::to_string(patchB)
                            : "edge " + std::to_string(edgeA) + " lies " + std::to_string(gap * 1000) +
                                  " mm from edge " + std::to_string(edgeB) + " of patch " +
                                  std::to_string(patchB));
        return false;
    }
    worstGap_ = std::max(worstGap_, gap);
    a.twinPatch = patchB;
    a.twinEdge = edgeB;
    b.twinPatch = patchA;
    b.twinEdge = edgeA;
    return true;
}
void ShapeBuilder::close(std::uint32_t patch, std::uint32_t edge, Closed why) {
    if (edge < own_[patch].size() && own_[patch][edge].twinPatch == none) {
        own_[patch][edge].border.closed = why;
    }
}

void ShapeBuilder::joinCoincident(double toleranceM, std::span<const std::uint32_t> patches) {
    struct Loose {
        std::uint32_t patch, edge;
        Vec3 a, b;
    };
    std::vector<Loose> loose;
    for (std::uint32_t n = 0; n < (patches.empty() ? own_.size() : patches.size()); ++n) {
        const auto p = patches.empty() ? n : patches[n];
        for (std::uint32_t e = 0; e < own_[p].size(); ++e) {
            const auto& edge = own_[p][e];
            if (edge.twinPatch == none && !edge.border.cut) {
                loose.push_back(
                    {p, e, cornerOf(shape_, edge.border, false), cornerOf(shape_, edge.border, true)});
            }
        }
    }
    // Edges by the cell their middle lies in; what coincides lies in the same or in one beside it.
    const double cell = 4 * toleranceM;
    const auto cellOf = [&](double v) { return std::int64_t(std::floor(v / cell)); };
    const auto keyOf = [](std::int64_t x, std::int64_t y, std::int64_t z) {
        Hash hash;
        hash.add(std::uint64_t(x));
        hash.add(std::uint64_t(y));
        hash.add(std::uint64_t(z));
        return hash.value;
    };
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells;
    for (std::uint32_t k = 0; k < loose.size(); ++k) {
        const auto m = (loose[k].a + loose[k].b) * .5;
        cells[keyOf(cellOf(m.x), cellOf(m.y), cellOf(m.z))].push_back(k);
    }
    const auto near = [&](Vec3 p, Vec3 q) { return math::length(p - q) <= toleranceM; };
    for (std::uint32_t k = 0; k < loose.size(); ++k) {
        const auto& one = loose[k];
        if (own_[one.patch][one.edge].twinPatch != none) {
            continue;
        }
        const auto m = (one.a + one.b) * .5;
        std::vector<std::uint32_t> facing;
        bool alike = false;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    const auto found =
                        cells.find(keyOf(cellOf(m.x) + dx, cellOf(m.y) + dy, cellOf(m.z) + dz));
                    if (found == cells.end()) {
                        continue;
                    }
                    for (const auto other : found->second) {
                        if (other == k) {
                            continue;
                        }
                        const auto& two = loose[other];
                        if (near(one.a, two.b) && near(one.b, two.a)) {
                            facing.push_back(other);
                        } else if (near(one.a, two.a) && near(one.b, two.b)) {
                            alike = true;
                        }
                    }
                }
            }
        }
        if (facing.size() == 1 && !alike) {
            join(one.patch, one.edge, loose[facing[0]].patch, loose[facing[0]].edge);
        } else if (!facing.empty() || alike) {
            own_[one.patch][one.edge].border.closed = Closed::Invalid;
            problem(one.patch, "edge " + std::to_string(one.edge) +
                                   (alike ? " runs the same way as another" : " meets more than one other"));
        }
    }
}

void ShapeBuilder::indexPlanes() {
    for (const auto& patch : shape_.patches) {
        if (patch.kind != PatchKind::Plane) {
            continue;
        }
        auto& plane = shape_.planes[patch.data];
        const auto edges = std::span(shape_.borders).subspan(patch.border, patch.borders);
        float left = 1e30f, right = -1e30f, low = 1e30f, high = -1e30f;
        for (const auto& e : edges) {
            left = std::min({left, e.a[0], e.b[0]});
            right = std::max({right, e.a[0], e.b[0]});
            low = std::min({low, e.a[1], e.b[1]});
            high = std::max({high, e.a[1], e.b[1]});
        }
        if (edges.empty()) {
            left = right = low = high = 0;
        }
        plane.left = left;
        plane.low = low;
        const double area = std::max(1e-4, double(right - left) * (high - low));
        plane.cell =
            float(std::clamp(std::sqrt(area / double(std::max<std::size_t>(edges.size(), 4))), .12, 4.));
        plane.columns = std::uint32_t((right - left) / plane.cell) + 1;
        plane.rows = std::uint32_t((high - low) / plane.cell) + 1;
        plane.bins = std::uint32_t(shape_.bins.size());
        std::vector<std::vector<std::uint32_t>> cells(std::size_t(plane.columns) * plane.rows);
        const float slack = 1e-3f * plane.cell + 1e-5f * std::max(right - left, high - low);
        for (std::uint32_t k = 0; k < edges.size(); ++k) {
            const auto a = wide(edges[k].a), b = wide(edges[k].b);
            const auto cellAt = [&](double v, float from, std::uint32_t most) {
                return std::uint32_t(std::clamp(int((v - from) / plane.cell), 0, int(most) - 1));
            };
            const auto x0 = cellAt(std::min(a.x, b.x) - slack, left, plane.columns),
                       x1 = cellAt(std::max(a.x, b.x) + slack, left, plane.columns),
                       y0 = cellAt(std::min(a.y, b.y) - slack, low, plane.rows),
                       y1 = cellAt(std::max(a.y, b.y) + slack, low, plane.rows);
            const auto e = b - a;
            const double reach = (std::abs(e.x) + std::abs(e.y)) * (plane.cell / 2 + slack);
            for (auto y = y0; y <= y1; ++y) {
                for (auto x = x0; x <= x1; ++x) {
                    const Vec2 middle{left + (x + .5) * plane.cell, low + (y + .5) * plane.cell};
                    if (std::abs(math::cross(e, middle - a)) <= reach) { // the line passes through the cell
                        cells[std::size_t(y) * plane.columns + x].push_back(k);
                    }
                }
            }
        }
        for (const auto& cell : cells) {
            shape_.bins.push_back(std::uint32_t(shape_.binEdges.size()));
            shape_.binEdges.insert(shape_.binEdges.end(), cell.begin(), cell.end());
        }
        shape_.bins.push_back(std::uint32_t(shape_.binEdges.size()));
    }
}

void ShapeBuilder::findPortals(double gateM) {
    auto& borders = shape_.borders;
    // Whether edge f goes on where edge e ends, on the same patch.
    const auto follows = [&](std::uint32_t e, std::uint32_t f) {
        const auto& patch = shape_.patches[borders[e].patch];
        if (f >= patch.border + patch.borders || borders[f].patch != borders[e].patch) {
            return false;
        }
        if (patch.kind != PatchKind::Mesh) {
            return borders[e].b == borders[f].a;
        }
        return math::length(cornerOf(shape_, borders[e], true) - cornerOf(shape_, borders[f], false)) < 1e-9;
    };
    std::vector<std::vector<std::uint32_t>> gatesOf(shape_.patches.size());
    for (std::uint32_t first = 0; first < borders.size(); ++first) {
        if (borders[first].twin == none || borders[first].portal != none) {
            continue;
        }
        const auto id = std::uint32_t(shape_.portals.size());
        std::vector<std::uint32_t> run;
        std::vector<double> lengths;
        double length = 0;
        for (auto e = first;;) {
            borders[e].portal = borders[borders[e].twin].portal = id;
            run.push_back(e);
            lengths.push_back(
                math::length(cornerOf(shape_, borders[e], true) - cornerOf(shape_, borders[e], false)));
            length += lengths.back();
            const auto f = e + 1;
            if (f >= borders.size() || !follows(e, f) || borders[f].twin == none ||
                borders[f].portal != none ||
                borders[borders[f].twin].patch != borders[borders[e].twin].patch ||
                !follows(borders[f].twin, borders[e].twin)) {
                break;
            }
            e = f;
        }
        Portal portal;
        portal.patch[0] = borders[first].patch;
        portal.patch[1] = borders[borders[first].twin].patch;
        portal.lengthM = float(length);
        const int count = std::max(1, int(std::lround(length / gateM)));
        std::size_t at = 0;
        double before = 0;
        for (int k = 0; k < count; ++k) {
            const double wanted = length * (k + .5) / count;
            while (at + 1 < run.size() && before + lengths[at] < wanted) {
                before += lengths[at++];
            }
            Gate gate;
            gate.portal = id;
            gate.border[0] = run[at];
            gate.border[1] = borders[run[at]].twin;
            gate.share = float(lengths[at] > 0 ? std::clamp((wanted - before) / lengths[at], 0., 1.) : .5);
            bool open = true;
            for (int side = 0; side < 2; ++side) {
                std::uint32_t cursor{};
                Vec2 uv{};
                const double share = side == 0 ? gate.share : 1 - gate.share;
                placeOn(shape_, gate.border[side], share, cursor, uv);
                const auto& border = borders[gate.border[side]];
                const auto& patch = shape_.patches[border.patch];
                const auto here = evaluate(shape_, border.patch, cursor, uv);
                if (side == 0) {
                    gate.at = Point3::of(here.at);
                }
                if (patch.kind == PatchKind::Plane) {
                    // Straight in from the edge, as far as there is room.
                    const auto e = wide(border.b) - wide(border.a);
                    const double l = std::max(math::length(e), 1e-9);
                    const Vec2 in{-e.y / l, e.x / l};
                    const Vec2 from = uv + in * 1e-3;
                    double reach = insideM;
                    while (reach > .02 && !clearWay(shape_, border.patch, from, uv + in * (2 * reach))) {
                        reach *= .6;
                    }
                    uv = uv + in * reach;
                    gate.insideM[side] = float(reach);
                    open &= contains(shape_, border.patch, uv);
                }
                gate.inside[side] = narrow(uv);
            }
            if (k == count / 2) {
                portal.middle = gate.at;
            }
            if (!open) {
                continue; // something that is cut out of the patch covers it there
            }
            const auto g = std::uint32_t(shape_.gates.size());
            shape_.gates.push_back(gate);
            gatesOf[portal.patch[0]].push_back(g);
            if (portal.patch[1] != portal.patch[0]) {
                gatesOf[portal.patch[1]].push_back(g);
            }
        }
        shape_.portals.push_back(portal);
    }
    findTurns(gatesOf);
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        shape_.patches[p].gate = std::uint32_t(shape_.patchGates.size());
        shape_.patches[p].gates = std::uint32_t(gatesOf[p].size());
        shape_.patchGates.insert(shape_.patchGates.end(), gatesOf[p].begin(), gatesOf[p].end());
    }
}

void ShapeBuilder::findTurns(std::vector<std::vector<std::uint32_t>>& gatesOf) {
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        const auto& patch = shape_.patches[p];
        if (patch.kind == PatchKind::Mesh) {
            continue;
        }
        const auto end = patch.border + patch.borders;
        for (auto first = patch.border; first < end;) {
            // One ring after the other. Of a sweep only what is cut out of it: its own sides are straight.
            auto last = first;
            while (last + 1 < end && shape_.borders[last].b == shape_.borders[last + 1].a &&
                   shape_.borders[last].b != shape_.borders[first].a) {
                ++last;
            }
            const auto n = last - first + 1;
            const auto begin = std::exchange(first, last + 1);
            const bool cut = shape_.borders[begin].cut;
            if (n < 3 || (patch.kind == PatchKind::Sweep && !cut)) {
                continue;
            }
            // In metres, about: a sweep is taken as flat round every corner.
            const auto corner = [&](std::uint32_t k) { return wide(shape_.borders[begin + k % n].a); };
            const auto sizeAt = [&](Vec2 uv) {
                const auto here = evaluate(shape_, p, 0, uv);
                return patch.kind == PatchKind::Plane
                           ? Vec2{1, 1}
                           : Vec2{math::length(here.du), std::max(math::length(here.dv), 1e-6)};
            };
            const auto way = [&](std::uint32_t k) {
                const auto d = corner(k + 1) - corner(k), size = sizeAt(corner(k));
                return Vec2{d.x * size.x, d.y * size.y};
            };
            double area = 0;
            for (std::uint32_t k = 0; k < n; ++k) {
                area += math::cross(corner(k), corner(k + 1));
            }
            // Which way a corner turns that one has to go round: the patch lies on the left of its edges, and
            // outside of what is cut out of it.
            const double round = cut && area > 0 ? 1 : -1;
            const auto turnAt = [&](std::uint32_t k) {
                const auto a = way(k + n - 1), b = way(k);
                return round * std::atan2(math::cross(a, b), math::dot(a, b));
            };
            // A bend of many short edges gets a gate for about every so much it turns, a corner one.
            double turned = 0;
            for (std::uint32_t k = 0; k < n; ++k) {
                const double turn = turnAt(k);
                turned = std::max(0., turned + turn);
                if (turned < turnRad || turn <= 0) {
                    continue;
                }
                turned = 0;
                const auto a = way(k + n - 1), b = way(k);
                const auto along =
                    a * (1 / std::max(math::length(a), 1e-9)) + b * (1 / std::max(math::length(b), 1e-9));
                const double l = std::max(math::length(along), 1e-9);
                const auto at = corner(k), size = sizeAt(at);
                const auto out = Vec2{along.y / l, -along.x / l} * round;
                const Vec2 step{out.x / size.x, out.y / size.y};
                double reach = insideM;
                const auto place = [&] { return at + step * reach; };
                while (reach > .02 && (!contains(shape_, p, place()) ||
                                       !clearWay(shape_, p, at + step * 1e-3, at + step * (1.5 * reach)))) {
                    reach *= .6;
                }
                if (reach <= .02) {
                    continue;
                }
                Gate gate;
                gate.border[0] = gate.border[1] = begin + k;
                gate.at = Point3::of(evaluate(shape_, p, 0, place()).at);
                gate.inside[0] = gate.inside[1] = narrow(place());
                gatesOf[p].push_back(std::uint32_t(shape_.gates.size()));
                shape_.gates.push_back(gate);
            }
        }
    }
}

void ShapeBuilder::findRegions() {
    std::vector<std::uint32_t> root(shape_.patches.size());
    std::iota(root.begin(), root.end(), 0u);
    const auto find = [&](std::uint32_t p) {
        while (root[p] != p) {
            p = root[p] = root[root[p]];
        }
        return p;
    };
    for (const auto& portal : shape_.portals) {
        const auto &a = labels_[portal.patch[0]], &b = labels_[portal.patch[1]];
        if (a.role == b.role && a.part == b.part && a.owner == b.owner) {
            const auto x = find(portal.patch[0]), y = find(portal.patch[1]);
            root[std::max(x, y)] = std::min(x, y);
        }
    }
    std::vector<std::uint32_t> number(shape_.patches.size(), none);
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        const auto r = find(p);
        if (number[r] == none) {
            number[r] = std::uint32_t(shape_.regions.size());
            shape_.regions.push_back({labels_[p].owner, labels_[p].role, labels_[p].part, 0});
        }
        shape_.patches[p].region = number[r];
        ++shape_.regions[number[r]].patches;
    }
}

void ShapeBuilder::findFolds() {
    // The section of a sweep turns by its normals from knot to knot; stretches that turn the same way far
    // enough are one corner. What closes round itself has none.
    constexpr double corner = std::numbers::pi / 6, turning = .02;
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        if (shape_.patches[p].kind != PatchKind::Sweep) {
            continue;
        }
        auto& sweep = shape_.sweeps[shape_.patches[p].data];
        sweep.crease = std::uint32_t(shape_.creases.size());
        if (sweep.tube) {
            continue;
        }
        const double u = sweep.steps() / 2 + .5;
        double sum = 0;
        float from = 0;
        const auto finishAt = [&](float to) {
            if (std::abs(sum) > corner) {
                shape_.creases.push_back({from, to, sum > 0});
                ++sweep.creases;
            }
            sum = 0;
        };
        for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
            // Within a lane that curves, and from it into the next.
            for (const double step : {0., .5}) {
                const auto a = evaluate(shape_, p, 0, {u, j + step + .25});
                const double next = j + step + .75;
                if (next > sweep.lanes()) {
                    break;
                }
                const auto b = evaluate(shape_, p, 0, {u, next});
                if (!a.valid || !b.valid) {
                    continue;
                }
                const double turn = std::acos(std::clamp(math::dot(a.normal, b.normal), -1., 1.)) *
                                    (math::dot(b.at - a.at, a.normal) > 0 ? 1 : -1);
                if (std::abs(turn) < turning || (sum != 0 && (turn > 0) != (sum > 0))) {
                    finishAt(float(j + step + .25));
                }
                if (std::abs(turn) >= turning) {
                    if (sum == 0) {
                        from = float(j + step + .25);
                    }
                    sum += turn;
                }
            }
        }
        finishAt(float(sweep.lanes()));
    }
    // A portal: what lies a little way in on either side.
    constexpr double asideM = .2;
    const auto beside = [&](std::uint32_t border, double share) {
        const auto& edge = shape_.borders[border];
        const auto& patch = shape_.patches[edge.patch];
        std::uint32_t cursor{};
        Vec2 uv{};
        placeOn(shape_, border, share, cursor, uv);
        const auto start = evaluate(shape_, edge.patch, cursor, uv);
        if (patch.kind == PatchKind::Mesh) {
            return evaluate(shape_, edge.patch, cursor, {1. / 3, 1. / 3});
        }
        const auto e = wide(edge.b) - wide(edge.a);
        const Vec2 in = Vec2{-e.y, e.x} * (1 / std::max(math::length(e), 1e-9));
        if (patch.kind == PatchKind::Plane) {
            return evaluate(shape_, edge.patch, 0, uv + in * asideM);
        }
        const auto& sweep = shape_.sweeps[patch.data];
        auto here = start;
        for (double way = .25; way < 64; way += .25) {
            const auto to = uv + in * way;
            if (to.x < 0 || to.y < 0 || to.x > sweep.steps() || to.y > sweep.lanes()) {
                break;
            }
            here = evaluate(shape_, edge.patch, 0, to);
            if (math::length(here.at - start.at) >= asideM) {
                break;
            }
        }
        return here;
    };
    for (const auto& gate : shape_.gates) {
        if (gate.portal == none) {
            continue;
        }
        auto& portal = shape_.portals[gate.portal];
        if (portal.fold != 0) {
            continue;
        }
        const auto a = beside(gate.border[0], gate.share), b = beside(gate.border[1], 1 - gate.share);
        const auto d = b.at - a.at;
        const double rise =
            (math::dot(d, a.normal) - math::dot(d, b.normal)) / std::max(math::length(d), 1e-9);
        portal.fold = std::int8_t(rise > .25 ? 1 : rise < -.25 ? -1 : 0);
    }
}

void ShapeBuilder::findWays() {
    std::vector<std::vector<Way>> ways(shape_.gates.size());
    const auto connect = [&](std::uint32_t a, std::uint32_t b, std::uint32_t patch, double length) {
        for (auto [from, to] : {std::pair{a, b}, std::pair{b, a}}) {
            const auto same = std::ranges::find_if(ways[from], [&](const Way& w) { return w.to == to; });
            if (same == ways[from].end()) {
                ways[from].push_back({to, patch, float(length)});
            } else if (length < same->lengthM) {
                *same = {to, patch, float(length)};
            }
        }
    };
    struct Place {
        std::uint32_t gate, cursor;
        Vec2 uv, flat; ///< `flat`: about where it lies when the patch is rolled out, metres.
    };
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        const auto& patch = shape_.patches[p];
        std::vector<Place> places;
        for (std::uint32_t k = 0; k < patch.gates; ++k) {
            const auto g = shape_.patchGates[patch.gate + k];
            const auto& gate = shape_.gates[g];
            const int side = shape_.borders[gate.border[0]].patch == p ? 0 : 1;
            Place place{g, 0, wide(gate.inside[side]), {}};
            if (patch.kind == PatchKind::Mesh) {
                Vec2 unused;
                placeOn(shape_, gate.border[side], side == 0 ? gate.share : 1 - gate.share, place.cursor,
                        unused);
            } else if (patch.kind == PatchKind::Plane) {
                place.flat = place.uv;
            } else {
                const Vec2 origin{0, 0};
                const double x = lengthBetween(shape_, p, 0, {place.uv.x, 0}, 0, origin),
                             y = lengthBetween(shape_, p, 0, {place.uv.x, place.uv.y}, 0, {place.uv.x, 0});
                place.flat = {x, y};
            }
            places.push_back(place);
        }
        if (patch.kind == PatchKind::Mesh) {
            for (std::size_t a = 0; a < places.size(); ++a) {
                for (std::size_t b = a + 1; b < places.size(); ++b) {
                    connect(places[a].gate, places[b].gate, p,
                            lengthBetween(shape_, p, places[a].cursor, places[a].uv, places[b].cursor,
                                          places[b].uv));
                }
            }
            continue;
        }
        // In every direction the nearest that can be seen: what lies further is reached through it.
        std::vector<std::pair<double, std::size_t>> others;
        for (std::size_t a = 0; a < places.size(); ++a) {
            others.clear();
            for (std::size_t b = 0; b < places.size(); ++b) {
                if (a != b) {
                    others.emplace_back(lengthBetween(shape_, p, 0, places[a].uv, 0, places[b].uv), b);
                }
            }
            std::ranges::sort(others);
            std::array<bool, sectors> taken{};
            int left = sectors;
            for (const auto& [length, b] : others) {
                const auto d = places[b].flat - places[a].flat;
                const double turn = std::atan2(d.y, d.x) / (2 * std::numbers::pi) + .5;
                auto& sector = taken[std::size_t(std::clamp(int(turn * sectors), 0, sectors - 1))];
                if (sector || !clearWay(shape_, p, places[a].uv, places[b].uv)) {
                    continue;
                }
                sector = true;
                connect(places[a].gate, places[b].gate, p, std::max(length, 1e-4));
                if (--left == 0) {
                    break;
                }
            }
        }
    }
    for (const auto& list : ways) {
        shape_.firstWay.push_back(std::uint32_t(shape_.ways.size()));
        shape_.ways.insert(shape_.ways.end(), list.begin(), list.end());
    }
    shape_.firstWay.push_back(std::uint32_t(shape_.ways.size()));
}

std::optional<Vec2> ShapeBuilder::crossingIn(const Patch& patch) const {
    const auto& plane = shape_.planes[patch.data];
    for (auto bin = plane.bins; bin < plane.bins + plane.columns * plane.rows; ++bin) {
        const auto edges =
            std::span(shape_.binEdges).subspan(shape_.bins[bin], shape_.bins[bin + 1] - shape_.bins[bin]);
        for (std::size_t i = 0; i < edges.size(); ++i) {
            for (std::size_t j = i + 1; j < edges.size(); ++j) {
                const auto &one = shape_.borders[patch.border + edges[i]],
                           &two = shape_.borders[patch.border + edges[j]];
                if (one.twin == none || two.twin == none || one.a == two.b || one.b == two.a) {
                    continue;
                }
                const auto a = wide(one.a), b = wide(one.b), c = wide(two.a), d = wide(two.b);
                const auto side = [](Vec2 p, Vec2 q, Vec2 r) { return math::cross(q - p, r - p); };
                if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) {
                    return a;
                }
            }
        }
    }
    return {};
}

void ShapeBuilder::check() {
    for (std::uint32_t p = 0; p < shape_.patches.size(); ++p) {
        auto& patch = shape_.patches[p];
        Vec3 low{1e30, 1e30, 1e30}, high{-1e30, -1e30, -1e30};
        const auto cover = [&](Vec3 at) {
            low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
            high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
        };
        int flat = 0;
        if (patch.kind == PatchKind::Plane) {
            for (std::uint32_t k = 0; k < patch.borders; ++k) {
                cover(cornerOf(shape_, shape_.borders[patch.border + k], false));
            }
            if (const auto twice = crossingIn(patch)) {
                problem(p, "its outline crosses itself at " + std::to_string(twice->x) + ", " +
                               std::to_string(twice->y));
            }
        } else if (patch.kind == PatchKind::Sweep) {
            const auto& sweep = shape_.sweeps[patch.data];
            for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
                for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                    for (const double s : {0., .5}) {
                        const auto here = evaluate(shape_, p, 0, {i + s, j + s});
                        cover(here.at);
                        flat += s > 0 && !here.valid;
                    }
                    cover(evaluate(shape_, p, 0, {i + 1., j + 1.}).at);
                    cover(evaluate(shape_, p, 0, {i + 1., double(j)}).at);
                    cover(evaluate(shape_, p, 0, {double(i), j + 1.}).at);
                }
            }
        } else {
            const auto& mesh = shape_.meshes[patch.data];
            for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
                for (const auto c : shape_.triangles[mesh.triangle + t].corner) {
                    cover(shape_.vertices[c].wide());
                }
            }
        }
        if (flat > 0) {
            problem(p, std::to_string(flat) + " places without an extent");
        }
        if (!(high.x >= low.x)) {
            low = high = {};
            problem(p, "nothing in it");
        }
        // A little slack: a box must hold a place computed from it.
        const Vec3 slack{1e-4, 1e-4, 1e-4};
        patch.low = Point3::of(low - slack);
        patch.high = Point3::of(high + slack);
    }
}

std::shared_ptr<const Shape> ShapeBuilder::finish(double gateM) {
    // The edges in a row, their twins by number.
    std::uint32_t total = 0;
    for (std::uint32_t p = 0; p < own_.size(); ++p) {
        shape_.patches[p].border = total;
        shape_.patches[p].borders = std::uint32_t(own_[p].size());
        total += std::uint32_t(own_[p].size());
    }
    shape_.borders.reserve(total);
    for (const auto& edges : own_) {
        for (const auto& edge : edges) {
            auto border = edge.border;
            if (edge.twinPatch != none) {
                border.twin = shape_.patches[edge.twinPatch].border + edge.twinEdge;
                border.closed = Closed::Open;
                ++shape_.report.pairs;
            }
            shape_.borders.push_back(border);
        }
    }
    shape_.report.pairs /= 2;
    shape_.report.worstGapM = worstGap_;
    indexPlanes();
    findPortals(gateM);
    findRegions();
    findFolds();
    findWays();
    check();
    const auto fit = [&](auto& list) {
        list.shrink_to_fit();
        shape_.report.bytes += list.capacity() * sizeof(list[0]);
    };
    fit(shape_.patches);
    fit(shape_.borders);
    fit(shape_.planes);
    fit(shape_.bins);
    fit(shape_.binEdges);
    fit(shape_.sweeps);
    fit(shape_.stations);
    fit(shape_.knots);
    fit(shape_.creases);
    fit(shape_.meshes);
    fit(shape_.vertices);
    fit(shape_.triangles);
    fit(shape_.regions);
    fit(shape_.portals);
    fit(shape_.gates);
    fit(shape_.patchGates);
    fit(shape_.firstWay);
    fit(shape_.ways);
    fit(shape_.panes);
    fit(shape_.panePoints);
    own_.clear();
    labels_.clear();
    return std::make_shared<const Shape>(std::move(shape_));
}
} // namespace prkos::rhizome
