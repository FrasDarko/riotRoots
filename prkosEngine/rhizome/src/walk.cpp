#include "prkos/rhizome/walk.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::rhizome {
namespace {
constexpr double far = std::numeric_limits<double>::infinity();
/// A place this far past an edge still counts as on it, metres: what rounding leaves behind.
constexpr double onEdgeM = 1e-6;
/// How far one piece of a line may bend, radians: what is thin asks for shorter pieces than the error alone.
constexpr double mostBend = .35;

Vec2 wide(const std::array<float, 2>& v) {
    return {v[0], v[1]};
}
double sized(const std::array<float, 3>& size, const std::array<double, 3>& share) {
    return size[0] * share[0] + size[1] * share[1] + size[2] * share[2];
}

/// One stretch of a sweep between two stations and two knots: what a move needs to look up only once.
struct Cell {
    const Station *s0, *s1;
    const Knot *k0, *k1;
    bool smooth;

    Cell(const Shape& shape, const Sweep& sweep, std::uint32_t i, std::uint32_t j)
        : s0(&shape.stations[sweep.station + i]),
          s1(&shape.stations[sweep.station + (i + 1 == sweep.stations ? 0 : i + 1)]),
          k0(&shape.knots[sweep.knot + j]), k1(&shape.knots[sweep.knot + (j + 1 == sweep.knots ? 0 : j + 1)]),
          smooth(sweep.smooth && !k0->straight) {}

    void section(double g, std::array<double, 3>& a, std::array<double, 3>& b, std::array<double, 3>& da,
                 std::array<double, 3>& db) const {
        if (!smooth) {
            for (std::size_t c = 0; c < 3; ++c) {
                da[c] = double(k1->a[c]) - k0->a[c];
                db[c] = double(k1->b[c]) - k0->b[c];
                a[c] = k0->a[c] + da[c] * g;
                b[c] = k0->b[c] + db[c] * g;
            }
            return;
        }
        const double g2 = g * g, g3 = g2 * g;
        const double h1 = 3 * g2 - 2 * g3, h0 = 1 - h1, t0 = g3 - 2 * g2 + g, t1 = g3 - g2;
        const double dh = 6 * g - 6 * g2, dt0 = 3 * g2 - 4 * g + 1, dt1 = 3 * g2 - 2 * g;
        for (std::size_t c = 0; c < 3; ++c) {
            a[c] = k0->a[c] * h0 + k1->a[c] * h1 + k0->da[c] * t0 + k1->da[c] * t1;
            b[c] = k0->b[c] * h0 + k1->b[c] * h1 + k0->db[c] * t0 + k1->db[c] * t1;
            da[c] = (double(k1->a[c]) - k0->a[c]) * dh + k0->da[c] * dt0 + k1->da[c] * dt1;
            db[c] = (double(k1->b[c]) - k0->b[c]) * dh + k0->db[c] * dt0 + k1->db[c] * dt1;
        }
    }
    Evaluation at(double f, double g) const {
        std::array<double, 3> a, b, da, db;
        section(g, a, b, da, db);
        const auto q0 =
            s0->at.wide() + s0->across.wide() * sized(s0->size, a) + s0->up.wide() * sized(s0->size, b);
        const auto q1 =
            s1->at.wide() + s1->across.wide() * sized(s1->size, a) + s1->up.wide() * sized(s1->size, b);
        const auto d0 = s0->across.wide() * sized(s0->size, da) + s0->up.wide() * sized(s0->size, db);
        const auto d1 = s1->across.wide() * sized(s1->size, da) + s1->up.wide() * sized(s1->size, db);
        Evaluation out;
        out.at = math::lerp(q0, q1, f);
        out.du = q1 - q0;
        out.dv = math::lerp(d0, d1, f);
        const auto n = math::cross(out.du, out.dv);
        const double l = math::length(n);
        out.valid = l > 1e-12 && l > 1e-6 * math::length(out.du) * math::length(out.dv);
        out.normal = out.valid ? n * (1 / l) : Vec3{};
        return out;
    }
};

void cellOf(double value, std::uint32_t most, std::uint32_t& index, double& share) {
    index = std::uint32_t(std::clamp(std::floor(value), 0., double(most - 1)));
    share = std::clamp(value - index, 0., 1.);
}

/// @return The change of `uv` that moves a place by `d`, of the part of `d` along the surface.
Vec2 pulledBack(const Evaluation& e, Vec3 d) {
    const double uu = math::dot(e.du, e.du), uv = math::dot(e.du, e.dv), vv = math::dot(e.dv, e.dv);
    const double x = math::dot(e.du, d), y = math::dot(e.dv, d), det = uu * vv - uv * uv;
    if (!(det > 0)) {
        return {};
    }
    return {(x * vv - y * uv) / det, (y * uu - x * uv) / det};
}
Vec3 along(Vec3 direction, Vec3 normal) {
    return math::normalized(direction - normal * math::dot(direction, normal));
}
/// @return A direction along a surface with the first normal, turned the shortest way with the normal.
Vec3 turnedWith(Vec3 direction, Vec3 from, Vec3 to) {
    const auto axis = math::cross(from, to);
    const double c = math::dot(from, to);
    if (c < -.999999) {
        return direction;
    }
    const auto turned =
        direction * c + math::cross(axis, direction) + axis * (math::dot(axis, direction) / (1 + c));
    return along(turned, to);
}

struct Exit {
    double t = far;
    std::uint32_t border = none; ///< Counted within the patch.
    double share{};
};
/// The first edge of a flat patch a straight way comes to. @param d Of length 1.
Exit firstExit(const Shape& shape, const Patch& patch, Vec2 from, Vec2 d, double most,
               std::uint32_t entered) {
    const auto& plane = shape.planes[patch.data];
    Exit best;
    const auto test = [&](std::uint32_t k) {
        const auto& border = shape.borders[patch.border + k];
        const auto a = wide(border.a), e = wide(border.b) - a;
        const double turn = math::cross(e, d), l = math::length(e);
        // What leads nowhere stops a move from either side: where such edges cross each other, as rear walls
        // behind doorways have them, there is no getting out between them.
        const bool open = border.twin != none;
        if (l == 0 || patch.border + k == entered || (turn >= 0 && open) || std::abs(turn) < 1e-12 * l) {
            return;
        }
        const double inside = math::cross(e, from - a);
        double t = -inside / turn;
        if (inside < 0 && turn < 0 && inside > -onEdgeM * l) {
            t = 0; // a hair past it, and still going out
        }
        if (!(t >= 0) || t > most || t >= best.t || (turn > 0 && !border.cut && t < onEdgeM)) {
            return;
        }
        const double share = math::dot(from + d * t - a, e) / (l * l);
        if (share * l < -onEdgeM || (share - 1) * l > onEdgeM) {
            return;
        }
        best = {t, k, std::clamp(share, 0., 1.)};
    };
    // From cell to cell of the grid along the way.
    const auto cellAt = [&](double v, float low, std::uint32_t count) {
        return std::clamp(int(std::floor((v - low) / plane.cell)), 0, int(count) - 1);
    };
    int x = cellAt(from.x, plane.left, plane.columns), y = cellAt(from.y, plane.low, plane.rows);
    const int dx = d.x > 0 ? 1 : -1, dy = d.y > 0 ? 1 : -1;
    const auto nextLine = [&](int cell, int step, float low, double at, double speed) {
        return speed == 0 ? far : (low + (cell + (step > 0 ? 1 : 0)) * double(plane.cell) - at) / speed;
    };
    double tx = nextLine(x, dx, plane.left, from.x, d.x), ty = nextLine(y, dy, plane.low, from.y, d.y);
    while (x >= 0 && y >= 0 && x < int(plane.columns) && y < int(plane.rows)) {
        const auto bin = plane.bins + std::uint32_t(y) * plane.columns + std::uint32_t(x);
        for (auto k = shape.bins[bin]; k < shape.bins[bin + 1]; ++k) {
            test(shape.binEdges[k]);
        }
        const double leaves = std::min(tx, ty);
        if (best.t <= leaves || leaves > most) {
            break;
        }
        if (tx < ty) {
            x += dx;
            tx = nextLine(x, dx, plane.left, from.x, d.x);
        } else {
            y += dy;
            ty = nextLine(y, dy, plane.low, from.y, d.y);
        }
    }
    return best;
}

/// How much of the straight way from one `uv` to another is free of a sweep's cuts.
Exit firstCut(const Shape& shape, const Patch& patch, const Sweep& sweep, Vec2 from, Vec2 to) {
    Exit best;
    const auto d = to - from;
    for (auto k = sweep.cuts; k < patch.borders; ++k) {
        const auto& border = shape.borders[patch.border + k];
        const auto a = wide(border.a), e = wide(border.b) - a;
        const double turn = math::cross(e, d);
        if (turn == 0) {
            continue;
        }
        const double t = -math::cross(e, from - a) / turn;
        const double share = math::dot(from + d * t - a, e) / math::dot(e, e);
        if (t > 1e-9 && t <= 1 && t < best.t && share >= -1e-6 && share <= 1 + 1e-6) {
            best = {t, k, std::clamp(share, 0., 1.)};
        }
    }
    return best;
}

/// The way between two places of a sweep in `uv`, the short way round where it runs back into itself.
Vec2 unwrapped(const Sweep& sweep, Vec2 from, Vec2 to) {
    auto d = to - from;
    if (sweep.ring) {
        d.x -= sweep.steps() * std::round(d.x / sweep.steps());
    }
    if (sweep.tube) {
        d.y -= sweep.lanes() * std::round(d.y / sweep.lanes());
    }
    return d;
}
double wrapped(double value, double most) {
    value = std::fmod(value, most);
    return value < 0 ? value + most : value;
}

/// Whether a place lies inside the edges of a patch from `first` on: those round its cuts, or the others.
bool insideEdges(const Shape& shape, const Patch& patch, std::uint32_t first, Vec2 p, bool cuts) {
    bool inside = false;
    for (auto k = first; k < patch.borders; ++k) {
        if (shape.borders[patch.border + k].cut != cuts) {
            continue;
        }
        const auto a = wide(shape.borders[patch.border + k].a), b = wide(shape.borders[patch.border + k].b);
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

std::array<Vec3, 3> cornersOf(const Shape& shape, const Mesh& mesh, std::uint32_t triangle) {
    const auto& c = shape.triangles[mesh.triangle + triangle].corner;
    return {shape.vertices[c[0]].wide(), shape.vertices[c[1]].wide(), shape.vertices[c[2]].wide()};
}
/// Where on edge k of a triangle, as the weights of its second and third corner.
Vec2 onEdge(std::uint32_t k, double share) {
    return k == 0 ? Vec2{share, 0} : k == 1 ? Vec2{1 - share, share} : Vec2{0, 1 - share};
}
/// The nearest place of a triangle, as weights of its second and third corner.
Vec2 nearestOnTriangle(Vec3 a, Vec3 b, Vec3 c, Vec3 p) {
    const auto ab = b - a, ac = c - a, ap = p - a;
    const double d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) {
        return {0, 0};
    }
    const auto bp = p - b;
    const double d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) {
        return {1, 0};
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        return {d1 / (d1 - d3), 0};
    }
    const auto cp = p - c;
    const double d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) {
        return {0, 1};
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        return {0, d2 / (d2 - d6)};
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return {1 - w, w};
    }
    const double all = va + vb + vc;
    return all > 0 ? Vec2{vb / all, vc / all} : Vec2{0, 0};
}
/// Where a ray goes through a triangle, as weights, and how far along it; far when it does not.
double through(Vec3 a, Vec3 b, Vec3 c, Vec3 from, Vec3 d, Vec2& weights, double slack = 1e-6) {
    const auto ab = b - a, ac = c - a, p = math::cross(d, ac);
    const double det = math::dot(ab, p);
    if (std::abs(det) < 1e-14) {
        return far;
    }
    const auto s = from - a, q = math::cross(s, ab);
    weights = {math::dot(s, p) / det, math::dot(d, q) / det};
    if (weights.x < -slack || weights.y < -slack || weights.x + weights.y > 1 + slack) {
        return far;
    }
    return math::dot(ac, q) / det;
}
bool rayMeets(const Point3& low, const Point3& high, Vec3 from, Vec3 d) {
    double t0 = -far, t1 = far;
    for (std::size_t c = 0; c < 3; ++c) {
        const double lo = low.wide()[c], hi = high.wide()[c];
        if (std::abs(d[c]) < 1e-14) {
            if (from[c] < lo || from[c] > hi) {
                return false;
            }
            continue;
        }
        const double a = (lo - from[c]) / d[c], b = (hi - from[c]) / d[c];
        t0 = std::max(t0, std::min(a, b));
        t1 = std::min(t1, std::max(a, b));
    }
    return t0 <= t1;
}
double boxDistance(const Point3& low, const Point3& high, Vec3 p) {
    Vec3 d;
    for (std::size_t c = 0; c < 3; ++c) {
        d[c] = std::max({low.wide()[c] - p[c], 0., p[c] - high.wide()[c]});
    }
    return math::length(d);
}
} // namespace

// Placement ------------------------------------------------------------------------------------------------

Vec3 Placement::turned(Vec3 d) const {
    if (turnRad == 0) {
        return d;
    }
    const double c = std::cos(turnRad), s = std::sin(turnRad);
    return {d.x * c - d.y * s, d.x * s + d.y * c, d.z};
}
Vec3 Placement::unturned(Vec3 d) const {
    if (turnRad == 0) {
        return d;
    }
    const double c = std::cos(turnRad), s = std::sin(turnRad);
    return {d.x * c + d.y * s, d.y * c - d.x * s, d.z};
}
Vec3 Placement::toLevel(Vec3 local) const {
    return at + turned(local);
}
Vec3 Placement::toLocal(Vec3 level) const {
    return unturned(level - at);
}

// Surfaces -------------------------------------------------------------------------------------------------

Instance Surfaces::add(std::shared_ptr<const Shape> shape, const Placement& where) {
    auto free = std::ranges::find_if(slots_, [](const Slot& s) { return !s.shape; });
    if (free == slots_.end()) {
        free = slots_.emplace(slots_.end());
    }
    free->shape = std::move(shape);
    free->where = where;
    ++free->generation;
    free->shut.clear();
    free->loose.clear();
    for (std::uint32_t k = 0; k < free->shape->borders.size(); ++k) {
        const auto& border = free->shape->borders[k];
        if (border.twin == none && border.closed == Closed::End && !border.cut) {
            free->loose.push_back(k);
        }
    }
    const Instance instance{std::uint32_t(free - slots_.begin()), free->generation};
    ++topology_;
    ++revision_;
    findContacts(instance);
    return instance;
}
void Surfaces::remove(Instance instance) {
    if (!valid(instance)) {
        return;
    }
    slots_[instance.index].shape.reset();
    std::erase_if(contacts_, [&](const Contact& c) { return c.a == instance || c.b == instance; });
    ++topology_;
    ++revision_;
}
void Surfaces::move(Instance instance, const Placement& where) {
    if (!valid(instance) || slots_[instance.index].where == where) {
        return;
    }
    slots_[instance.index].where = where;
    ++revision_;
    findContacts(instance);
}
void Surfaces::setOpen(Instance instance, std::uint32_t portal, bool open) {
    if (!valid(instance) || portal >= shape(instance).portals.size() || isOpen(instance, portal) == open) {
        return;
    }
    auto& shut = slots_[instance.index].shut;
    const auto place = std::ranges::lower_bound(shut, portal);
    if (open) {
        shut.erase(place);
    } else {
        shut.insert(place, portal);
    }
    ++topology_;
    ++revision_;
}
bool Surfaces::isOpen(Instance instance, std::uint32_t portal) const {
    return valid(instance) && !std::ranges::binary_search(slots_[instance.index].shut, portal);
}
bool Surfaces::valid(Instance instance) const {
    return instance.index < slots_.size() && slots_[instance.index].shape &&
           slots_[instance.index].generation == instance.generation;
}
const Shape& Surfaces::shape(Instance instance) const {
    return *slots_[instance.index].shape;
}
std::shared_ptr<const Shape> Surfaces::shared(Instance instance) const {
    return valid(instance) ? slots_[instance.index].shape : nullptr;
}
const Placement& Surfaces::placement(Instance instance) const {
    return slots_[instance.index].where;
}
std::vector<Instance> Surfaces::instances() const {
    std::vector<Instance> out;
    for (std::uint32_t k = 0; k < slots_.size(); ++k) {
        if (slots_[k].shape) {
            out.push_back({k, slots_[k].generation});
        }
    }
    return out;
}

void Surfaces::findContacts(Instance moved) {
    // Made when two edges come within the first, lost when they are further apart than the second: one that
    // trembles at the limit neither comes nor goes.
    constexpr double madeM = 8e-4, lostM = 2.4e-3;
    const auto& mine = slots_[moved.index];
    if (mine.loose.empty()) {
        return;
    }
    struct Ends {
        Vec3 a, b;
    };
    const auto endsOf = [&](const Slot& slot, std::uint32_t border) {
        const auto& b = slot.shape->borders[border];
        return Ends{slot.where.toLevel(cornerOf(*slot.shape, b, false)),
                    slot.where.toLevel(cornerOf(*slot.shape, b, true))};
    };
    // Where two edges lie side by side, the one against the other: the stretch of both.
    const auto touch = [](const Ends& p, const Ends& q, double most, Contact& contact) {
        const auto e = p.b - p.a, f = q.b - q.a;
        const double l = math::length(e), m = math::length(f);
        if (l < 1e-6 || m < 1e-6 || math::dot(e, f) > -.999 * l * m) {
            return false;
        }
        const double x = math::dot(q.b - p.a, e) / (l * l), y = math::dot(q.a - p.a, e) / (l * l);
        const double from = std::max(0., std::min(x, y)), to = std::min(1., std::max(x, y));
        if ((to - from) * l < .01) {
            return false;
        }
        const auto onQ = [&](Vec3 at) { return std::clamp(math::dot(at - q.a, f) / (m * m), 0., 1.); };
        const auto p0 = p.a + e * from, p1 = p.a + e * to;
        const double u0 = onQ(p0), u1 = onQ(p1);
        if (math::length(q.a + f * u0 - p0) > most || math::length(q.a + f * u1 - p1) > most) {
            return false;
        }
        contact.fromA = float(from);
        contact.toA = float(to);
        contact.fromB = float(u0);
        contact.toB = float(u1);
        return true;
    };
    bool changed = false;
    for (auto& contact : contacts_) {
        if (contact.a != moved && contact.b != moved) {
            continue;
        }
        Contact now = contact;
        const bool still =
            touch(endsOf(slots_[contact.a.index], contact.borderA),
                  endsOf(slots_[contact.b.index], contact.borderB), contact.touching ? lostM : madeM, now);
        if (still != contact.touching) {
            changed = true;
        }
        if (still) {
            contact = now;
        }
        contact.touching = still;
    }
    for (std::uint32_t k = 0; k < slots_.size(); ++k) {
        const auto& other = slots_[k];
        if (k == moved.index || !other.shape || other.loose.empty()) {
            continue;
        }
        const Instance there{k, other.generation};
        for (const auto one : mine.loose) {
            const auto p = endsOf(mine, one);
            // Seen from the other, where its patches' boxes hold.
            const auto a = other.where.toLocal(p.a), b = other.where.toLocal(p.b);
            for (const auto two : other.loose) {
                const auto& patch = other.shape->patches[other.shape->borders[two].patch];
                const auto low = patch.low.wide(), high = patch.high.wide();
                bool apart = false;
                for (std::size_t c = 0; c < 3; ++c) {
                    apart |= std::max(a[c], b[c]) < low[c] - madeM || std::min(a[c], b[c]) > high[c] + madeM;
                }
                Contact contact{moved, there, one, two, 0, 0, 0, 0, true};
                if (apart || !touch(p, endsOf(other, two), madeM, contact) ||
                    std::ranges::any_of(contacts_, [&](const Contact& c) {
                        return (c.a == moved && c.b == there && c.borderA == one && c.borderB == two) ||
                               (c.b == moved && c.a == there && c.borderB == one && c.borderA == two);
                    })) {
                    continue;
                }
                contacts_.push_back(contact);
                changed = true;
            }
        }
    }
    topology_ += changed;
}

Surfaces::Crossing Surfaces::across(Instance instance, std::uint32_t border, double share) const {
    const auto& slot = slots_[instance.index];
    const auto& edge = slot.shape->borders[border];
    if (edge.twin != none) {
        if (!slot.shut.empty() && std::ranges::binary_search(slot.shut, edge.portal)) {
            return {instance, none, 0, Closed::Shut};
        }
        return {instance, edge.twin, 1 - share, Closed::Open};
    }
    auto why = edge.closed;
    if (why == Closed::End) {
        for (const auto& c : contacts_) {
            const bool first = c.a == instance && c.borderA == border;
            if (!first && !(c.b == instance && c.borderB == border)) {
                continue;
            }
            const double from = first ? c.fromA : c.fromB, to = first ? c.toA : c.toB;
            const double from2 = first ? c.fromB : c.fromA, to2 = first ? c.toB : c.toA;
            if (share < std::min(from, to) - 1e-6 || share > std::max(from, to) + 1e-6) {
                continue;
            }
            if (!c.touching) {
                why = Closed::Parted;
                continue;
            }
            const double k = std::clamp((share - from) / (to - from), 0., 1.);
            return {first ? c.b : c.a, first ? c.borderB : c.borderA, from2 + (to2 - from2) * k,
                    Closed::Open};
        }
    }
    return {instance, none, 0, why};
}

// Places ---------------------------------------------------------------------------------------------------

Evaluation evaluate(const Shape& shape, std::uint32_t patch, std::uint32_t cursor, Vec2 uv) {
    if (patch >= shape.patches.size()) {
        return {};
    }
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Plane) {
        const auto& plane = shape.planes[p.data];
        return {plane.origin + plane.u * uv.x + plane.v * uv.y, math::cross(plane.u, plane.v), plane.u,
                plane.v, true};
    }
    if (p.kind == PatchKind::Sweep) {
        const auto& sweep = shape.sweeps[p.data];
        std::uint32_t i, j;
        double f, g;
        cellOf(sweep.ring ? wrapped(uv.x, sweep.steps()) : uv.x, sweep.steps(), i, f);
        cellOf(sweep.tube ? wrapped(uv.y, sweep.lanes()) : uv.y, sweep.lanes(), j, g);
        return Cell(shape, sweep, i, j).at(f, g);
    }
    const auto& mesh = shape.meshes[p.data];
    if (cursor >= mesh.triangles) {
        return {};
    }
    const auto [a, b, c] = cornersOf(shape, mesh, cursor);
    Evaluation out;
    out.du = b - a;
    out.dv = c - a;
    out.at = a + out.du * uv.x + out.dv * uv.y;
    out.normal = math::normalized(math::cross(out.du, out.dv));
    out.valid = true;
    return out;
}
Evaluation evaluate(const Surfaces& surfaces, const SurfaceRef& ref) {
    return surfaces.valid(ref.instance)
               ? evaluate(surfaces.shape(ref.instance), ref.patch, ref.cursor, ref.uv)
               : Evaluation{};
}
bool contains(const Shape& shape, std::uint32_t patch, Vec2 uv) {
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Plane) {
        return insideEdges(shape, p, 0, uv, false) && !insideEdges(shape, p, 0, uv, true);
    }
    if (p.kind == PatchKind::Mesh) {
        return uv.x >= -1e-9 && uv.y >= -1e-9 && uv.x + uv.y <= 1 + 1e-9;
    }
    const auto& sweep = shape.sweeps[p.data];
    return (sweep.ring || (uv.x >= 0 && uv.x <= sweep.steps())) &&
           (sweep.tube || (uv.y >= 0 && uv.y <= sweep.lanes())) &&
           !insideEdges(shape, p, sweep.cuts, uv, true);
}
bool inCut(const Shape& shape, std::uint32_t patch, Vec2 uv) {
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Mesh) {
        return false;
    }
    const auto first = p.kind == PatchKind::Sweep ? shape.sweeps[p.data].cuts : 0;
    return first < p.borders && insideEdges(shape, p, first, uv, true);
}
Vec3 cornerOf(const Shape& shape, const Border& border, bool end) {
    const auto& patch = shape.patches[border.patch];
    if (patch.kind == PatchKind::Mesh) {
        const auto corners = cornersOf(shape, shape.meshes[patch.data], std::uint32_t(border.a[0]));
        return corners[(std::size_t(border.a[1]) + (end ? 1 : 0)) % 3];
    }
    return evaluate(shape, border.patch, 0, wide(end ? border.b : border.a)).at;
}
void placeOn(const Shape& shape, std::uint32_t border, double share, std::uint32_t& cursor, Vec2& uv) {
    const auto& edge = shape.borders[border];
    cursor = 0;
    if (shape.patches[edge.patch].kind == PatchKind::Mesh) {
        cursor = std::uint32_t(edge.a[0]);
        uv = onEdge(std::uint32_t(edge.a[1]), share);
    } else {
        uv = wide(edge.a) + (wide(edge.b) - wide(edge.a)) * share;
    }
}

bool clearWay(const Shape& shape, std::uint32_t patch, Vec2 from, Vec2 to) {
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Plane) {
        const auto d = to - from;
        const double l = math::length(d);
        return l < 1e-9 || firstExit(shape, p, from, d * (1 / l), l, none).border == none;
    }
    if (p.kind == PatchKind::Sweep) {
        const auto& sweep = shape.sweeps[p.data];
        return sweep.cuts == p.borders ||
               firstCut(shape, p, sweep, from, from + unwrapped(sweep, from, to)).border == none;
    }
    return true;
}
double lengthBetween(const Shape& shape, std::uint32_t patch, std::uint32_t cursorA, Vec2 a,
                     std::uint32_t cursorB, Vec2 b) {
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Plane) {
        return math::length(b - a);
    }
    if (p.kind == PatchKind::Mesh) {
        const auto one = evaluate(shape, patch, cursorA, a), two = evaluate(shape, patch, cursorB, b);
        // Over a curved piece, about as an arc that turns as far as the normal does.
        const double half = std::acos(std::clamp(math::dot(one.normal, two.normal), -1., 1.)) / 2;
        return math::length(two.at - one.at) * (half > 1e-3 ? half / std::sin(half) : 1);
    }
    const auto d = unwrapped(shape.sweeps[p.data], a, b);
    const int count = std::clamp(int(std::ceil(std::abs(d.x)) + 2 * std::ceil(std::abs(d.y))), 1, 32);
    double sum = 0;
    auto last = evaluate(shape, patch, 0, a).at;
    for (int k = 1; k <= count; ++k) {
        const auto next = evaluate(shape, patch, 0, a + d * (double(k) / count)).at;
        sum += math::length(next - last);
        last = next;
    }
    return sum;
}

Projection project(const Shape& shape, std::uint32_t patch, Vec3 point, Vec3 facing) {
    Projection best;
    if (patch >= shape.patches.size()) {
        return best;
    }
    best.distanceM = far;
    const bool faces = facing != Vec3{};
    const auto offer = [&](std::uint32_t cursor, Vec2 uv) {
        const auto here = evaluate(shape, patch, cursor, uv);
        const double distance = math::length(here.at - point);
        if (here.valid && distance < best.distanceM && (!faces || math::dot(here.normal, facing) > 0)) {
            best = {patch, cursor, uv, distance, true};
        }
    };
    const auto& p = shape.patches[patch];
    if (p.kind == PatchKind::Plane) {
        const auto& plane = shape.planes[p.data];
        const Vec2 uv{math::dot(point - plane.origin, plane.u), math::dot(point - plane.origin, plane.v)};
        if (contains(shape, patch, uv)) {
            offer(0, uv);
            return best;
        }
        double nearest = far;
        Vec2 at{};
        for (std::uint32_t k = 0; k < p.borders; ++k) {
            const auto a = wide(shape.borders[p.border + k].a), e = wide(shape.borders[p.border + k].b) - a;
            const double share = std::clamp(math::dot(uv - a, e) / std::max(math::dot(e, e), 1e-18), 0., 1.);
            const auto q = a + e * share;
            if (math::length(q - uv) < nearest) {
                nearest = math::length(q - uv);
                at = q;
            }
        }
        if (nearest < far) {
            offer(0, at);
        }
        return best;
    }
    if (p.kind == PatchKind::Mesh) {
        const auto& mesh = shape.meshes[p.data];
        for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
            const auto [a, b, c] = cornersOf(shape, mesh, t);
            offer(t, nearestOnTriangle(a, b, c, point));
        }
        return best;
    }
    const auto& sweep = shape.sweeps[p.data];
    for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
        for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
            const Cell cell(shape, sweep, i, j);
            const auto a = cell.at(0, 0).at, b = cell.at(1, 0).at, c = cell.at(1, 1).at, d = cell.at(0, 1).at;
            const auto one = nearestOnTriangle(a, b, c, point), two = nearestOnTriangle(a, c, d, point);
            const auto first = a + (b - a) * one.x + (c - a) * one.y,
                       second = a + (c - a) * two.x + (d - a) * two.y;
            Vec2 at = math::length(first - point) <= math::length(second - point)
                          ? Vec2{one.x + one.y, one.y}
                          : Vec2{two.x, two.x + two.y};
            for (int step = 0; step < 4; ++step) { // from the flat piece to the curved one
                const auto here = cell.at(at.x, at.y);
                const auto move = pulledBack(here, point - here.at);
                at = {std::clamp(at.x + move.x, 0., 1.), std::clamp(at.y + move.y, 0., 1.)};
            }
            const Vec2 uv{i + at.x, j + at.y};
            if (sweep.cuts == p.borders || contains(shape, patch, uv)) {
                offer(0, uv);
            }
        }
    }
    return best;
}
Projection projectAny(const Shape& shape, Vec3 point, double reachM, Vec3 facing) {
    Projection best;
    best.distanceM = reachM;
    for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
        if (boxDistance(shape.patches[p].low, shape.patches[p].high, point) > best.distanceM) {
            continue;
        }
        const auto here = project(shape, p, point, facing);
        if (here.found && here.distanceM <= best.distanceM) {
            best = here;
        }
    }
    return best;
}

void pointerRay(Vec2 drawn, double rise, double walkFrontM, Vec3& from, Vec3& direction) {
    from = {drawn.x, drawn.y - walkFrontM, 0};
    direction = {0, rise, 1};
}
Pick pick(const Surfaces& surfaces, Vec3 from, Vec3 direction) {
    Pick best;
    best.along = far;
    for (const auto instance : surfaces.instances()) {
        const auto& shape = surfaces.shape(instance);
        const auto& where = surfaces.placement(instance);
        const auto o = where.toLocal(from), d = where.unturned(direction);
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            const auto& patch = shape.patches[p];
            if (!rayMeets(patch.low, patch.high, o, d)) {
                continue;
            }
            const auto offer = [&](double along, std::uint32_t cursor, Vec2 uv) {
                if (along < best.along && math::dot(evaluate(shape, p, cursor, uv).normal, d) < 0) {
                    best = {{instance, p, cursor, uv}, along, true, false};
                }
            };
            Vec2 weights;
            if (patch.kind == PatchKind::Plane) {
                const auto& plane = shape.planes[patch.data];
                const auto n = math::cross(plane.u, plane.v);
                const double down = math::dot(n, d);
                if (down < 0) {
                    const double along = math::dot(plane.origin - o, n) / down;
                    const auto at = o + d * along - plane.origin;
                    const Vec2 uv{math::dot(at, plane.u), math::dot(at, plane.v)};
                    if (along < best.along && contains(shape, p, uv)) {
                        offer(along, 0, uv);
                    }
                }
            } else if (patch.kind == PatchKind::Mesh) {
                const auto& mesh = shape.meshes[patch.data];
                for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
                    const auto [a, b, c] = cornersOf(shape, mesh, t);
                    const double along = through(a, b, c, o, d, weights);
                    if (along < best.along) {
                        offer(along, t, {std::max(weights.x, 0.), std::max(weights.y, 0.)});
                    }
                }
            } else {
                const auto& sweep = shape.sweeps[patch.data];
                const int pieces = sweep.smooth ? 3 : 1;
                for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
                    for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                        const Cell cell(shape, sweep, i, j);
                        for (int k = 0; k < pieces; ++k) {
                            const double g0 = double(k) / pieces, g1 = double(k + 1) / pieces;
                            const auto a = cell.at(0, g0).at, b = cell.at(1, g0).at, c = cell.at(1, g1).at,
                                       e = cell.at(0, g1).at;
                            double along = through(a, b, c, o, d, weights, 1e-3);
                            Vec2 at{weights.x + weights.y, g0 + (g1 - g0) * weights.y};
                            const double other = through(a, c, e, o, d, weights, 1e-3);
                            if (other < along) {
                                along = other;
                                at = {weights.x, g0 + (g1 - g0) * (weights.x + weights.y)};
                            }
                            if (along == far) {
                                continue;
                            }
                            for (int step = 0; step < 3; ++step) { // onto the curved piece
                                const auto here = cell.at(at.x, at.y);
                                const double down = math::dot(here.normal, d);
                                if (std::abs(down) < 1e-6) {
                                    break;
                                }
                                along = math::dot(here.at - o, here.normal) / down;
                                const auto move = pulledBack(here, o + d * along - here.at);
                                at = {std::clamp(at.x + move.x, 0., 1.), std::clamp(at.y + move.y, 0., 1.)};
                            }
                            const Vec2 uv{i + at.x, j + at.y};
                            if (sweep.cuts == patch.borders || contains(shape, p, uv)) {
                                offer(along, 0, uv);
                            }
                        }
                    }
                }
            }
        }
        if (std::abs(d.z) > 1e-9) {
            for (const auto& pane : shape.panes) {
                const double along = (pane.z - o.z) / d.z;
                if (along >= best.along) {
                    continue;
                }
                const auto at = o + d * along;
                bool inside = false;
                for (std::uint32_t k = 0; k < pane.points; ++k) {
                    const auto a = wide(shape.panePoints[pane.point + k]),
                               b = wide(shape.panePoints[pane.point + (k + 1) % pane.points]);
                    if ((a.y > at.y) != (b.y > at.y) &&
                        at.x < (b.x - a.x) * (at.y - a.y) / (b.y - a.y) + a.x) {
                        inside = !inside;
                    }
                }
                if (inside) {
                    best = {{}, along, false, true};
                }
            }
        }
    }
    return best;
}

// Moves ----------------------------------------------------------------------------------------------------

WalkLimits WalkLimits::forHeight(double heightM) {
    WalkLimits out;
    out.planeStepM = .08 * heightM;
    out.ribStepM = .03 * heightM;
    out.filletStepM = .015 * heightM;
    out.meshStepM = .01 * heightM;
    out.errorM = .001 * heightM;
    out.joinM = .0005 * heightM;
    return out;
}

Vec3 carried(Vec3 direction, Vec3 edge, Vec3 fromNormal, Vec3 toNormal) {
    const auto e = math::normalized(edge);
    const double alongEdge = math::dot(direction, e),
                 acrossEdge = math::dot(direction, math::cross(fromNormal, e));
    return along(e * alongEdge + math::cross(toNormal, e) * acrossEdge, toNormal);
}

namespace {
/// A move under way.
class Walker {
public:
    Walker(const Surfaces& surfaces, const WalkLimits& limits, Trace& out)
        : surfaces_(surfaces), limits_(limits), out_(out) {}

    void run(const SurfaceRef& from, Vec3 tangent, double lengthM) {
        out_.end = TraceEnd::Success;
        out_.closed = Closed::Open;
        out_.at = from;
        out_.tangent = tangent;
        out_.lengthM = 0;
        out_.border = none;
        out_.crossings = 0;
        out_.count = 0;
        instance_ = from.instance;
        patch_ = from.patch;
        if (!surfaces_.valid(instance_) || patch_ >= surfaces_.shape(instance_).patches.size() ||
            !enter(from.cursor, from.uv)) {
            stop(TraceEnd::Invalid, Closed::Invalid);
            return;
        }
        tangent_ = along(tangent, normal_);
        if (!(math::length(tangent_) > .5)) {
            stop(TraceEnd::Invalid, Closed::Invalid);
            return;
        }
        left_ = lengthM;
        point();
        int still = 0;
        for (int event = 0; left_ > 1e-7; ++event) {
            if (event >= limits_.events || out_.count + 2 >= Trace::capacity) {
                stop(TraceEnd::Deferred, Closed::Open);
                break;
            }
            const double before = left_;
            double share = 0;
            const auto kind = shape_->patches[patch_].kind;
            const auto exit = kind == PatchKind::Plane   ? overPlane(share)
                              : kind == PatchKind::Sweep ? overSweep(share)
                                                         : overMesh(share);
            if (broken_) {
                stop(TraceEnd::Invalid, Closed::Invalid);
                break;
            }
            if (before - left_ > 1e-9) {
                still = 0;
            } else if (++still > 12) {
                // Round and round a corner where many edges meet: a hair aside and on.
                if (++asides_ > 3 || !aside()) {
                    stop(TraceEnd::Deferred, Closed::Open);
                    break;
                }
                still = 0;
                continue;
            }
            if (exit != none && !cross(shape_->patches[patch_].border + exit, share)) {
                break;
            }
        }
        out_.at = {instance_, patch_, cursor_, place()};
        out_.tangent = tangent_;
    }

private:
    Vec2 place() const {
        if (shape_->patches[patch_].kind != PatchKind::Sweep) {
            return uv_;
        }
        const auto& sweep = shape_->sweeps[shape_->patches[patch_].data];
        return {sweep.ring ? wrapped(i_ + f_, sweep.steps()) : i_ + f_,
                sweep.tube ? wrapped(j_ + g_, sweep.lanes()) : j_ + g_};
    }
    void stop(TraceEnd end, Closed why) {
        out_.end = end;
        out_.closed = why;
    }
    void point() {
        auto& p = out_.points[out_.count++];
        p = {at_, normal_, instance_, patch_, out_.lengthM};
    }
    /// The surface turns at the last point: it takes the normal between the two.
    void soften(Vec3 from) {
        const auto n = from + normal_;
        if (out_.count > 0 && math::length(n) > 1e-3) {
            out_.points[out_.count - 1].normal = math::normalized(n);
        }
    }
    void moved(Vec3 at, double lengthM) {
        at_ = at;
        left_ -= lengthM;
        out_.lengthM += lengthM;
        if (lengthM > 1e-9) {
            point();
        }
    }
    /// Stand on a patch: `instance_` and `patch_` are set. @return Whether there is a surface.
    bool enter(std::uint32_t cursor, Vec2 uv) {
        shape_ = &surfaces_.shape(instance_);
        cursor_ = cursor;
        uv_ = uv;
        line_ = 0;
        const auto& patch = shape_->patches[patch_];
        if (patch.kind == PatchKind::Sweep) {
            const auto& sweep = shape_->sweeps[patch.data];
            cellOf(sweep.ring ? wrapped(uv.x, sweep.steps()) : uv.x, sweep.steps(), i_, f_);
            cellOf(sweep.tube ? wrapped(uv.y, sweep.lanes()) : uv.y, sweep.lanes(), j_, g_);
        } else if (patch.kind == PatchKind::Mesh && cursor >= shape_->meshes[patch.data].triangles) {
            return false;
        }
        const auto here = evaluate(*shape_, patch_, cursor_, uv_);
        at_ = here.at;
        normal_ = here.normal;
        return here.valid;
    }
    /// A hair towards the middle of the piece it stands on.
    bool aside() {
        constexpr double hair = 1e-3;
        const auto kind = shape_->patches[patch_].kind;
        entered_ = none;
        line_ = 0;
        if (kind == PatchKind::Sweep) {
            f_ += (.5 - f_) * hair;
            g_ += (.5 - g_) * hair;
        } else if (kind == PatchKind::Mesh) {
            uv_ = uv_ + (Vec2{1. / 3, 1. / 3} - uv_) * hair;
        } else {
            return false;
        }
        at_ = evaluate(*shape_, patch_, cursor_, place()).at;
        return true;
    }

    std::uint32_t overPlane(double& share) {
        const auto& patch = shape_->patches[patch_];
        const auto& plane = shape_->planes[patch.data];
        Vec2 d{math::dot(tangent_, plane.u), math::dot(tangent_, plane.v)};
        if (entered_ != none) {
            // Rounding must not send it back over the edge it has just come over.
            const auto e = wide(shape_->borders[entered_].b) - wide(shape_->borders[entered_].a);
            if (math::cross(e, d) < 0) {
                d = e * (math::dot(d, e) < 0 ? -1 : 1);
                tangent_ = math::normalized(plane.u * d.x + plane.v * d.y);
            }
        }
        d = d * (1 / std::max(math::length(d), 1e-12));
        const double most = std::min(left_, limits_.planeStepM);
        const auto exit = firstExit(*shape_, patch, uv_, d, most, entered_);
        const double t = std::min(exit.t, most);
        uv_ = uv_ + d * t;
        if (t > 1e-6) {
            entered_ = none;
        }
        moved(plane.origin + plane.u * uv_.x + plane.v * uv_.y, t);
        if (exit.border == none) {
            const double slack = 2 * double(plane.cell);
            broken_ = uv_.x < plane.left - slack || uv_.y < plane.low - slack ||
                      uv_.x > plane.left + (plane.columns + 2) * plane.cell ||
                      uv_.y > plane.low + (plane.rows + 2) * plane.cell;
        }
        share = exit.share;
        return exit.border;
    }

    std::uint32_t overSweep(double& share) {
        const auto& patch = shape_->patches[patch_];
        const auto& sweep = shape_->sweeps[patch.data];
        const Cell cell(*shape_, sweep, i_, j_);
        const auto here = cell.at(f_, g_);
        if (!here.valid) {
            broken_ = true;
            return none;
        }
        if (entered_ != none) { // the edge it came over is one of the lines of this cell
            const auto edge = entered_ - patch.border;
            const auto steps = sweep.steps(), lanes = sweep.lanes();
            const std::uint32_t low = sweep.tube ? 0 : steps, last = sweep.ring ? 0 : lanes;
            line_ = edge < low ? 3 : edge < low + last ? 2 : edge < 2 * low + last ? 4 : 1;
        }
        // Nor back over the line it has just come over.
        const auto held = [&](Vec2 q) {
            if ((line_ == 1 && q.x < 0) || (line_ == 2 && q.x > 0)) {
                q.x = 0;
            }
            if ((line_ == 3 && q.y < 0) || (line_ == 4 && q.y > 0)) {
                q.y = 0;
            }
            return q;
        };
        const auto reach = [&](Vec2 q, int& line) {
            double t = far;
            line = 0;
            const auto offer = [&](double value, int which) {
                if (value < t) {
                    t = std::max(value, 0.);
                    line = which;
                }
            };
            if (q.x < 0) {
                offer(f_ / -q.x, 1);
            } else if (q.x > 0) {
                offer((1 - f_) / q.x, 2);
            }
            if (q.y < 0) {
                offer(g_ / -q.y, 3);
            } else if (q.y > 0) {
                offer((1 - g_) / q.y, 4);
            }
            return t;
        };
        double h = std::min(left_, !sweep.smooth             ? limits_.planeStepM
                                   : patch.role == Role::Rib ? limits_.ribStepM
                                                             : limits_.filletStepM);
        Evaluation next;
        double f = f_, g = g_, chord = 0, bend = 0, length = 0;
        int line = 0;
        // The way bends as far as the normal turns along it. That it also turns across it, as on the way up a
        // screw, makes it no longer.
        const auto measure = [&] {
            const auto span = next.at - here.at;
            chord = math::length(span);
            bend = chord > 0 ? std::abs(math::dot(next.normal - here.normal, span)) / chord : 0;
            const double sine = std::min(bend / 2, 1.);
            length = chord * (1 + sine * sine * (1. / 6 + sine * sine * (3. / 40))); // asin(x) / x
        };
        for (int attempt = 0; attempt < 12; ++attempt) {
            const auto q = held(pulledBack(here, tangent_));
            const double first = std::min(reach(q, line), h);
            const auto middle = cell.at(f_ + q.x * first / 2, g_ + q.y * first / 2);
            if (!middle.valid) {
                broken_ = true;
                return none;
            }
            const auto turned = [&](const Evaluation& there) {
                return held(pulledBack(there, turnedWith(tangent_, here.normal, there.normal)));
            };
            const auto half = turned(middle);
            const auto go = [&](Vec2 r) {
                double t = reach(r, line);
                if (t > h) {
                    t = h;
                    line = 0;
                }
                f = line == 1 ? 0 : line == 2 ? 1 : std::clamp(f_ + r.x * t, 0., 1.);
                g = line == 3 ? 0 : line == 4 ? 1 : std::clamp(g_ + r.y * t, 0., 1.);
                next = cell.at(f, g);
                return t;
            };
            double t = go(half);
            if (next.valid && sweep.smooth) { // its knots are not passed evenly: once more with the mean
                const auto last = turned(next);
                t = go(held({(q.x + 4 * half.x + last.x) / 6, (q.y + 4 * half.y + last.y) / 6}));
            }
            if (!next.valid) {
                broken_ = true;
                return none;
            }
            measure();
            if (chord * bend / 8 > limits_.errorM || bend > mostBend) {
                h = t / 2;
            } else if (attempt < 6 &&
                       (length > left_ + 1e-5 || (line == 0 && std::abs(length - h) > 1e-4 * h))) {
                // What the metric promised at three places is not quite what there is.
                h = t * std::min(h, left_) / length;
            } else {
                break;
            }
        }
        std::uint32_t cut = none;
        if (sweep.cuts != patch.borders) {
            const auto found = firstCut(*shape_, patch, sweep, {i_ + f_, j_ + g_}, {i_ + f, j_ + g});
            if (found.border != none) {
                // To just before it.
                const double part = std::max(0., found.t - 1e-4);
                f = f_ + (f - f_) * part;
                g = g_ + (g - g_) * part;
                next = cell.at(f, g);
                measure();
                cut = found.border;
                share = found.share;
                line = 0;
            }
        }
        if (length > 1e-6) {
            entered_ = none;
            line_ = 0;
        }
        f_ = f;
        g_ = g;
        tangent_ = turnedWith(tangent_, here.normal, next.normal);
        normal_ = next.normal;
        moved(next.at, length);
        if (cut != none) {
            return cut;
        }
        if (line == 0) {
            return none;
        }
        // Over the line, into the next cell or out of the patch.
        const auto steps = sweep.steps(), lanes = sweep.lanes();
        if (line == 1 && i_ == 0 && !sweep.ring) {
            share = 1 - g_;
            return ShapeBuilder::edgeAtFirst(sweep, j_);
        }
        if (line == 2 && i_ + 1 == steps && !sweep.ring) {
            share = g_;
            return ShapeBuilder::edgeAtLast(sweep, j_);
        }
        if (line == 3 && j_ == 0 && !sweep.tube) {
            share = f_;
            return ShapeBuilder::edgeAtLow(sweep, i_);
        }
        if (line == 4 && j_ + 1 == lanes && !sweep.tube) {
            share = 1 - f_;
            return ShapeBuilder::edgeAtHigh(sweep, i_);
        }
        if (line == 1) {
            i_ = i_ == 0 ? steps - 1 : i_ - 1;
            f_ = 1;
        } else if (line == 2) {
            i_ = i_ + 1 == steps ? 0 : i_ + 1;
            f_ = 0;
        } else if (line == 3) {
            j_ = j_ == 0 ? lanes - 1 : j_ - 1;
            g_ = 1;
        } else {
            j_ = j_ + 1 == lanes ? 0 : j_ + 1;
            g_ = 0;
        }
        line_ = line == 1 ? 2 : line == 2 ? 1 : line == 3 ? 4 : 3;
        const auto beyond = Cell(*shape_, sweep, i_, j_).at(f_, g_);
        if (!beyond.valid) {
            broken_ = true;
            return none;
        }
        const auto edge = line <= 2 ? beyond.dv : beyond.du;
        const auto from = normal_;
        tangent_ = carried(tangent_, edge, normal_, beyond.normal);
        normal_ = beyond.normal;
        soften(from);
        return none;
    }

    std::uint32_t overMesh(double& share) {
        const auto& patch = shape_->patches[patch_];
        const auto& mesh = shape_->meshes[patch.data];
        const auto& triangle = shape_->triangles[mesh.triangle + cursor_];
        const auto corners = cornersOf(*shape_, mesh, cursor_);
        const auto here = evaluate(*shape_, patch_, cursor_, uv_);
        if (entered_ != none) {
            line_ = 1 + int(shape_->borders[entered_].a[1]);
        }
        const std::array<double, 3> weight{std::max(0., 1 - uv_.x - uv_.y), std::max(0., uv_.x),
                                           std::max(0., uv_.y)};
        auto q = pulledBack(here, tangent_);
        // Edge k faces the corner after next: its weight is nought there.
        const auto change = [&](std::uint32_t k) { return k == 0 ? q.y : k == 1 ? -(q.x + q.y) : q.x; };
        if (line_ != 0 && change(std::uint32_t(line_ - 1)) < 0) {
            const auto k = std::size_t(line_ - 1);
            const auto e = math::normalized(corners[(k + 1) % 3] - corners[k]);
            tangent_ = math::dot(e, tangent_) < 0 ? -e : e;
            q = pulledBack(here, tangent_);
        }
        double t = std::min(left_, limits_.meshStepM);
        std::uint32_t exit = none;
        for (std::uint32_t k = 0; k < 3; ++k) {
            const double c = change(k);
            if (c < 0 && int(k) != line_ - 1) {
                const double reach = weight[(k + 2) % 3] / -c;
                if (reach < t) {
                    t = reach;
                    exit = k;
                }
            }
        }
        uv_ = {std::clamp(uv_.x + q.x * t, 0., 1.), std::clamp(uv_.y + q.y * t, 0., 1.)};
        if (t > 1e-6) {
            entered_ = none;
            line_ = 0;
        }
        moved(corners[0] + here.du * uv_.x + here.dv * uv_.y, t);
        if (exit == none) {
            return none;
        }
        const std::array<double, 3> now{std::max(0., 1 - uv_.x - uv_.y), uv_.x, uv_.y};
        const double sum = now[exit] + now[(exit + 1) % 3];
        share = sum > 0 ? now[(exit + 1) % 3] / sum : .5;
        uv_ = onEdge(exit, share);
        if (triangle.next[exit] & Triangle::border) {
            return triangle.next[exit] & ~Triangle::border;
        }
        const auto edge = corners[(exit + 1) % 3] - corners[exit];
        const auto a = triangle.corner[exit], b = triangle.corner[(exit + 1) % 3];
        cursor_ = triangle.next[exit];
        const auto& other = shape_->triangles[mesh.triangle + cursor_].corner;
        for (std::uint32_t k = 0; k < 3; ++k) {
            if (other[k] == b && other[(k + 1) % 3] == a) {
                uv_ = onEdge(k, 1 - share);
                line_ = 1 + int(k);
            }
        }
        const auto from = normal_;
        normal_ = evaluate(*shape_, patch_, cursor_, uv_).normal;
        tangent_ = carried(tangent_, edge, from, normal_);
        soften(from);
        return none;
    }

    /// Which way an edge runs at a share of its length.
    Vec3 edgeDirection(std::uint32_t border) const {
        const auto& edge = shape_->borders[border];
        const auto& patch = shape_->patches[edge.patch];
        if (patch.kind == PatchKind::Sweep) {
            const auto here = evaluate(*shape_, patch_, 0, place());
            const auto d = wide(edge.b) - wide(edge.a);
            return here.du * d.x + here.dv * d.y;
        }
        return cornerOf(*shape_, edge, true) - cornerOf(*shape_, edge, false);
    }
    /// Whether something stands on a patch right behind this place of its edge.
    static bool blockedBeyond(const Shape& shape, std::uint32_t border, Vec2 uv) {
        const auto& edge = shape.borders[border];
        if (shape.patches[edge.patch].kind == PatchKind::Mesh) {
            return false;
        }
        const auto d = wide(edge.b) - wide(edge.a);
        const double l = math::length(d); // the patch lies on the left
        return l > 0 && inCut(shape, edge.patch, uv + Vec2{-d.y, d.x} * (1e-3 / l));
    }
    /// Over an edge of the patch into the next one. @return Whether the move goes on.
    bool cross(std::uint32_t border, double share) {
        out_.border = border;
        const auto to = surfaces_.across(instance_, border, share);
        if (to.closed != Closed::Open) {
            stop(TraceEnd::Boundary, to.closed);
            return false;
        }
        if (out_.crossings >= limits_.crossings) {
            stop(TraceEnd::Deferred, Closed::Open);
            return false;
        }
        auto edge = edgeDirection(border);
        auto at = at_, normal = normal_, tangent = tangent_;
        const bool same = to.instance == instance_;
        const auto portal = shape_->borders[border].portal;
        const auto fromInstance = instance_;
        const auto fromPatch = patch_;
        const auto fromCursor = cursor_;
        const auto fromPlace = place();
        if (!same) {
            const auto &a = surfaces_.placement(instance_), &b = surfaces_.placement(to.instance);
            const auto over = [&](Vec3 d) { return b.unturned(a.turned(d)); };
            at = b.toLocal(a.toLevel(at));
            normal = over(normal);
            tangent = over(tangent);
            edge = over(edge);
        }
        const auto& next = surfaces_.shape(to.instance);
        std::uint32_t cursor{};
        Vec2 uv{};
        instance_ = to.instance;
        patch_ = next.borders[to.border].patch;
        // The two sides may count along the edge differently, one by a curve and one by its chord: the place
        // is the same one in space, not the same share.
        double there = to.share;
        placeOn(next, to.border, there, cursor, uv);
        if (next.patches[patch_].kind == PatchKind::Sweep) {
            const auto d = wide(next.borders[to.border].b) - wide(next.borders[to.border].a);
            for (int pass = 0; pass < 3; ++pass) {
                const auto here = evaluate(next, patch_, cursor, uv);
                const auto by = here.du * d.x + here.dv * d.y;
                const double step = math::dot(at - here.at, by) / std::max(math::dot(by, by), 1e-18);
                if (std::abs(step) < 1e-7) {
                    break;
                }
                there = std::clamp(there + step, 0., 1.);
                placeOn(next, to.border, there, cursor, uv);
            }
        } else if (shape_->patches[fromPatch].kind == PatchKind::Sweep) {
            const auto a = cornerOf(next, next.borders[to.border], false),
                       e = cornerOf(next, next.borders[to.border], true) - a;
            there = std::clamp(math::dot(at - a, e) / std::max(math::dot(e, e), 1e-18), 0., 1.);
            placeOn(next, to.border, there, cursor, uv);
        }
        // Two instances that touch may lie a little further apart than the patches of one.
        if (!enter(cursor, uv) || math::length(at_ - at) > (same ? 1 : 3) * limits_.joinM) {
            instance_ = fromInstance;
            patch_ = fromPatch;
            enter(fromCursor, fromPlace);
            stop(TraceEnd::Invalid, Closed::Invalid);
            return false;
        }
        if (blockedBeyond(next, to.border, uv)) {
            instance_ = fromInstance;
            patch_ = fromPatch;
            enter(fromCursor, fromPlace);
            stop(TraceEnd::Boundary, Closed::Unmodelled);
            return false;
        }
        entered_ = to.border;
        tangent_ = carried(tangent, edge, normal, normal_);
        if (out_.crossings < Trace::crossingsKept) {
            out_.portals[std::size_t(out_.crossings)] = portal == none ? -1 : int(portal);
            out_.borders[std::size_t(out_.crossings)] = border;
        }
        ++out_.crossings;
        if (same) {
            soften(normal);
            out_.points[out_.count - 1].patch = patch_;
        } else {
            point();
        }
        return true;
    }

    const Surfaces& surfaces_;
    const WalkLimits& limits_;
    Trace& out_;
    const Shape* shape_{};
    Instance instance_{};
    std::uint32_t patch_{}, cursor_{};
    Vec2 uv_{};
    std::uint32_t i_{}, j_{}; ///< On a sweep: the cell, and where in it.
    double f_{}, g_{};
    int line_{};                   ///< Which line of the cell or triangle it has just come over; 0: none.
    std::uint32_t entered_ = none; ///< Likewise which edge of the patch.
    Vec3 at_{}, normal_{}, tangent_{};
    double left_{};
    int asides_{};
    bool broken_{};
};
} // namespace

void trace(const Surfaces& surfaces, const SurfaceRef& from, Vec3 tangent, double lengthM,
           const WalkLimits& limits, Trace& out) {
    Walker(surfaces, limits, out).run(from, tangent, lengthM);
}
} // namespace prkos::rhizome
