#include "riot/procgen/buildings/buildings.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/contours.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace riot::buildings {
namespace {
/// Two edges closer than this are one edge, metres: rectangles snap to a grid, so their edges match
/// exactly or are far apart.
constexpr double touchM = 1e-6;
/// A stretch of a face shorter than this keeps no swelling of its own: no small waves.
constexpr double shortestBowM = 1.;
/// A swelling smaller than this is not worth the points.
constexpr double smallestBowM = .02;
/// A corner's curve takes at most this share of either edge it leaves.
constexpr double edgeShare = .45;
/// A corner's two middle control points lie this share of its reach from it: its curve is then close
/// to a circular arc, which leaves the edges about 1.1 reaches from the corner.
constexpr double cornerCut = .6;
/// Rooms smaller than this (the side of a square of their area) are rounded more, the smallest almost
/// into a capsule.
constexpr double smallRoomM = 8.;
/// A side swells at most this share of its room's size across it: a narrow room stays narrow.
constexpr double depthShare = .08;
/// The deepest waist where two rooms meet, as a share of the wall: the structure keeps its thickness.
constexpr double pinchShare = .4;
/// A waist is no deeper than this share of how far it reaches either way: broad, never a notch.
constexpr double pinchSlope = .08;
/// Curved stretches of the outline are drawn in chords this long.
constexpr double chordM = .1;

double width(const Bounds& b) {
    return b.right - b.left;
}
double height(const Bounds& b) {
    return b.bottom - b.top;
}
double overlap(double a0, double a1, double b0, double b1) {
    return std::min(a1, b1) - std::max(a0, b0);
}
bool joined(const Bounds& a, const Bounds& b) {
    const double x = overlap(a.left, a.right, b.left, b.right), y = overlap(a.top, a.bottom, b.top, b.bottom);
    if (x > touchM && y > touchM) {
        return true; // drawn over each other
    }
    const bool side = std::abs(a.right - b.left) <= touchM || std::abs(b.right - a.left) <= touchM;
    const bool stacked = std::abs(a.bottom - b.top) <= touchM || std::abs(b.bottom - a.top) <= touchM;
    return (side && y > touchM) || (stacked && x > touchM);
}
// The rectangle of a room with its share of the structure: half of each side wall, and the floor slab
// under it. The slab over it lies inside it.
Bounds cell(const Bounds& room, double wall) {
    return {room.left - wall / 2, room.right + wall / 2, room.top, room.bottom + wall};
}
Bounds hollowBox(const Bounds& room, double wall) {
    return {room.left + wall / 2, room.right - wall / 2, room.top + wall, room.bottom};
}
// The centre lines of a room's structure: the middle of its side walls, of the slab over it and of the
// slab under it. Two rooms side by side, or one above the other, meet on one of them.
Bounds centre(const Bounds& room, double wall) {
    return {room.left, room.right, room.top + wall / 2, room.bottom + wall / 2};
}
bool contains(const Bounds& b, WorldPoint p) {
    return p.x >= b.left - touchM && p.x <= b.right + touchM && p.y >= b.top - touchM &&
           p.y <= b.bottom + touchM;
}
double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
// The outward normal of an edge whose solid lies on its right.
WorldPoint outward(WorldPoint a, WorldPoint b) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    return {(b.y - a.y) / length, -(b.x - a.x) / length};
}
// Distance from `from` along the unit direction `along` to the first edge of `rings` it meets, or
// infinity. Edges through `from` itself are not counted.
double clearance(WorldPoint from, WorldPoint along, std::span<const Ring> rings) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const auto edge = minus(b, a);
            const double denominator = cross(along, edge);
            if (std::abs(denominator) < 1e-12) {
                continue;
            }
            const auto offset = minus(a, from);
            const double t = cross(offset, edge) / denominator, s = cross(offset, along) / denominator;
            if (t > 1e-6 && s >= 0 && s <= 1) {
                best = std::min(best, t);
            }
        }
    }
    return best;
}
struct Group {
    std::vector<size_t> members; ///< Indices into the rooms, in document order.
};
std::vector<Group> groups(std::span<const Room> rooms) {
    std::vector<size_t> parent(rooms.size());
    std::iota(parent.begin(), parent.end(), size_t{0});
    auto root = [&](size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    for (size_t i = 0; i < rooms.size(); ++i) {
        for (size_t j = i + 1; j < rooms.size(); ++j) {
            if (joined(rooms[i].bounds, rooms[j].bounds)) {
                parent[std::max(root(i), root(j))] = std::min(root(i), root(j));
            }
        }
    }
    std::vector<Group> result;
    std::vector<size_t> slot(rooms.size(), SIZE_MAX);
    for (size_t i = 0; i < rooms.size(); ++i) {
        const auto r = root(i);
        if (slot[r] == SIZE_MAX) {
            slot[r] = result.size();
            result.emplace_back();
        }
        result[slot[r]].members.push_back(i);
    }
    return result;
}
std::vector<Boundary> boundaries(std::span<const Room> rooms, const Group& group) {
    std::vector<Boundary> found;
    for (size_t p = 0; p < group.members.size(); ++p) {
        for (size_t q = p + 1; q < group.members.size(); ++q) {
            const auto& a = rooms[group.members[p]];
            const auto& b = rooms[group.members[q]];
            const auto& u = a.bounds;
            const auto& v = b.bounds;
            const double top = std::max(u.top, v.top), bottom = std::min(u.bottom, v.bottom);
            const double left = std::max(u.left, v.left), right = std::min(u.right, v.right);
            if (bottom - top > touchM) {
                if (std::abs(u.right - v.left) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Partition, {u.right, top}, {u.right, bottom}});
                } else if (std::abs(v.right - u.left) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Partition, {u.left, top}, {u.left, bottom}});
                }
            }
            if (right - left > touchM) {
                if (std::abs(u.bottom - v.top) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Deck, {left, u.bottom}, {right, u.bottom}});
                } else if (std::abs(v.bottom - u.top) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Deck, {left, u.top}, {right, u.top}});
                }
            }
        }
    }
    return found;
}
/// Which side of its room a face of the footprint is, by the face's outward normal.
enum class Face { Top, Right, Bottom, Left };
Face faceOf(WorldPoint normal) {
    return normal.y < -.5  ? Face::Top
           : normal.x > .5 ? Face::Right
           : normal.y > .5 ? Face::Bottom
                           : Face::Left;
}
/// -1 .. 1 from a seed.
double signedUnit(std::uint32_t value) {
    return value / 2147483648. - 1;
}
/// A swelling over a stretch of a face, in metres from the face's start: nothing at either end, its
/// amount at its crest.
struct Swell {
    double from{}, to{}, amount{};
    double flatness = 2; ///< 2 swells softly; more keeps the crest longer and calmer.
    double crest = .5;   ///< Where the crest lies, as a share of the stretch.
    /// 1 leaves the stretch's ends at a slope, into a corner's curve; 2 eases into them, so a room's
    /// swelling passes smoothly on to the next room's.
    double ease = 1;
    double at(double u) const {
        if (amount == 0 || u <= from || u >= to) {
            return 0;
        }
        double v = (u - from) / (to - from);
        v = v < crest ? .5 * v / crest : .5 + .5 * (v - crest) / (1 - crest);
        return amount * std::pow(1 - std::pow(std::abs(2 * v - 1), flatness), ease);
    }
};
/// A broad, shallow waist where two rooms meet along a face.
struct Pinch {
    double at{}, reach{}, depth{};
    double value(double u) const {
        const double x = (u - at) / reach;
        if (std::abs(x) >= 1) {
            return 0;
        }
        const double s = 1 - x * x;
        return depth * s * s;
    }
};
/// How one edge of the footprint is cast: the swelling of the rooms behind it, from corner to corner,
/// and the waists where they meet.
struct FaceCast {
    WorldPoint a, along, normal;
    double length{};
    double blend{};           ///< Style::cellDefinition.
    Swell whole;              ///< The face swelling as one.
    std::vector<Swell> cells; ///< The stretch of each room behind it swelling on its own.
    std::vector<Pinch> pinches;
    double step = .5; ///< Control points between the corners' curves at most this far apart.
    /// How far the cast face lies outside the footprint at `u` metres from its start.
    double offset(double u) const {
        double d = (1 - blend) * whole.at(u);
        for (const auto& c : cells) {
            d += blend * c.at(u);
        }
        for (const auto& p : pinches) {
            d -= p.value(u);
        }
        return d;
    }
};
/// A rounded convex corner of the footprint, kept to size the hollow corner inside it.
struct OuterCorner {
    WorldPoint at;
    double reach;
};
/// The control points along one edge of a ring, each `offset(u)` out from it: the two of the corner at
/// either end (`cornerCut` and one reach from it), and between the corners' curves points at most `step`
/// apart, the first and last two reaches from the corners, where the curves leave the edge. A corner
/// with no reach stays sharp: its point three times.
template <class Offset>
void edgeControls(Ring& controls, WorldPoint a, WorldPoint along, WorldPoint normal, double length,
                  double reachA, double reachB, double step, const Offset& offset) {
    const auto point = [&](double u) {
        const double d = offset(u);
        controls.push_back({a.x + along.x * u + normal.x * d, a.y + along.y * u + normal.y * d});
    };
    if (reachA <= 0) {
        controls.insert(controls.end(), {a, a, a});
    } else {
        point(cornerCut * reachA);
        point(reachA);
    }
    const double from = 2 * reachA, to = length - 2 * reachB;
    if (to - from > touchM) {
        const int pieces = std::max(1, int(std::ceil((to - from) / step)));
        for (int j = 0; j <= pieces; ++j) {
            point(from + (to - from) * j / pieces);
        }
    }
    if (reachB > 0) {
        point(length - reachB);
        point(length - cornerCut * reachB);
    }
}
/// A stretch of footprint edge formed by one room, in metres from the edge's start.
struct Span {
    size_t room;
    double from, to;
};
/// Casts the rings of one building's footprint.
struct Caster {
    const Style& style;
    std::span<const Room> rooms;
    const Group& group;
    std::span<const Ring> obstacles; ///< Every footprint ring of the level: swellings keep clear of them.
    std::vector<OuterCorner>& corners;
    std::vector<FaceCast>& faces;
    std::vector<Side>& sides;

    // The rooms whose structure forms the edge from `a` to `b`, in order along it. Where two rooms run
    // on in one line, the edge passes from one to the other where their structures' centre lines meet:
    // at the middle of the partition or the deck between them.
    std::vector<Span> spans(WorldPoint a, WorldPoint b) const {
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const bool horizontal = std::abs(b.y - a.y) < touchM;
        const auto face = faceOf(outward(a, b));
        const double sign = horizontal ? (b.x > a.x ? 1. : -1.) : (b.y > a.y ? 1. : -1.);
        const double origin = horizontal ? a.x : a.y, line = horizontal ? a.y : a.x;
        struct Candidate {
            size_t room;
            double from, to, cellFrom, cellTo;
        };
        std::vector<Candidate> found;
        for (const auto i : group.members) {
            const auto c = cell(rooms[i].bounds, style.wallM), m = centre(rooms[i].bounds, style.wallM);
            const double side = face == Face::Top      ? c.top
                                : face == Face::Bottom ? c.bottom
                                : face == Face::Right  ? c.right
                                                       : c.left;
            if (std::abs(side - line) > touchM) {
                continue;
            }
            auto stretch = [&](double low, double high) {
                const double p = (low - origin) * sign, q = (high - origin) * sign;
                return std::pair{std::min(p, q), std::max(p, q)};
            };
            const auto [from, to] = horizontal ? stretch(m.left, m.right) : stretch(m.top, m.bottom);
            const auto [cellFrom, cellTo] = horizontal ? stretch(c.left, c.right) : stretch(c.top, c.bottom);
            if (cellTo > touchM && cellFrom < length - touchM) {
                found.push_back({i, from, to, cellFrom, cellTo});
            }
        }
        std::vector<double> cuts{0., length};
        for (const auto& c : found) {
            for (const double u : {c.from, c.to}) {
                if (u > touchM && u < length - touchM) {
                    cuts.push_back(u);
                }
            }
        }
        std::ranges::sort(cuts);
        cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double p, double q) { return q - p < touchM; }),
                   cuts.end());
        std::vector<Span> result;
        for (size_t k = 0; k + 1 < cuts.size(); ++k) {
            const double middle = (cuts[k] + cuts[k + 1]) / 2;
            const Candidate* owner = nullptr;
            double nearest = std::numeric_limits<double>::infinity();
            for (const auto& c : found) {
                if (middle >= c.from && middle <= c.to) {
                    owner = &c;
                    break;
                }
                // The ends of an edge, beyond the centre lines: the room whose structure reaches there.
                const double d = std::min(std::abs(middle - c.from), std::abs(middle - c.to));
                if (middle >= c.cellFrom && middle <= c.cellTo && d < nearest) {
                    nearest = d;
                    owner = &c;
                }
            }
            if (!owner) {
                continue;
            }
            if (!result.empty() && result.back().room == owner->room) {
                result.back().to = cuts[k + 1];
            } else {
                result.push_back({owner->room, cuts[k], cuts[k + 1]});
            }
        }
        return result;
    }
    // How far the curve of the corner `at` runs along its edges, before its edges limit it.
    double reach(WorldPoint before, WorldPoint at, WorldPoint after) const {
        const bool convex = cross(minus(at, before), minus(after, at)) > 0;
        size_t owner = SIZE_MAX;
        double smallest = std::numeric_limits<double>::infinity();
        for (const auto i : group.members) {
            const auto& b = rooms[i].bounds;
            if (contains(cell(b, style.wallM), at)) {
                const double side = std::min(width(b), height(b));
                if (owner == SIZE_MAX ||
                    width(b) * height(b) < width(rooms[owner].bounds) * height(rooms[owner].bounds)) {
                    owner = i;
                }
                smallest = std::min(smallest, side);
            }
        }
        if (owner == SIZE_MAX) {
            return 0;
        }
        if (!convex) {
            // Where rooms meet, the corner fills with a broad cove by the smaller of them, as if the
            // two were poured in one; a narrow notch or a small court keeps it small (its edges).
            return std::min(style.rounding * smallest, style.maxRadiusM);
        }
        // A convex corner is rounded by its room: a small room almost into a capsule, a large hall
        // only at its ends.
        const auto& b = rooms[owner].bounds;
        const double side = std::min(width(b), height(b)), size = std::sqrt(width(b) * height(b));
        double share = style.rounding * (1 + 2 * std::clamp((smallRoomM - size) / smallRoomM, 0., 1.));
        const bool inHorizontal = std::abs(at.y - before.y) < touchM;
        if (faceOf(inHorizontal ? outward(before, at) : outward(at, after)) == Face::Top) {
            // A tall room's top is rounded more: a narrow tower ends in a dome.
            share *= 1 + .4 * std::clamp((height(b) / width(b) - 1) / 2, 0., 1.);
        } else {
            share *= .5; // a building stands on its foot: its lower corners are rounded half as much
        }
        // Within its room's own cell, so the hollow inside can follow it, even on a wall that runs on
        // past other rooms.
        const auto own = cell(b, style.wallM);
        return std::min({share * side, edgeShare * std::min(width(own), height(own)), style.maxRadiusM});
    }
    // The cast of the edge from `a` to `b`, whose corners' curves run `reachA` and `reachB` along it.
    FaceCast face(WorldPoint a, WorldPoint b, double reachA, double reachB) const {
        FaceCast f;
        f.a = a;
        f.length = std::hypot(b.x - a.x, b.y - a.y);
        f.along = {(b.x - a.x) / f.length, (b.y - a.y) / f.length};
        f.normal = outward(a, b);
        f.blend = style.cellDefinition;
        const auto parts = spans(a, b);
        for (const auto& part : parts) {
            sides.push_back({rooms[part.room].id,
                             {a.x + f.along.x * part.from, a.y + f.along.y * part.from},
                             {a.x + f.along.x * part.to, a.y + f.along.y * part.to}});
        }
        if (parts.empty() || f.length < shortestBowM) {
            return f;
        }
        const auto side = faceOf(f.normal);
        const bool horizontal = side == Face::Top || side == Face::Bottom;
        const auto across = [&](size_t room) {
            const auto& r = rooms[room].bounds;
            return horizontal ? height(r) : width(r);
        };
        // A stretch swells by its length, no further than its room is deep across it, and never into
        // more than a quarter of the free space in front of it: a court or a notch stays open.
        const auto swell = [&](double from, double to, double depth, size_t room, std::int64_t key) {
            const auto seed = [&](std::int64_t k) {
                return signedUnit(localSeed(style.seed, {rooms[room].id, std::int64_t(side), key, k}));
            };
            Swell s{from, to};
            double amount = std::min({style.swell * (to - from), style.maxSwellM, depthShare * depth}) *
                            (1 + .6 * style.asymmetry * seed(0));
            if (side == Face::Bottom) {
                amount *= .5; // an underside sags less than a face swells
            }
            const double middle = (from + to) / 2;
            amount = std::min(amount, .25 * clearance({a.x + f.along.x * middle, a.y + f.along.y * middle},
                                                      f.normal, obstacles));
            s.amount = amount >= smallestBowM ? amount : 0.;
            // A long roof keeps its crest long and calm; walls swell softly.
            s.flatness = horizontal ? std::clamp(2 + .5 * ((to - from) / depth - 1), 2., 4.) : 2.;
            s.crest = .5 + .2 * style.asymmetry * seed(1);
            return s;
        };
        double shallowest = std::numeric_limits<double>::infinity();
        for (const auto& part : parts) {
            shallowest = std::min(shallowest, across(part.room));
        }
        f.whole = swell(0, f.length, shallowest, parts.front().room, 1);
        double narrowest = f.length;
        for (const auto& part : parts) {
            if (part.to - part.from >= shortestBowM) {
                f.cells.push_back(swell(part.from, part.to, across(part.room), part.room, 0));
                f.cells.back().ease = 2;
                narrowest = std::min(narrowest, part.to - part.from);
            }
        }
        // Where one room passes on to the next, a wall or a roof draws in: broad and shallow, never a
        // notch, and clear of the corners' curves. A building's foot stays calm on the ground.
        for (size_t k = 0; side != Face::Bottom && k + 1 < parts.size(); ++k) {
            const double at = parts[k].to;
            const double reach =
                std::min({.45 * (parts[k].to - parts[k].from), .45 * (parts[k + 1].to - parts[k + 1].from),
                          at - 2 * reachA, f.length - 2 * reachB - at});
            if (reach < shortestBowM) {
                continue; // too close to a corner: its curve marks the joint
            }
            const double depth = std::min(style.jointPinch * pinchShare * style.wallM, pinchSlope * reach);
            if (depth > 0) {
                f.pinches.push_back({at, reach, depth});
                narrowest = std::min(narrowest, reach);
            }
        }
        f.step = std::clamp(narrowest / 4, .15, .75);
        return f;
    }
    Ring cast(const Ring& ring) const {
        const size_t n = ring.size();
        std::vector<double> reaches(n);
        for (size_t i = 0; i < n; ++i) {
            const auto before = ring[(i + n - 1) % n], at = ring[i], after = ring[(i + 1) % n];
            reaches[i] = std::max(0., std::min({reach(before, at, after),
                                                edgeShare * std::hypot(at.x - before.x, at.y - before.y),
                                                edgeShare * std::hypot(after.x - at.x, after.y - at.y)}));
            if (cross(minus(at, before), minus(after, at)) > 0) {
                corners.push_back({at, reaches[i]});
            }
        }
        const size_t first = faces.size();
        for (size_t i = 0; i < n; ++i) {
            faces.push_back(face(ring[i], ring[(i + 1) % n], reaches[i], reaches[(i + 1) % n]));
        }
        // One control polygon for the whole ring, its corners and its faces' swellings and waists
        // together: the curve through it is smooth everywhere, its curvature never jumps.
        Ring controls;
        for (size_t i = 0; i < n; ++i) {
            const auto& f = faces[first + i];
            edgeControls(controls, f.a, f.along, f.normal, f.length, reaches[i], reaches[(i + 1) % n], f.step,
                         [&](double u) { return f.offset(u); });
        }
        return geometry::smoothRing(controls, chordM);
    }
};
// Round a hollow: coves at the floor, haunches under the ceiling (never tighter than the outer corner
// around them allows, so the structure keeps its thickness there), and its walls and ceiling swelling
// with the faces outside them, a wall's thickness away. Its floor stays flat: characters walk on it.
Ring castHollow(const Ring& box, const Style& style, std::span<const Room> rooms, const Group& group,
                std::span<const OuterCorner> outer, std::span<const FaceCast> faces) {
    const size_t n = box.size();
    std::vector<double> reaches(n);
    for (size_t i = 0; i < n; ++i) {
        const auto before = box[(i + n - 1) % n], at = box[i], after = box[(i + 1) % n];
        const bool convex = cross(minus(at, before), minus(after, at)) > 0;
        double reach = .15; // a corner of the structure poking into overlapping rooms' hollow
        if (convex) {
            // In a hollow (on the right of its ring) a floor runs right to left.
            const auto horizontal = std::abs(after.y - at.y) < touchM ? minus(after, at) : minus(at, before);
            const bool floor = horizontal.x < 0;
            if (floor) {
                reach = style.coveM;
            } else {
                double size = std::numeric_limits<double>::infinity();
                for (const auto member : group.members) {
                    const auto h = hollowBox(rooms[member].bounds, style.wallM);
                    if (contains(h, at)) {
                        size = std::min(size, std::min(width(h), height(h)));
                    }
                }
                reach = std::min(style.vault * (std::isfinite(size) ? size : 0.), style.maxRadiusM);
            }
            // The footprint corner diagonally outside this one, one wall away on both axes: where its
            // curve runs further than this one, this one follows it, so the wall keeps its thickness.
            const bool right = before.x < at.x || after.x < at.x;
            const WorldPoint diagonal{at.x + (right ? style.wallM : -style.wallM),
                                      at.y + (floor ? style.wallM : -style.wallM)};
            for (const auto& corner : outer) {
                if (std::abs(corner.at.x - diagonal.x) < 1e-6 && std::abs(corner.at.y - diagonal.y) < 1e-6) {
                    reach = std::max(reach, corner.reach - 1.2 * style.wallM);
                }
            }
        }
        reaches[i] = std::max(0., std::min({reach, edgeShare * std::hypot(at.x - before.x, at.y - before.y),
                                            edgeShare * std::hypot(after.x - at.x, after.y - at.y)}));
    }
    Ring controls;
    for (size_t i = 0; i < n; ++i) {
        const auto a = box[i], b = box[(i + 1) % n];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const WorldPoint along{(b.x - a.x) / length, (b.y - a.y) / length};
        const auto normal = outward(a, b);
        // The faces of the footprint a wall's thickness outside this edge; none outside a partition, a
        // deck or the floor, which stay straight.
        std::vector<const FaceCast*> outside;
        double step = length;
        for (const auto& f : faceOf(normal) == Face::Bottom ? std::span<const FaceCast>{} : faces) {
            const double line = std::abs(normal.x) > .5 ? f.a.x - (a.x + normal.x * style.wallM)
                                                        : f.a.y - (a.y + normal.y * style.wallM);
            if (f.normal.x * normal.x + f.normal.y * normal.y > .99 && std::abs(line) < 1e-6) {
                outside.push_back(&f);
                step = std::min(step, f.step);
            }
        }
        edgeControls(controls, a, along, normal, length, reaches[i], reaches[(i + 1) % n], step,
                     [&](double u) {
                         const WorldPoint p{a.x + along.x * u + normal.x * style.wallM,
                                            a.y + along.y * u + normal.y * style.wallM};
                         double d = 0;
                         for (const auto* f : outside) {
                             const double v = (p.x - f->a.x) * f->along.x + (p.y - f->a.y) * f->along.y;
                             if (v >= 0 && v <= f->length) {
                                 d += f->offset(v);
                             }
                         }
                         return d;
                     });
    }
    return geometry::smoothRing(controls, chordM);
}
Bounds ringsBounds(std::span<const Ring> rings) {
    Bounds b{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            b = {std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y),
                 std::max(b.bottom, p.y)};
        }
    }
    return b;
}
} // namespace

bool Style::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    return in(wallM, .1, 2) && in(rounding, 0, .5) && in(maxRadiusM, 0, 10) && in(swell, 0, .1) &&
           in(maxSwellM, 0, 2) && in(cellDefinition, 0, 1) && in(jointPinch, 0, 1) && in(asymmetry, 0, 1) &&
           in(coveM, 0, 2) && in(vault, 0, .5) && in(depthM, .5, 20) && in(bevelM, 0, .3);
}

std::vector<Building> generate(std::span<const Room> drawn, const Style& style) {
    if (!style.valid()) {
        throw std::invalid_argument("A building style value is outside its range");
    }
    std::vector<Room> rooms;
    for (const auto& room : drawn) {
        if (width(room.bounds) > touchM && height(room.bounds) > touchM) {
            rooms.push_back(room);
        }
    }
    const auto grouped = groups(rooms);
    // Every building's footprint first: the faces of one keep clear of the others.
    std::vector<std::vector<Ring>> footprints;
    std::vector<Ring> everyRing;
    for (const auto& group : grouped) {
        std::vector<Bounds> cells;
        for (const auto i : group.members) {
            cells.push_back(cell(rooms[i].bounds, style.wallM));
        }
        footprints.push_back(geometry::boxOutlines(cells));
        everyRing.insert(everyRing.end(), footprints.back().begin(), footprints.back().end());
    }
    std::vector<Building> built;
    for (size_t g = 0; g < grouped.size(); ++g) {
        const auto& group = grouped[g];
        Building building;
        for (const auto i : group.members) {
            building.rooms.push_back(rooms[i].id);
        }
        building.footprint = std::move(footprints[g]);
        building.boundaries = boundaries(rooms, group);
        std::vector<OuterCorner> corners;
        std::vector<FaceCast> faces;
        const Caster caster{style, rooms, group, everyRing, corners, faces, building.sides};
        for (const auto& ring : building.footprint) {
            building.outline.push_back(caster.cast(ring));
        }
        std::vector<Bounds> boxes;
        for (const auto i : group.members) {
            const auto h = hollowBox(rooms[i].bounds, style.wallM);
            if (width(h) > touchM && height(h) > touchM) {
                boxes.push_back(h);
                building.floors.push_back({rooms[i].id, {{h.left, h.bottom}, {h.right, h.bottom}}});
            }
        }
        building.solid = building.footprint;
        for (auto& box : geometry::boxOutlines(boxes)) {
            Hollow hollow;
            for (const auto i : group.members) {
                const auto h = hollowBox(rooms[i].bounds, style.wallM);
                if (width(h) > touchM && height(h) > touchM &&
                    insidePolygon({(h.left + h.right) / 2, (h.top + h.bottom) / 2}, box)) {
                    hollow.rooms.push_back(rooms[i].id);
                }
            }
            hollow.outline = castHollow(box, style, rooms, group, corners, faces);
            // In the mass a hollow is a hole: its ring runs the other way.
            building.solid.emplace_back(box.rbegin(), box.rend());
            hollow.box = std::move(box);
            building.hollows.push_back(std::move(hollow));
        }
        building.bounds = ringsBounds(building.outline);
        built.push_back(std::move(building));
    }
    return built;
}
} // namespace riot::buildings
